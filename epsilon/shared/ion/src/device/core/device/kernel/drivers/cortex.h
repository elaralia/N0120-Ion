#pragma once

/* Minimal Cortex-M7 system control helpers (no CMSIS dependency).
 * Addresses come from the ARMv7-M Architecture Reference Manual (B3.2). The
 * STM32H725 peripheral registers are in
 * shared-core/regs/stm32h725/ (generated from the SVD). */

#include <stdint.h>

namespace Ion {
namespace Device {
namespace Cortex {

template <typename T = uint32_t>
inline volatile T& reg(uint32_t address) {
  return *reinterpret_cast<volatile T*>(address);
}

// System Control Block
constexpr uint32_t ICSR = 0xE000ED04;
constexpr uint32_t VTOR = 0xE000ED08;
constexpr uint32_t AIRCR = 0xE000ED0C;
constexpr uint32_t CCR = 0xE000ED14;
constexpr uint32_t SHCSR = 0xE000ED24;
constexpr uint32_t CFSR = 0xE000ED28;
constexpr uint32_t HFSR = 0xE000ED2C;
constexpr uint32_t DFSR = 0xE000ED30;
constexpr uint32_t MMFAR = 0xE000ED34;
constexpr uint32_t BFAR = 0xE000ED38;
constexpr uint32_t CPACR = 0xE000ED88;
// Debug
constexpr uint32_t DHCSR = 0xE000EDF0;
constexpr uint32_t DEMCR = 0xE000EDFC;
// SysTick
constexpr uint32_t SYST_CSR = 0xE000E010;
constexpr uint32_t SYST_RVR = 0xE000E014;
constexpr uint32_t SYST_CVR = 0xE000E018;
// FPU
constexpr uint32_t FPCCR = 0xE000EF34;
// MPU
constexpr uint32_t MPU_TYPE = 0xE000ED90;
constexpr uint32_t MPU_CTRL = 0xE000ED94;
constexpr uint32_t MPU_RNR = 0xE000ED98;
constexpr uint32_t MPU_RBAR = 0xE000ED9C;
constexpr uint32_t MPU_RASR = 0xE000EDA0;

inline void dsb() { asm volatile("dsb 0xF" ::: "memory"); }
inline void isb() { asm volatile("isb 0xF" ::: "memory"); }

/* True when a debugger (e.g. OpenOCD through the Raspberry Pi probe) has
 * enabled halting debug. Used to turn faults and unimplemented SVCs into
 * breakpoints only when someone is there to catch them; a BKPT without a
 * debugger escalates to HardFault. */
inline bool debuggerAttached() { return reg(DHCSR) & 1; }

inline void breakpoint() { asm volatile("bkpt #0"); }

void setVectorTable(const void* table);
void enableFPU();
void enableFaultHandlers();
void resetCore() __attribute__((noreturn));

}  // namespace Cortex
}  // namespace Device
}  // namespace Ion
