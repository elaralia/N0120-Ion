#include "led.h"

#include <config/port_board.h>
#include <kandinsky/basic_color.h>
#include <ion/authentication.h>
#include <ion/usb.h>

#include "authentication.h"
#include "battery.h"
#include "gpio.h"

namespace Ion {
namespace Device {
namespace LED {

namespace Config = Port::Board::LED;

/* Stock behaviour: only NumWorks-authenticated software may drive the LED
 * (the LED signals exam mode, so third-party code must not fake it). */
constexpr bool k_requiresNumWorksClearance = true;

static volatile uint8_t s_duty[3] = {0, 0, 0};  // 0..16 per channel (R, G, B)
static KDColor s_color = BasicColor::Black;
static volatile uint16_t s_blinkPeriodMs = 0;
static volatile uint16_t s_blinkOnMs = 0;
static bool s_locked = false;

static bool configured() {
  return Config::Configured && Port::Board::isValid(Config::RedPin) &&
         Port::Board::isValid(Config::GreenPin) && Port::Board::isValid(Config::BluePin);
}

static constexpr Port::Board::Pin k_pins[3] = {Config::RedPin, Config::GreenPin,
                                               Config::BluePin};

static void drive(int channel, bool on) {
  GPIO::write(k_pins[channel], on == Config::ActiveHigh);
}

void init() {
  if (!configured()) {
    return;
  }
  for (int i = 0; i < 3; i++) {
    GPIO::configureOutput(k_pins[i], !Config::ActiveHigh);
  }
}

void shutdown() {
  if (!configured()) {
    return;
  }
  for (int i = 0; i < 3; i++) {
    drive(i, false);
    GPIO::configureAnalog(k_pins[i]);
  }
}

/* 1 kHz tick: 16-step software PWM (62.5 Hz) per channel, gated by the
 * blinking pattern. */
void tick(uint32_t nowMs) {
  if (!configured()) {
    return;
  }
  bool blinkOn = true;
  if (s_blinkPeriodMs != 0) {
    blinkOn = (nowMs % s_blinkPeriodMs) < s_blinkOnMs;
  }
  uint32_t phase = nowMs & 0xF;
  for (int i = 0; i < 3; i++) {
    drive(i, blinkOn && phase < s_duty[i]);
  }
}

static uint8_t dutyFor(uint8_t component) {
  return static_cast<uint8_t>((component * 16 + 127) / 255);
}

static void apply(KDColor c) {
  s_color = c;
  s_duty[0] = dutyFor(c.red());
  s_duty[1] = dutyFor(c.green());
  s_duty[2] = dutyFor(c.blue());
}

static bool allowed() {
  return !k_requiresNumWorksClearance ||
         Authentication::clearanceLevel() == Ion::Authentication::ClearanceLevel::NumWorks;
}

KDColor getColor() { return s_color; }

void setColor(KDColor c) {
  if (s_locked) {
    return;
  }
  if (!allowed()) {
    c = BasicColor::Black;
  }
  s_blinkPeriodMs = 0;
  apply(c);
}

void setBlinking(uint16_t periodInMilliseconds, float dutyCycle) {
  if (s_locked || !allowed()) {
    return;
  }
  if (dutyCycle < 0.0f) {
    dutyCycle = 0.0f;
  } else if (dutyCycle > 1.0f) {
    dutyCycle = 1.0f;
  }
  s_blinkOnMs = static_cast<uint16_t>(periodInMilliseconds * dutyCycle);
  s_blinkPeriodMs = periodInMilliseconds;
}

void setLock(bool locked) { s_locked = locked && allowed(); }

/* Charging indicator: orange while charging, green once charged, off when
 * unplugged. Leaves a locked (exam mode) color alone. */
KDColor updateColorWithPlugAndCharge() {
  if (s_locked) {
    return s_color;
  }
  KDColor c = BasicColor::Black;
  if (Ion::USB::isPlugged()) {
    c = Battery::isCharging() ? BasicColor::Orange : BasicColor::Green;
  }
  setColor(c);
  return s_color;
}

}  // namespace LED
}  // namespace Device
}  // namespace Ion
