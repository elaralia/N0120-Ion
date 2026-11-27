#include "clocks.h"

#include <config/port_board.h>
#include <stm32h725/lptim1.h>
#include <stm32h725/rcc.h>

#include "mmio.h"

namespace Ion {
namespace Device {
namespace Clocks {

using namespace STM32H725;

/* How the frequencies were obtained, for the debugger:
 *   (gdb) p 'Ion::Device::Clocks::g_clockSource' */
enum class Source : uint8_t {
  Unknown = 0,
  HSI,
  CSI,
  HSE,
  PLL1FromHSI,
  PLL1FromCSI,
  PLL1FromHSEConfigured,
  PLL1FromHSEMeasured,
  Measured,
};
volatile Source g_clockSource = Source::Unknown;
volatile uint32_t g_coreHz = 64000000;
volatile uint32_t g_hclkHz = 64000000;
volatile uint32_t g_apb1Hz = 64000000;
volatile uint32_t g_measuredCoreHz = 0;
volatile uint32_t g_hseHz = 0;

constexpr uint32_t k_hsiHz = 64000000;
constexpr uint32_t k_csiHz = 4000000;

uint32_t coreFrequency() { return g_coreHz; }
uint32_t hclkFrequency() { return g_hclkHz; }
uint32_t apb1Frequency() { return g_apb1Hz; }

// DWT ----------------------------------------------------------------------

constexpr uint32_t DEMCR = 0xE000EDFC;
constexpr uint32_t DWT_CTRL = 0xE0001000;
constexpr uint32_t DWT_CYCCNT = 0xE0001004;
constexpr uint32_t DWT_LAR = 0xE0001FB0;

void enableCycleCounter() {
  reg32(DEMCR) |= 1u << 24;     // TRCENA
  reg32(DWT_LAR) = 0xC5ACCE55;  // Cortex-M7: unlock DWT
  reg32(DWT_CYCCNT) = 0;
  reg32(DWT_CTRL) |= 1;  // CYCCNTENA
}

uint32_t cycles() { return reg32(DWT_CYCCNT); }

// Prescaler decoding (RM0468 §8.7) ------------------------------------------

static uint32_t ahbDivider(uint32_t code) {  // D1CPRE, HPRE (4 bits)
  if ((code & 0x8) == 0) {
    return 1;
  }
  static constexpr uint16_t k_div[8] = {2, 4, 8, 16, 64, 128, 256, 512};
  return k_div[code & 0x7];
}

static uint32_t apbDivider(uint32_t code) {  // D1PPRE, D2PPRE1 (3 bits)
  return (code & 0x4) ? (2u << (code & 0x3)) : 1;
}

static uint32_t hsiFrequency() {
  return k_hsiHz >> RCC::CR::Read().getHSIDIV();
}

/* Frequency of pll1_p_ck for a given PLL input frequency. */
static uint32_t pll1P(uint32_t sourceHz) {
  auto ckselr = RCC::PLLCKSELR::Read();
  auto cfgr = RCC::PLLCFGR::Read();
  auto divr = RCC::PLL1DIVR::Read();
  uint32_t divm = ckselr.getDIVM1();
  if (divm == 0) {
    return 0;  // prescaler disabled
  }
  // VCO = ref * (DIVN + 1 + FRACN / 2^13), computed in 64 bits
  uint64_t n = (uint64_t(divr.getDIVN1()) + 1) << 13;
  if (cfgr.getPLL1FRACEN()) {
    n += RCC::PLL1FRACR::Read().getFRACN1();
  }
  uint64_t vco = (uint64_t(sourceHz) * n / divm) >> 13;
  return static_cast<uint32_t>(vco / (divr.getDIVP1() + 1));
}

/* Core cycles per HSI cycle, measured with LPTIM1 clocked by per_ck = HSI. */
static uint32_t measureCoreFrequency() {
  auto d1ccipr = RCC::D1CCIPR::Read();
  auto d2ccip2r = RCC::D2CCIP2R::Read();
  uint32_t savedD1CCIPR = reg32<RCC::D1CCIPR>();
  uint32_t savedD2CCIP2R = reg32<RCC::D2CCIP2R>();
  uint32_t savedAPB1LENR = reg32<RCC::APB1LENR>();
  uint32_t savedCR = reg32<RCC::CR>();

  // HSI kernel clock on, per_ck = HSI, LPTIM1 kernel clock = per_ck
  reg32<RCC::CR>() |= (1u << 1) | 1u;  // HSIKERON | HSION
  waitFor(RCC::CR::k_address, 1u << 2, 1u << 2);
  d1ccipr.setCKPERSEL(0);
  d1ccipr.write();
  d2ccip2r.setLPTIM1SEL(5);
  d2ccip2r.write();
  reg32<RCC::APB1LENR>() |= 1u << 9;  // LPTIM1EN
  readBack(RCC::APB1LENR::k_address);

  reg32<LPTIM1::CR>() = 1;  // ENABLE
  reg32<LPTIM1::ARR>() = 0xFFFF;
  waitFor(LPTIM1::ISR::k_address, 1u << 4, 1u << 4);  // ARROK
  reg32<LPTIM1::CR>() = 1 | (1u << 2);                 // CNTSTRT

  /* CNT is in another clock domain: read until two reads agree. */
  auto readCount = []() {
    uint32_t a, b;
    do {
      a = reg32<LPTIM1::CNT>() & 0xFFFF;
      b = reg32<LPTIM1::CNT>() & 0xFFFF;
    } while (a != b);
    return a;
  };

  constexpr uint32_t k_hsiTicks = 48000;  // 0.75 ms at 64 MHz
  uint32_t start = readCount();
  uint32_t c0 = cycles();
  uint32_t elapsed;
  do {
    elapsed = (readCount() - start) & 0xFFFF;
  } while (elapsed < k_hsiTicks);
  uint32_t c1 = cycles();

  reg32<LPTIM1::CR>() = 0;
  reg32(RCC::D1CCIPR::k_address) = savedD1CCIPR;
  reg32(RCC::D2CCIP2R::k_address) = savedD2CCIP2R;
  reg32(RCC::APB1LENR::k_address) = savedAPB1LENR;
  // Only turn HSI back off if it was off and is not the system clock.
  if (!(savedCR & 1) && RCC::CFGR::Read().getSWS() != 0) {
    reg32<RCC::CR>() &= ~1u;
  }
  reg32<RCC::CR>() = (reg32<RCC::CR>() & ~(1u << 1)) | (savedCR & (1u << 1));

  uint64_t coreCycles = c1 - c0;
  return static_cast<uint32_t>(coreCycles * k_hsiHz / elapsed);
}

void init() {
  enableCycleCounter();

  uint32_t sysHz = 0;
  switch (RCC::CFGR::Read().getSWS()) {
    case 0:
      sysHz = hsiFrequency();
      g_clockSource = Source::HSI;
      break;
    case 1:
      sysHz = k_csiHz;
      g_clockSource = Source::CSI;
      break;
    case 2:
      sysHz = Port::Board::Clocks::HSEFrequency;
      g_clockSource = Source::HSE;
      break;
    case 3:
      switch (RCC::PLLCKSELR::Read().getPLLSRC()) {
        case 0:
          sysHz = pll1P(hsiFrequency());
          g_clockSource = Source::PLL1FromHSI;
          break;
        case 1:
          sysHz = pll1P(k_csiHz);
          g_clockSource = Source::PLL1FromCSI;
          break;
        case 2:
          if (Port::Board::Clocks::HSEFrequency != 0) {
            sysHz = pll1P(Port::Board::Clocks::HSEFrequency);
            g_clockSource = Source::PLL1FromHSEConfigured;
          }
          break;
        default:
          break;
      }
      break;
    default:
      break;
  }

  auto d1cfgr = RCC::D1CFGR::Read();
  uint32_t cpuDivider = ahbDivider(d1cfgr.getD1CPRE());
  uint32_t hclkDivider = cpuDivider * ahbDivider(d1cfgr.getHPRE());

  if (sysHz == 0) {
    /* Unknown source frequency: measure, then (PLL from HSE) infer the
     * crystal, rounded to 1 MHz, to get exact numbers back. */
    uint32_t measured = measureCoreFrequency();
    g_measuredCoreHz = measured;
    sysHz = measured * cpuDivider;
    g_clockSource = Source::Measured;
    if (RCC::CFGR::Read().getSWS() == 3 && RCC::PLLCKSELR::Read().getPLLSRC() == 2) {
      uint32_t perMHz = pll1P(1000000);  // pll1_p for a 1 MHz input
      if (perMHz != 0) {
        uint32_t hseMHz = (sysHz + perMHz / 2) / perMHz;
        uint32_t exact = pll1P(hseMHz * 1000000);
        // Accept the rounding only if it is within 2 % of the measurement.
        int64_t error = int64_t(exact) - int64_t(sysHz);
        if (error < 0) {
          error = -error;
        }
        if (hseMHz >= 4 && hseMHz <= 50 && error * 50 < int64_t(sysHz)) {
          g_hseHz = hseMHz * 1000000;
          sysHz = exact;
          g_clockSource = Source::PLL1FromHSEMeasured;
        }
      }
    }
  }

  g_coreHz = sysHz / cpuDivider;
  g_hclkHz = sysHz / hclkDivider;
  g_apb1Hz = g_hclkHz / apbDivider(RCC::D2CFGR::Read().getD2PPRE1());
}

bool enableHSI48() {
  auto cr = RCC::CR::Read();
  if (cr.getRC48RDY()) {
    return true;
  }
  cr.setRC48ON(1);
  cr.write();
  return waitFor(RCC::CR::k_address, 1u << 13, 1u << 13);
}

// Stop-mode save / restore ----------------------------------------------------

struct SavedClocks {
  uint32_t cr, cfgr, d1cfgr, d2cfgr, d3cfgr, pllckselr, pllcfgr;
  uint32_t pll1divr, pll1fracr, pll2divr, pll2fracr, pll3divr, pll3fracr;
  bool valid;
};
static SavedClocks s_saved;

void saveConfiguration() {
  s_saved.cr = reg32<RCC::CR>();
  s_saved.cfgr = reg32<RCC::CFGR>();
  s_saved.d1cfgr = reg32<RCC::D1CFGR>();
  s_saved.d2cfgr = reg32<RCC::D2CFGR>();
  s_saved.d3cfgr = reg32<RCC::D3CFGR>();
  s_saved.pllckselr = reg32<RCC::PLLCKSELR>();
  s_saved.pllcfgr = reg32<RCC::PLLCFGR>();
  s_saved.pll1divr = reg32<RCC::PLL1DIVR>();
  s_saved.pll1fracr = reg32<RCC::PLL1FRACR>();
  s_saved.pll2divr = reg32<RCC::PLL2DIVR>();
  s_saved.pll2fracr = reg32<RCC::PLL2FRACR>();
  s_saved.pll3divr = reg32<RCC::PLL3DIVR>();
  s_saved.pll3fracr = reg32<RCC::PLL3FRACR>();
  s_saved.valid = true;
}

/* After Stop mode the system runs from HSI (STOPWUCK = 0) with every PLL
 * and HSE off; the prescalers and PLL settings are retained. Turn the
 * oscillators and PLLs back on the way they were, then switch SYSCLK back.
 * Flash wait states and voltage scaling are retained across Stop too. */
void restoreConfiguration() {
  if (!s_saved.valid) {
    return;
  }
  constexpr uint32_t HSEON = 1u << 16, HSERDY = 1u << 17, HSEBYP = 1u << 18;
  constexpr uint32_t PLLON[3] = {1u << 24, 1u << 26, 1u << 28};
  constexpr uint32_t PLLRDY[3] = {1u << 25, 1u << 27, 1u << 29};
  constexpr uint32_t CSION = 1u << 7, CSIRDY = 1u << 8;
  constexpr uint32_t RC48ON = 1u << 12, RC48RDY = 1u << 13;

  if (s_saved.cr & HSEON) {
    reg32<RCC::CR>() |= (s_saved.cr & HSEBYP);
    reg32<RCC::CR>() |= HSEON;
    waitFor(RCC::CR::k_address, HSERDY, HSERDY);
  }
  if (s_saved.cr & CSION) {
    reg32<RCC::CR>() |= CSION;
    waitFor(RCC::CR::k_address, CSIRDY, CSIRDY);
  }
  if (s_saved.cr & RC48ON) {
    reg32<RCC::CR>() |= RC48ON;
    waitFor(RCC::CR::k_address, RC48RDY, RC48RDY);
  }
  for (int i = 0; i < 3; i++) {
    if (s_saved.cr & PLLON[i]) {
      reg32<RCC::CR>() |= PLLON[i];
      waitFor(RCC::CR::k_address, PLLRDY[i], PLLRDY[i]);
    }
  }
  uint32_t sw = s_saved.cfgr & 0x7;
  reg32<RCC::CFGR>() = (reg32<RCC::CFGR>() & ~0x7u) | sw;
  waitFor(RCC::CFGR::k_address, 0x7u << 3, sw << 3);
}

}  // namespace Clocks
}  // namespace Device
}  // namespace Ion
