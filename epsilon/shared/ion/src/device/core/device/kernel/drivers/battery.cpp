#include "battery.h"

#include <config/port_board.h>
#include <stm32h725/adc1.h>
#include <stm32h725/adc3.h>
#include <stm32h725/rcc.h>

#include "clocks.h"
#include "gpio.h"
#include "mmio.h"
#include "timing.h"

namespace Ion {
namespace Device {
namespace Battery {

namespace Config = Port::Board::Battery;
using Ion::Battery::Charge;

/* STM32H725 ADCs (RM0468 §25): ADC1/ADC2 are 16-bit with channel
 * preselection (PCSEL) and BOOST; ADC3 is a different 12-bit block without
 * them. Register offsets are shared. */
constexpr uint32_t k_adcBase[4] = {0, 0x40022000, 0x40022100, 0x58026000};
constexpr uint32_t k_adcCommonCCR[4] = {0, 0x40022308, 0x40022308, 0x58026308};
constexpr uint32_t ISR = 0x00, CR = 0x08, CFGR = 0x0C, SMPR1 = 0x14,
                   SMPR2 = 0x18, PCSEL = 0x1C, SQR1 = 0x30, DR = 0x40;
constexpr bool k_isADC3 = Config::ADCInstance == 3;
constexpr uint32_t k_base = k_adcBase[Config::ADCInstance];
constexpr float k_fullScale = k_isADC3 ? 4095.0f : 65535.0f;

static_assert(Config::ADCInstance >= 1 && Config::ADCInstance <= 3, "ADC1..3");
static_assert(Config::ADCChannel >= 0 && Config::ADCChannel <= 19, "channel");

static bool s_adcReady = false;
static Charge s_level = Charge::FULL;
static bool s_levelValid = false;

static bool configured() { return Config::Configured; }

static bool initADC() {
  if (k_isADC3) {
    reg32<STM32H725::RCC::AHB4ENR>() |= 1u << 24;  // ADC3EN
  } else {
    reg32<STM32H725::RCC::AHB1ENR>() |= 1u << 5;  // ADC12EN
  }
  readBack(STM32H725::RCC::AHB1ENR::k_address);

  uint32_t cr = reg32(k_base + CR);
  if (cr & 1u) {  // ADEN: already set up by the bootloader, reuse it
    return true;
  }
  /* Clock: synchronous HCLK/4 when that is within the 50 MHz limit,
   * otherwise keep the asynchronous kernel clock the bootloader chose
   * (RCC_D3CCIPR.ADCSEL) and divide it by 8. */
  uint32_t ccr = reg32(k_adcCommonCCR[Config::ADCInstance]);
  ccr &= ~((3u << 16) | (0xFu << 18));
  if (Clocks::hclkFrequency() / 4 <= 50000000) {
    ccr |= 3u << 16;  // CKMODE = HCLK/4
  } else {
    ccr |= 4u << 18;  // PRESC = /8 on the async clock
  }
  reg32(k_adcCommonCCR[Config::ADCInstance]) = ccr;

  // Leave deep power-down, enable the regulator, wait for it (>= 10 us).
  cr &= ~(1u << 29);  // DEEPPWD
  cr |= 1u << 28;     // ADVREGEN
  if (!k_isADC3) {
    cr |= 3u << 8;  // BOOST for up to 50 MHz
  }
  reg32(k_base + CR) = cr;
  Ion::Timing::usleep(20);

  // Single-ended offset calibration (+ linearity on ADC1/2)
  cr = reg32(k_base + CR) & ~(1u << 30);  // ADCALDIF = 0
  if (!k_isADC3) {
    cr |= 1u << 16;  // ADCALLIN
  }
  reg32(k_base + CR) = cr | (1u << 31);  // ADCAL
  if (!waitFor(k_base + CR, 1u << 31, 0)) {
    return false;
  }

  reg32(k_base + ISR) = 1u;  // clear ADRDY
  reg32(k_base + CR) |= 1u;  // ADEN
  return waitFor(k_base + ISR, 1u, 1u);
}

static uint32_t sample() {
  constexpr int ch = Config::ADCChannel;
  if (!k_isADC3) {
    reg32(k_base + PCSEL) |= 1u << ch;
  }
  // Longest sampling time: the Vbat divider is high impedance.
  uint32_t smpr = k_base + (ch < 10 ? SMPR1 : SMPR2);
  int shift = 3 * (ch % 10);
  reg32(smpr) = (reg32(smpr) & ~(7u << shift)) | (7u << shift);
  reg32(k_base + SQR1) = uint32_t(ch) << 6;  // one conversion: channel ch
  reg32(k_base + ISR) = 1u << 2;             // clear EOC
  reg32(k_base + CR) |= 1u << 2;             // ADSTART
  if (!waitFor(k_base + ISR, 1u << 2, 1u << 2, 200000)) {
    return 0;
  }
  return reg32(k_base + DR) & 0xFFFF;
}

void init() {
  if (!configured()) {
    return;
  }
  if (Port::Board::isValid(Config::ChargingPin)) {
    GPIO::configureInput(Config::ChargingPin, GPIO::Pull::Up);
  }
  s_adcReady = initADC();
}

bool isCharging() {
  if (!configured() || !Port::Board::isValid(Config::ChargingPin)) {
    return false;
  }
  return GPIO::read(Config::ChargingPin) != Config::ChargingActiveLow;
}

float voltage() {
  if (!configured() || !s_adcReady) {
    return 4.2f;  // unknown: report a full battery rather than "empty"
  }
  constexpr int k_samples = 8;
  uint32_t sum = 0;
  for (int i = 0; i < k_samples; i++) {
    sum += sample();
  }
  float adcVolts = (float(sum) / k_samples) / k_fullScale * Config::ADCReferenceVoltage;
  return adcVolts * Config::DividerRatio;
}

/* Thresholds for a single-cell Li-ion under light load. ESTIMATES: tune
 * them against the stock firmware's battery icon. A hysteresis keeps the
 * icon from flickering between two levels. */
Charge level(bool forceLevelUpdate) {
  constexpr int k_thresholds = 5;
  constexpr float k_threshold[k_thresholds] = {3.60f, 3.70f, 3.76f, 3.85f, 3.95f};
  constexpr float k_hysteresis = 0.02f;
  float v = voltage();
  int previous = s_levelValid && !forceLevelUpdate ? static_cast<int>(s_level) : -1;
  int next = k_thresholds;  // FULL
  for (int i = 0; i < k_thresholds; i++) {
    float t = k_threshold[i];
    if (previous >= 0) {
      t += (i < previous) ? -k_hysteresis : k_hysteresis;
    }
    if (v < t) {
      next = i;
      break;
    }
  }
  s_level = static_cast<Charge>(next);
  s_levelValid = true;
  return s_level;
}

}  // namespace Battery
}  // namespace Device
}  // namespace Ion
