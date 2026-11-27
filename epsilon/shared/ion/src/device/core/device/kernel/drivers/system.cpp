#include "system.h"

#include <config/board.h>
#include <config/port_board.h>
#include <ion/crc.h>
#include <shared/drivers/serial_number.h>
#include <stm32h725/rcc.h>
#include <stm32h725/rng.h>

#include "clocks.h"
#include "cortex.h"
#include "mmio.h"
#include "userland_memory.h"

#if !defined(DEBUG) || !defined(ASSERTIONS) || !defined(IN_FACTORY) || \
    !defined(EMBED_EXTRA_DATA)
#error This file expects DEBUG, ASSERTIONS, IN_FACTORY and EMBED_EXTRA_DATA
#endif

namespace Ion {
namespace Device {
namespace System {

using namespace STM32H725;

static Ion::Reset::ResetType s_lastResetType = Ion::Reset::ResetType::Hardware;
static bool s_rngReady = false;

static bool initRNG() {
  if (!Clocks::enableHSI48()) {
    return false;
  }
  auto ccip = RCC::D2CCIP2R::Read();
  ccip.setRNGSEL(0);  // hsi48_ck
  ccip.write();
  reg32<RCC::AHB2ENR>() |= 1u << 6;  // RNGEN
  readBack(RCC::AHB2ENR::k_address);
  reg32<RNG::CR>() |= 1u << 2;  // RNGEN
  return true;
}

void init() {
  /* RCC_RSR: software (SYSRESETREQ) and watchdog resets count as
   * "Software" (crash or Reset::core), anything else as "Hardware". The
   * bootloader may already have consumed the flags, in which case this
   * reads as Hardware. */
  uint32_t rsr = reg32<RCC::RSR>();
  constexpr uint32_t SFTRSTF = 1u << 24, IWDG1RSTF = 1u << 26, WWDG1RSTF = 1u << 28;
  s_lastResetType = (rsr & (SFTRSTF | IWDG1RSTF | WWDG1RSTF)) ? Ion::Reset::ResetType::Software
                                                               : Ion::Reset::ResetType::Hardware;
  reg32<RCC::RSR>() |= 1u << 16;  // RMVF: clear for next boot
  s_rngReady = initRNG();
}

extern "C" uintptr_t __stack_chk_guard;

void seedStackCanary() { __stack_chk_guard = random(); }

void resetCore() { Cortex::resetCore(); }

Ion::Reset::ResetType lastResetType() { return s_lastResetType; }

uint32_t random() {
  if (!s_rngReady) {
    // Fallback: cycle counter mixed through a xorshift (not for crypto).
    static uint32_t x = 0x9E3779B9;
    x ^= Clocks::cycles();
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
  }
  constexpr uint32_t DRDY = 1u << 0, CECS = 1u << 1, SECS = 1u << 2;
  for (int attempt = 0; attempt < 8; attempt++) {
    uint32_t sr = reg32<RNG::SR>();
    if (sr & SECS) {
      // Seed error: restart the generator (RM0468 §34.3.7)
      reg32<RNG::CR>() &= ~(1u << 2);
      reg32<RNG::CR>() |= 1u << 2;
      continue;
    }
    (void)CECS;
    if (waitFor(RNG::SR::k_address, DRDY, DRDY, 100000)) {
      return reg32<RNG::DR>();
    }
  }
  return Clocks::cycles();
}

void serialNumberCopy(char* buffer) {
  if (!UserlandMemory::isWritable(buffer, SerialNumber::k_serialNumberLength + 1)) {
    return;
  }
  SerialNumber::copy(buffer);
}

const char* fccId() { return Port::Board::Identity::FCCID; }

uint32_t pcbVersion() { return Port::Board::Identity::PCBVersion; }

/* Kernel half of Ion::compilationFlags() (userland shifts it left by 16):
 * bit 0 DEBUG, bit 1 ASSERTIONS, bit 2 IN_FACTORY, bit 3 EMBED_EXTRA_DATA. */
uint16_t kernelCompilationFlags() {
  return (DEBUG ? 1 : 0) | (ASSERTIONS ? 2 : 0) | (IN_FACTORY ? 4 : 0) |
         (EMBED_EXTRA_DATA ? 8 : 0);
}

/* CRC32 of the bootloader image in internal flash (shown in the settings'
 * "About" page). Computed once: ~0.5 MiB in software. */
uint32_t bootloaderCRC32() {
  static uint32_t s_crc = 0;
  static bool s_done = false;
  if (!s_done) {
    s_crc = Ion::crc32DoubleWord(
        reinterpret_cast<const uint32_t*>(Board::Config::BootloaderOrigin),
        Board::Config::BootloaderLength / sizeof(uint32_t));
    s_done = true;
  }
  return s_crc;
}

}  // namespace System
}  // namespace Device
}  // namespace Ion
