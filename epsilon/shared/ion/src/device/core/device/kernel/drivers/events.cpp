#include "events.h"

#include <ion/src/shared/events.h>
#include <ion/src/shared/events_modifier.h>
#include <ion/src/shared/keyboard.h>
#include <ion/src/shared/keyboard_queue.h>
#include <ion/usb.h>
#include <limits.h>

#include "battery.h"
#include "circuit_breaker.h"
#include "display.h"
#include "nvic.h"
#include "power.h"
#include "timing.h"
#include "usb.h"
#include "userland_memory.h"

namespace Ion {
namespace Device {
namespace Events {

using Ion::CircuitBreaker::CheckpointType;
using Ion::Keyboard::Key;
using Ion::Keyboard::State;

constexpr uint32_t k_stallDelayMs = 500;
constexpr uint32_t k_spinnerPeriodMs = 100;

volatile bool s_waitingForEvent = false;  // extern: visible in GDB
static volatile uint32_t s_lastEventRequestMs = 0;
static volatile uint32_t s_lastSpinMs = 0;
volatile bool s_stalling = false;
static volatile bool s_spinnerEnabled = false;
static volatile bool s_stallDetectionEnabled = true;

void init() {
  Ion::Events::SharedState.init();
  Ion::Events::SharedModifierState.init();
  s_lastEventRequestMs = 0;
  s_waitingForEvent = false;
}

/* SysTick: detect a stalling userland and hand the work to the deferred
 * interrupt (lower priority than SVCs). */
void tick(uint32_t nowMs) {
  if (!s_stallDetectionEnabled || s_waitingForEvent ||
      nowMs - s_lastEventRequestMs < k_stallDelayMs) {
    s_stalling = false;
    return;
  }
  s_stalling = true;
  if (nowMs - s_lastSpinMs >= k_spinnerPeriodMs) {
    s_lastSpinMs = nowMs;
    NVIC::setPending(NVIC::DeferredIRQn);
  }
}

Ion::Events::Event getEvent(int* timeout) {
  if (!UserlandMemory::isWritable(timeout, sizeof(int))) {
    return Ion::Events::None;
  }
  Display::hideSpinner();
  s_waitingForEvent = true;
  Ion::Events::Event e = Ion::Events::sharedGetEvent(timeout);
  s_lastEventRequestMs = static_cast<uint32_t>(Ion::Timing::millis());
  s_waitingForEvent = false;
  return e;
}

size_t copyTextSecure(uint8_t eventId, char* buffer, size_t bufferSize) {
  if (!UserlandMemory::isWritable(buffer, bufferSize)) {
    return 0;
  }
  return Ion::Events::sharedCopyText(eventId, buffer, bufferSize);
}

bool isDefinedSecure(uint8_t eventId) { return Ion::Events::sharedIsDefined(eventId); }

void setStallDetectionEnabled(bool enabled) {
  s_stallDetectionEnabled = enabled;
  s_lastEventRequestMs = static_cast<uint32_t>(Ion::Timing::millis());
}

void setSpinner(bool enabled) {
  s_spinnerEnabled = enabled;
  if (!enabled) {
    Display::hideSpinner();
  }
}

}  // namespace Events
}  // namespace Device
}  // namespace Ion

// Hooks expected by shared/ion/src/shared/events.cpp ---------------------------

namespace Ion {
namespace Events {

using Ion::CircuitBreaker::CheckpointType;
using Ion::Keyboard::Key;

/* Latest keyboard state that contains a preemptive key, set from SysTick by
 * Keyboard::keyboardWasScanned and consumed by handlePreemption. */
static volatile uint64_t s_preemptiveState = 0;

void setPreemptiveKeyboardState(Keyboard::State state) {
  bool preemptive = state.keyDown(Key::Home) || state.keyDown(Key::Back) ||
                    state.keyDown(Key::OnOff) ||
                    (uint64_t(state) != 0 &&
                     Device::CircuitBreaker::hasCheckpoint(CheckpointType::AnyKey));
  if (preemptive) {
    s_preemptiveState = state;
    if (Device::Events::s_stalling) {
      Device::NVIC::setPending(Device::NVIC::DeferredIRQn);
    }
  }
}

void resetPreemptiveKeyboardState() { s_preemptiveState = 0; }

static bool loadIfPresent(CheckpointType type) {
  if (Device::CircuitBreaker::hasCheckpoint(type)) {
    Device::CircuitBreaker::loadCheckpoint(type);
    return true;
  }
  return false;
}

bool handlePreemption(bool stalling) {
  Keyboard::State state(static_cast<uint64_t>(s_preemptiveState));
  s_preemptiveState = 0;
  if (uint64_t(state) == 0) {
    return false;
  }
  if (state.keyDown(Key::Home)) {
    return loadIfPresent(CheckpointType::Home);
  }
  if (state.keyDown(Key::OnOff)) {
    Device::Power::suspend(true);
    /* Do not resume in the middle of a computation (e.g. half-way through a
     * redraw): go back to the Home checkpoint if we were stalling. */
    return stalling && loadIfPresent(CheckpointType::Home);
  }
  if (!stalling) {
    return false;
  }
  if (state.keyDown(Key::Back) && loadIfPresent(CheckpointType::Back)) {
    return true;
  }
  return loadIfPresent(CheckpointType::AnyKey);
}

/* Platform events are polled (as upstream does): USB enumeration, USB plug
 * and charger state changes. */
static bool s_lastUSBEnumerated = false;
static bool s_lastUSBPlugged = false;
static bool s_lastBatteryCharging = false;

Event getPlatformEvent() {
  bool enumerated = Ion::USB::isEnumerated();
  if (enumerated != s_lastUSBEnumerated) {
    s_lastUSBEnumerated = enumerated;
    if (enumerated) {
      s_lastUSBPlugged = Ion::USB::isPlugged();
      s_lastBatteryCharging = Device::Battery::isCharging();
      return USBEnumeration;
    }
  }
  bool plugged = Ion::USB::isPlugged();
  if (plugged != s_lastUSBPlugged) {
    s_lastUSBPlugged = plugged;
    s_lastBatteryCharging = Device::Battery::isCharging();
    return USBPlug;
  }
  bool charging = Device::Battery::isCharging();
  if (charging != s_lastBatteryCharging) {
    s_lastBatteryCharging = charging;
    return BatteryCharging;
  }
  return None;
}

void didPressNewKey() {}

void openURL(const char*) {}

/* Sleep (WFI, woken every millisecond by SysTick) until a keyboard state is
 * queued or maximumDelay elapses. Returns at least every k_platformPollMs so
 * that the caller polls USB/charger events even with long timeouts. */
bool waitForInterruptingEvent(int maximumDelay, int* timeout) {
  constexpr int k_platformPollMs = 100;
  if (maximumDelay > k_platformPollMs) {
    maximumDelay = k_platformPollMs;
  }
  uint64_t start = Timing::millis();
  int elapsed = 0;
  bool eventOccurred = false;
  while (elapsed < maximumDelay) {
    if (!Keyboard::Queue::sharedQueue()->isEmpty()) {
      eventOccurred = true;
      break;
    }
    asm volatile("wfi");
    elapsed = static_cast<int>(Timing::millis() - start);
  }
  *timeout = (*timeout > elapsed) ? *timeout - elapsed : 0;
  return eventOccurred;
}

// Device builds: no ExternalText, text comes from the layout tables.
const char* Event::text() const { return defaultText(); }

}  // namespace Events
}  // namespace Ion

/* Deferred work interrupt (NVIC::DeferredIRQn, priority below SVCall). */
extern "C" void deferred_irq_handler() {
  using namespace Ion::Device;
  if (!Events::s_stalling) {
    return;
  }
  if (Ion::Events::handlePreemption(true)) {
    return;
  }
  if (Events::s_spinnerEnabled) {
    Display::spin();
  }
}
