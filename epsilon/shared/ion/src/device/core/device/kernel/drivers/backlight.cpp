#include "backlight.h"

#include <config/port_board.h>
#include <ion/backlight.h>

#include "gpio.h"
#include "nvic.h"
#include "pwm.h"
#include "timing.h"

namespace Ion {
namespace Device {
namespace Backlight {

namespace Config = Port::Board::Backlight;

/* The bootloader leaves the backlight on at full brightness (logo). */
static uint8_t s_brightness = Ion::Backlight::MaxBrightness;
static int s_level = Config::NumberOfLevels - 1;  // PulseCount: current step
static bool s_enabled = true;

constexpr bool k_pwm = Config::DriverMode == Config::Mode::PWM;

static bool configured() {
  if (!Config::Configured) {
    return false;
  }
  return k_pwm ? PWM::isValid(Config::PWMChannel) : Port::Board::isValid(Config::EnablePin);
}

void init() {
  if (!configured()) {
    return;
  }
  if constexpr (k_pwm) {
    PWM::init(Config::PWMChannel, Config::PWMFrequency);
    PWM::setDuty(Config::PWMChannel, 1.0f);
    s_enabled = true;
    s_brightness = Ion::Backlight::MaxBrightness;
    return;
  }
  GPIO::configureOutput(Config::EnablePin, true);
  Ion::Timing::usleep(50);
  s_enabled = true;
  s_level = Config::NumberOfLevels - 1;  // pulse drivers power up at max
  s_brightness = Ion::Backlight::MaxBrightness;
}

void shutdown() {
  if (!configured()) {
    return;
  }
  if constexpr (k_pwm) {
    PWM::shutdown(Config::PWMChannel);
    s_enabled = false;
    return;
  }
  GPIO::write(Config::EnablePin, false);
  GPIO::configureAnalog(Config::EnablePin);
  s_enabled = false;
}

/* RT9365/AW9364-style 1-wire dimming: each low pulse (0.5-500 us) steps one
 * level down, wrapping from the lowest to the highest. Holding the line low
 * for > 500 us turns the driver off, hence the masked interrupts. */
static void sendPulses(int n) {
  NVIC::CriticalSection cs;
  for (int i = 0; i < n; i++) {
    GPIO::write(Config::EnablePin, false);
    Ion::Timing::usleep(20);
    GPIO::write(Config::EnablePin, true);
    Ion::Timing::usleep(20);
  }
}

void setBrightness(uint8_t b) {
  if (b > Ion::Backlight::MaxBrightness) {
    b = Ion::Backlight::MaxBrightness;
  }
  s_brightness = b;
  if (!configured()) {
    return;
  }
  if constexpr (k_pwm) {
    if (!s_enabled) {
      PWM::init(Config::PWMChannel, Config::PWMFrequency);
      s_enabled = true;
    }
    // Perceived brightness is roughly quadratic in duty cycle.
    float x = float(b) / float(Ion::Backlight::MaxBrightness);
    PWM::setDuty(Config::PWMChannel, x * x);
    return;
  }
  if (b == 0) {
    GPIO::write(Config::EnablePin, false);
    s_enabled = false;
    return;
  }
  if (!s_enabled) {
    GPIO::configureOutput(Config::EnablePin, true);
    Ion::Timing::usleep(50);
    s_enabled = true;
    s_level = Config::NumberOfLevels - 1;
  }
  if constexpr (Config::DriverMode == Config::Mode::PulseCount) {
    constexpr int n = Config::NumberOfLevels;
    // Map 1..240 onto levels 0..n-1 (0 = dimmest step that is still on)
    int target = (int(b) * (n - 1) + Ion::Backlight::MaxBrightness / 2) /
                 Ion::Backlight::MaxBrightness;
    int pulses = ((s_level - target) % n + n) % n;
    sendPulses(pulses);
    s_level = target;
  }
}

uint8_t brightness() { return s_brightness; }

}  // namespace Backlight
}  // namespace Device
}  // namespace Ion
