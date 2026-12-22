#include "power.h"

#include <config/port_board.h>
#include <ion/src/shared/keyboard.h>
#include <ion/src/shared/keyboard_queue.h>
#include <ion/usb.h>
#include <stm32h725/pwr.h>

#include "backlight.h"
#include "cortex.h"
#include "display.h"
#include "keyboard.h"
#include "led.h"
#include "mmio.h"
#include "stop_mode.h"
#include "timing.h"
#include "usb.h"

namespace Ion {
namespace Device {
namespace Power {

namespace Config = Port::Board::Power;
using Ion::Keyboard::Key;

static bool s_useStandby = false;

void selectStandbyMode(bool standbyMode) { s_useStandby = standbyMode; }

static bool onOffDown() { return Keyboard::scanRaw().keyDown(Key::OnOff); }

static void waitForOnOffRelease() {
  while (onOffDown()) {
    Ion::Timing::msleep(10);
  }
}

static void peripheralsOff(uint8_t* savedBrightness) {
  *savedBrightness = Backlight::brightness();
  Backlight::setBrightness(0);
  Display::setSleep(true);
  Keyboard::setPollingEnabled(false);
}

static void peripheralsOn(uint8_t brightness) {
  Display::setSleep(false);
  Backlight::setBrightness(brightness);
  // Do not deliver the key presses that woke us up.
  Ion::Keyboard::Queue::sharedQueue()->flush();
  Ion::Keyboard::resetMemoizedState();
  Keyboard::setPollingEnabled(true);
}

/* One low-power period: Stop mode until ON/OFF is pressed or USB is
 * (un)plugged, or, if Stop is not possible (keyboard not configured), a
 * 50 ms WFI nap. Time does not advance in Stop: millis() resumes where it
 * was (there is no running timer to measure the gap). */
static void lowPowerPeriod() {
  Port::Board::Pin onOffPin;
  bool activeLow;
  if (Keyboard::prepareOnOffWakeUp(&onOffPin, &activeLow)) {
    StopMode::WakeUpLine lines[2] = {{onOffPin, !activeLow, activeLow}, {}};
    int n = 1;
    if (Port::Board::USB::Configured &&
        Port::Board::USB::VbusPin.number != onOffPin.number) {
      lines[1] = {Port::Board::USB::VbusPin, true, true};  // plug and unplug
      n = 2;
    }
    LED::freezeForStop();
    bool stopped = StopMode::enter(lines, n);
    Keyboard::endOnOffWakeUp();
    if (stopped) {
      return;
    }
  }
  Ion::Timing::msleep(50);
}

/* Screen and backlight off until ON/OFF is pressed again. While asleep the
 * LED keeps showing the charging state (it is refreshed on every USB plug
 * change, which also wakes the core from Stop). */
void suspend(bool checkIfOnOffKeyReleased) {
  if (checkIfOnOffKeyReleased) {
    waitForOnOffRelease();
  }
  if (s_useStandby) {
    standby();
    return;  // standby resets on wake-up; only reached if unsupported
  }
  uint8_t brightness;
  peripheralsOff(&brightness);
  while (true) {
    LED::updateColorWithPlugAndCharge();
    lowPowerPeriod();
    if (onOffDown()) {
      break;
    }
  }
  waitForOnOffRelease();
  peripheralsOn(brightness);
}

/* Standby: everything off, wake-up through a WKUP pin resets the MCU (the
 * bootloader then boots normally). Falls back to suspend() if no wake-up pin
 * is configured, since there would be no way out. */
void standby() {
  if (!Config::Configured || Config::WakeUpPinIndex < 1 || Config::WakeUpPinIndex > 6) {
    bool saved = s_useStandby;
    s_useStandby = false;
    suspend(false);
    s_useStandby = saved;
    return;
  }
  waitForOnOffRelease();
  uint8_t brightness;
  peripheralsOff(&brightness);
  LED::shutdown();
  USB::shutdown();

  asm volatile("cpsid i" ::: "memory");
  Timing::shutdown();
  int n = Config::WakeUpPinIndex - 1;
  reg32<STM32H725::PWR::WKUPCR>() = 0x3F;  // clear all wake-up flags
  uint32_t epr = reg32<STM32H725::PWR::WKUPEPR>();
  epr &= ~((1u << n) | (1u << (8 + n)) | (3u << (16 + 2 * n)));
  epr |= 1u << n;  // WKUPENx
  if (!Config::WakeUpOnRisingEdge) {
    epr |= 1u << (8 + n);  // WKUPPx: falling edge
    epr |= 1u << (16 + 2 * n);  // pull-up
  } else {
    epr |= 2u << (16 + 2 * n);  // pull-down
  }
  reg32<STM32H725::PWR::WKUPEPR>() = epr;
  // Standby for D1, D2 and D3 once the CPU sleeps deeply.
  reg32<STM32H725::PWR::CPUCR>() |= 0b111;  // PDDS_D1 | PDDS_D2 | PDDS_D3
  reg32<STM32H725::PWR::CPUCR>() |= 1u << 9;  // CSSF: clear standby/stop flags
  constexpr uint32_t SCR = 0xE000ED10;
  reg32(SCR) |= 1u << 2;  // SLEEPDEEP
  Cortex::dsb();
  while (true) {
    asm volatile("wfi");
  }
}

}  // namespace Power
}  // namespace Device
}  // namespace Ion
