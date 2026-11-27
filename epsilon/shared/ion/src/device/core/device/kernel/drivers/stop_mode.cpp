#include "stop_mode.h"

#include <stm32h725/exti.h>
#include <stm32h725/pwr.h>
#include <stm32h725/rcc.h>
#include <stm32h725/syscfg.h>

#include "gpio.h"
#include "mmio.h"
#include "nvic.h"
#include "placement.h"
#include "timing.h"

namespace Ion {
namespace Device {
namespace StopMode {

using namespace STM32H725;

volatile uint32_t g_stopCount = 0;
volatile uint32_t g_clockRestoreFailures = 0;

/* Clock state to rebuild after wake-up, captured right before Stop. */
struct Saved {
  uint32_t cr;    // RCC_CR: which oscillators / PLLs were on
  uint32_t cfgr;  // RCC_CFGR: SW (system clock switch)
};
KERNEL_DTCM static Saved s_saved;

#define REG(a) (*reinterpret_cast<volatile uint32_t*>(a))

KERNEL_RAMFUNC_INLINE bool ramWaitSet(uint32_t address, uint32_t mask) {
  for (uint32_t spins = 2000000; spins; spins--) {
    if (REG(address) & mask) {
      return true;
    }
  }
  return false;
}

/* Runs entirely from ITCM with PRIMASK set. Returns the number of clock
 * waits that timed out (0 = all good). */
KERNEL_RAMFUNC uint32_t ram_stop_and_restore(const Saved* s) {
  constexpr uint32_t SCR = 0xE000ED10, SLEEPDEEP = 1u << 2;
  constexpr uint32_t RCC_CR = 0x58024400, RCC_CFGR = 0x58024410;
  constexpr uint32_t PWR_D3CR = 0x58024818, VOSRDY = 1u << 13;
  constexpr uint32_t HSEON = 1u << 16, HSERDY = 1u << 17, HSEBYP = 1u << 18;
  constexpr uint32_t CSION = 1u << 7, CSIRDY = 1u << 8;
  constexpr uint32_t RC48ON = 1u << 12, RC48RDY = 1u << 13;
  constexpr uint32_t PLL1ON = 1u << 24;  // PLLxON = 24 + 2x, PLLxRDY = 25 + 2x
  uint32_t failures = 0;

  REG(SCR) |= SLEEPDEEP;
  asm volatile("dsb 0xF\n wfi\n isb 0xF" ::: "memory");
  REG(SCR) &= ~SLEEPDEEP;

  // Running on HSI. Wait for the regulator to be back at its run level.
  failures += !ramWaitSet(PWR_D3CR, VOSRDY);
  if (s->cr & HSEON) {
    REG(RCC_CR) |= s->cr & HSEBYP;
    REG(RCC_CR) |= HSEON;
    failures += !ramWaitSet(RCC_CR, HSERDY);
  }
  if (s->cr & CSION) {
    REG(RCC_CR) |= CSION;
    failures += !ramWaitSet(RCC_CR, CSIRDY);
  }
  if (s->cr & RC48ON) {
    REG(RCC_CR) |= RC48ON;
    failures += !ramWaitSet(RCC_CR, RC48RDY);
  }
  for (uint32_t pll = 0; pll < 3; pll++) {
    uint32_t on = PLL1ON << (2 * pll);
    if (s->cr & on) {
      REG(RCC_CR) |= on;
      failures += !ramWaitSet(RCC_CR, on << 1);
    }
  }
  uint32_t sw = s->cfgr & 7;
  REG(RCC_CFGR) = (REG(RCC_CFGR) & ~7u) | sw;
  for (uint32_t spins = 2000000; spins && ((REG(RCC_CFGR) >> 3) & 7) != sw; spins--) {
  }
  failures += ((REG(RCC_CFGR) >> 3) & 7) != sw;
  asm volatile("dsb 0xF\n isb 0xF" ::: "memory");
  return failures;
}

// EXTI (RM0468 §20) -----------------------------------------------------------

static int irqForLine(int line) {
  if (line <= 4) {
    return 6 + line;  // EXTI0..EXTI4
  }
  return line <= 9 ? 23 : 40;  // EXTI9_5, EXTI15_10
}

static void configureLine(const WakeUpLine& w) {
  int line = w.pin.number;
  // Route the line to the pin's port (SYSCFG_EXTICRx, 4 bits per line).
  reg32<RCC::APB4ENR>() |= 1u << 1;  // SYSCFGEN
  readBack(RCC::APB4ENR::k_address);
  uint32_t exticr = SYSCFG::EXTICR1::k_address + 4 * (line / 4);
  int shift = 4 * (line % 4);
  reg32(exticr) = (reg32(exticr) & ~(0xFu << shift)) | (uint32_t(w.pin.port) << shift);
  uint32_t bit = 1u << line;
  reg32<EXTI::RTSR1>() = w.risingEdge ? (reg32<EXTI::RTSR1>() | bit) : (reg32<EXTI::RTSR1>() & ~bit);
  reg32<EXTI::FTSR1>() = w.fallingEdge ? (reg32<EXTI::FTSR1>() | bit) : (reg32<EXTI::FTSR1>() & ~bit);
  reg32<EXTI::CPUPR1>() = bit;  // clear pending
  reg32<EXTI::CPUIMR1>() |= bit;
  int irq = irqForLine(line);
  NVIC::clearPending(irq);
  NVIC::enable(irq);  // masked by PRIMASK: only wakes WFI
}

static void releaseLine(const WakeUpLine& w) {
  int line = w.pin.number;
  uint32_t bit = 1u << line;
  reg32<EXTI::CPUIMR1>() &= ~bit;
  reg32<EXTI::RTSR1>() &= ~bit;
  reg32<EXTI::FTSR1>() &= ~bit;
  reg32<EXTI::CPUPR1>() = bit;
  int irq = irqForLine(line);
  NVIC::disable(irq);
  NVIC::clearPending(irq);
}

bool enter(const WakeUpLine* lines, int numberOfLines) {
  // Validate: real pins, distinct EXTI lines.
  if (numberOfLines < 1 || numberOfLines > 2) {
    return false;
  }
  for (int i = 0; i < numberOfLines; i++) {
    if (!Port::Board::isValid(lines[i].pin)) {
      return false;
    }
  }
  if (numberOfLines == 2 && lines[0].pin.number == lines[1].pin.number) {
    return false;  // both on the same EXTI line
  }

  NVIC::CriticalSection cs;
  Timing::shutdown();
  reg32(NVIC::ICSR) = 1u << 25;  // PENDSTCLR: drop a pending SysTick

  for (int i = 0; i < numberOfLines; i++) {
    configureLine(lines[i]);
  }
  // Stop (not Standby) for D1/D2/D3, clear old Stop/Standby flags.
  reg32<PWR::CPUCR>() = (reg32<PWR::CPUCR>() & ~0b111u) | (1u << 9);

  s_saved.cr = reg32<RCC::CR>();
  s_saved.cfgr = reg32<RCC::CFGR>();
  uint32_t failures = ram_stop_and_restore(&s_saved);
  g_stopCount = g_stopCount + 1;
  g_clockRestoreFailures = g_clockRestoreFailures + failures;

  for (int i = 0; i < numberOfLines; i++) {
    releaseLine(lines[i]);
  }
  Timing::init();
  return true;
}

}  // namespace StopMode
}  // namespace Device
}  // namespace Ion
