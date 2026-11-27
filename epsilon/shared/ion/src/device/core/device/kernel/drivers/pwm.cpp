#include "pwm.h"

#include <stm32h725/rcc.h>

#include "clocks.h"
#include "gpio.h"
#include "mmio.h"

namespace Ion {
namespace Device {
namespace PWM {

using namespace STM32H725;

struct TimerInfo {
  uint8_t number;
  uint32_t base;
  uint32_t enableRegister;  // RCC APBxENR address
  uint8_t enableBit;
  bool apb2;      // clocked from D2 APB2 (else APB1)
  bool bits32;    // 32-bit counter
  bool advanced;  // has BDTR.MOE (TIM1/8/15/16/17)
  uint8_t channels;
};

constexpr TimerInfo k_timers[] = {
    {1, 0x40010000, RCC::APB2ENR::k_address, 0, true, false, true, 4},
    {2, 0x40000000, RCC::APB1LENR::k_address, 0, false, true, false, 4},
    {3, 0x40000400, RCC::APB1LENR::k_address, 1, false, false, false, 4},
    {4, 0x40000800, RCC::APB1LENR::k_address, 2, false, false, false, 4},
    {5, 0x40000C00, RCC::APB1LENR::k_address, 3, false, true, false, 4},
    {8, 0x40010400, RCC::APB2ENR::k_address, 1, true, false, true, 4},
    {12, 0x40001800, RCC::APB1LENR::k_address, 6, false, false, false, 2},
    {13, 0x40001C00, RCC::APB1LENR::k_address, 7, false, false, false, 1},
    {14, 0x40002000, RCC::APB1LENR::k_address, 8, false, false, false, 1},
    {15, 0x40014000, RCC::APB2ENR::k_address, 16, true, false, true, 2},
    {16, 0x40014400, RCC::APB2ENR::k_address, 17, true, false, true, 1},
    {17, 0x40014800, RCC::APB2ENR::k_address, 18, true, false, true, 1},
    {23, 0x4000E000, RCC::APB1HENR::k_address, 24, false, true, false, 4},
    {24, 0x4000E400, RCC::APB1HENR::k_address, 25, false, true, false, 4},
};

constexpr uint32_t CR1 = 0x00, EGR = 0x14, CCMR1 = 0x18, CCMR2 = 0x1C,
                   CCER = 0x20, PSC = 0x28, ARR = 0x2C, CCR1 = 0x34, BDTR = 0x44;

static const TimerInfo* find(uint8_t number) {
  for (const TimerInfo& t : k_timers) {
    if (t.number == number) {
      return &t;
    }
  }
  return nullptr;
}

bool isValid(const Output& o) {
  const TimerInfo* t = find(o.timer);
  return t != nullptr && o.channel >= 1 && o.channel <= t->channels &&
         Port::Board::isValid(o.pin) && (!o.complementary || t->advanced);
}

/* Timer kernel clock (RM0468 §8.5.9): x1 if the APB prescaler is 1, else x2
 * (RCC_CFGR.TIMPRE = 0); with TIMPRE = 1, HCLK if the prescaler <= 4. */
static uint32_t timerClock(const TimerInfo& t) {
  uint32_t d2cfgr = reg32<RCC::D2CFGR>();
  uint32_t code = t.apb2 ? (d2cfgr >> 8) & 7 : (d2cfgr >> 4) & 7;
  uint32_t divider = (code & 4) ? (2u << (code & 3)) : 1;
  uint32_t hclk = Clocks::hclkFrequency();
  uint32_t pclk = hclk / divider;
  bool timpre = (reg32<RCC::CFGR>() >> 15) & 1;
  if (!timpre) {
    return divider == 1 ? pclk : 2 * pclk;
  }
  return divider <= 4 ? hclk : 4 * pclk;
}

static uint32_t ccrAddress(const TimerInfo& t, uint8_t channel) {
  return t.base + CCR1 + 4 * (channel - 1);
}

bool init(const Output& o, uint32_t frequencyHz) {
  if (!isValid(o) || frequencyHz == 0) {
    return false;
  }
  const TimerInfo& t = *find(o.timer);
  reg32(t.enableRegister) |= 1u << t.enableBit;
  readBack(t.enableRegister);

  if ((reg32(t.base + CR1) & 1) == 0) {
    // Not running yet: set the time base.
    uint32_t ticks = timerClock(t) / frequencyHz;
    uint32_t maxArr = t.bits32 ? 0xFFFFFFFF : 0xFFFF;
    uint32_t prescaler = 1;
    while (ticks / prescaler - 1 > maxArr && prescaler < 0x10000) {
      prescaler++;
    }
    reg32(t.base + PSC) = prescaler - 1;
    reg32(t.base + ARR) = ticks / prescaler - 1;
  }

  // PWM mode 1 with preload on the channel's compare register.
  uint32_t ccmr = t.base + (o.channel <= 2 ? CCMR1 : CCMR2);
  int shift = (o.channel % 2 == 1) ? 0 : 8;
  uint32_t field = (0b110u << 4) | (1u << 3);  // OCxM = 110, OCxPE
  reg32(ccmr) = (reg32(ccmr) & ~((0xFFu << shift) | (1u << (16 + shift)))) | (field << shift);
  reg32(ccrAddress(t, o.channel)) = 0;

  int ccerShift = 4 * (o.channel - 1);
  uint32_t enable = o.complementary ? (1u << (ccerShift + 2)) : (1u << ccerShift);
  uint32_t polarity = o.activeLow ? (o.complementary ? (1u << (ccerShift + 3))
                                                     : (1u << (ccerShift + 1)))
                                  : 0;
  reg32(t.base + CCER) = (reg32(t.base + CCER) & ~(0xFu << ccerShift)) | enable | polarity;
  if (t.advanced) {
    reg32(t.base + BDTR) |= 1u << 15;  // MOE: main output enable
  }
  reg32(t.base + EGR) = 1;                 // UG: load PSC/ARR/CCR
  reg32(t.base + CR1) |= (1u << 7) | 1u;  // ARPE | CEN

  GPIO::configureAlternate(o.pin, o.alternateFunction, GPIO::Speed::Low);
  return true;
}

void setDuty(const Output& o, float duty) {
  if (!isValid(o)) {
    return;
  }
  const TimerInfo& t = *find(o.timer);
  if (duty < 0.0f) {
    duty = 0.0f;
  } else if (duty > 1.0f) {
    duty = 1.0f;
  }
  uint32_t period = reg32(t.base + ARR) + 1;
  reg32(ccrAddress(t, o.channel)) = static_cast<uint32_t>(duty * float(period) + 0.5f);
}

void shutdown(const Output& o) {
  if (!isValid(o)) {
    return;
  }
  const TimerInfo& t = *find(o.timer);
  int ccerShift = 4 * (o.channel - 1);
  reg32(t.base + CCER) &= ~(0xFu << ccerShift);
  GPIO::configureAnalog(o.pin);
  if ((reg32(t.base + CCER) & 0x5555) == 0) {  // no CCxE / CCxNE left
    reg32(t.base + CR1) &= ~1u;
  }
}

}  // namespace PWM
}  // namespace Device
}  // namespace Ion
