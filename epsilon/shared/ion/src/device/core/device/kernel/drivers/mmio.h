#pragma once

/* Register access for the kernel.
 *
 * Addresses and field layouts come from the classes generated from ST's
 * STM32H725 SVD (shared-core/regs/stm32h725/), e.g.
 *   auto cr = STM32H725::RCC::CR::Read(); cr.setRC48ON(1); cr.write();
 * reg32() is for the few places where a raw read-modify-write is clearer. */

#include <stdint.h>

namespace Ion {
namespace Device {

inline volatile uint32_t& reg32(uint32_t address) {
  return *reinterpret_cast<volatile uint32_t*>(address);
}

template <typename R>
inline volatile uint32_t& reg32() {
  return reg32(R::k_address);
}

/* Read a register for its side effect (e.g. making sure a clock enable has
 * reached the peripheral before using it). A plain (void) cast of a volatile
 * reference does not read in C++. */
inline void readBack(uint32_t address) {
  uint32_t value = reg32(address);
  (void)value;
}

inline void setBits(uint32_t address, uint32_t mask) { reg32(address) |= mask; }
inline void clearBits(uint32_t address, uint32_t mask) {
  reg32(address) &= ~mask;
}

/* Busy-wait until (reg & mask) == value or `spins` iterations elapse.
 * Returns false on timeout. Used before the timer is running. */
inline bool waitFor(uint32_t address, uint32_t mask, uint32_t value,
                    uint32_t spins = 1000000) {
  while ((reg32(address) & mask) != value) {
    if (spins-- == 0) {
      return false;
    }
  }
  return true;
}

}  // namespace Device
}  // namespace Ion
