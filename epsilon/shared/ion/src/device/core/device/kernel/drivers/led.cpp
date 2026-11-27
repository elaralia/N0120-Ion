#include "led.h"

#include <config/port_board.h>
#include <kandinsky/basic_color.h>
#include <ion/authentication.h>
#include <ion/usb.h>

#include "authentication.h"
#include "battery.h"
#include "gpio.h"
#include "pwm.h"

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
static volatile bool s_blinkPhaseOn = true;
static bool s_locked = false;

constexpr bool k_timerPWM = Config::LEDDrive == Config::Drive::TimerPWM;
static constexpr Port::Board::Pin k_pins[3] = {Config::RedPin, Config::GreenPin,
                                               Config::BluePin};
static constexpr Port::Board::PWMOutput k_pwm[3] = {Config::RedPWM, Config::GreenPWM,
                                                   Config::BluePWM};

static bool configured() {
  if (!Config::Configured) {
    return false;
  }
  for (int i = 0; i < 3; i++) {
    if (k_timerPWM ? !PWM::isValid(k_pwm[i]) : !Port::Board::isValid(k_pins[i])) {
      return false;
    }
  }
  return true;
}

static void drive(int channel, bool on) {
  GPIO::write(k_pins[channel], on == Config::ActiveHigh);
}

/* TimerPWM: push the current colour (or black during a blink-off phase). */
static void updateTimerOutputs() {
  uint8_t c[3] = {s_color.red(), s_color.green(), s_color.blue()};
  for (int i = 0; i < 3; i++) {
    PWM::setDuty(k_pwm[i], s_blinkPhaseOn ? float(c[i]) / 255.0f : 0.0f);
  }
}

void init() {
  if (!configured()) {
    return;
  }
  for (int i = 0; i < 3; i++) {
    if constexpr (k_timerPWM) {
      PWM::init(k_pwm[i], Config::PWMFrequency);
    } else {
      GPIO::configureOutput(k_pins[i], !Config::ActiveHigh);
    }
  }
}

void shutdown() {
  if (!configured()) {
    return;
  }
  for (int i = 0; i < 3; i++) {
    if constexpr (k_timerPWM) {
      PWM::shutdown(k_pwm[i]);
    } else {
      drive(i, false);
      GPIO::configureAnalog(k_pins[i]);
    }
  }
}

/* 1 kHz tick. GPIO drive: 16-step software PWM (62.5 Hz) per channel, gated
 * by the blinking pattern. TimerPWM: only the blink transitions. */
void tick(uint32_t nowMs) {
  if (!configured()) {
    return;
  }
  bool blinkOn = true;
  if (s_blinkPeriodMs != 0) {
    blinkOn = (nowMs % s_blinkPeriodMs) < s_blinkOnMs;
  }
  if constexpr (k_timerPWM) {
    if (blinkOn != s_blinkPhaseOn) {
      s_blinkPhaseOn = blinkOn;
      updateTimerOutputs();
    }
    return;
  }
  uint32_t phase = nowMs & 0xF;
  for (int i = 0; i < 3; i++) {
    drive(i, blinkOn && phase < s_duty[i]);
  }
}

/* Before Stop mode (no SysTick): leave the LED in a steady on/off state
 * that the GPIOs / timer hold on their own. */
void freezeForStop() {
  if (!configured()) {
    return;
  }
  if constexpr (!k_timerPWM) {
    for (int i = 0; i < 3; i++) {
      drive(i, s_duty[i] >= 8);
    }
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
  if constexpr (k_timerPWM) {
    if (configured()) {
      updateTimerOutputs();
    }
  }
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
  s_blinkPhaseOn = true;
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
  if (periodInMilliseconds == 0) {
    s_blinkPhaseOn = true;
    apply(s_color);
  }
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
