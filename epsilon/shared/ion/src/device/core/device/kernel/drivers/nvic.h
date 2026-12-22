#pragma once

/* NVIC and system-handler priorities (ARMv7-M B3.4, STM32H725: 4 priority
 * bits, i.e. 16 levels in the upper nibble).
 *
 * Kernel priority plan (lower value = more urgent):
 *   0x40 SysTick        time base, keyboard polling, LED blink: short
 *   0x80 SVCall         userland system calls (may draw on the display)
 *   0xC0 Deferred IRQ   stalling detection, spinner, preemption: may draw,
 *                       so it must not interrupt an SVC
 *   0xF0 PendSV         circuit-breaker context switch: only once nothing
 *                       else is active, so the main stack is empty */

#include <stdint.h>

#include "mmio.h"

namespace Ion {
namespace Device {
namespace NVIC {

constexpr uint8_t PrioritySysTick = 0x40;
constexpr uint8_t PrioritySVCall = 0x80;
constexpr uint8_t PriorityDeferred = 0xC0;
constexpr uint8_t PriorityPendSV = 0xF0;

/* Software-triggered "deferred work" interrupt. SWPMI1 (IRQ 115) is a
 * peripheral the calculator does not use, so its vector is free. */
constexpr int DeferredIRQn = 115;

constexpr uint32_t ISER = 0xE000E100, ICER = 0xE000E180, ISPR = 0xE000E200,
                   ICPR = 0xE000E280, IPR = 0xE000E400;
constexpr uint32_t SHPR2 = 0xE000ED1C, SHPR3 = 0xE000ED20;
constexpr uint32_t ICSR = 0xE000ED04;

inline void enable(int irq) { reg32(ISER + 4 * (irq >> 5)) = 1u << (irq & 31); }
inline void disable(int irq) { reg32(ICER + 4 * (irq >> 5)) = 1u << (irq & 31); }
inline void setPending(int irq) { reg32(ISPR + 4 * (irq >> 5)) = 1u << (irq & 31); }
inline void clearPending(int irq) { reg32(ICPR + 4 * (irq >> 5)) = 1u << (irq & 31); }
inline void setPriority(int irq, uint8_t p) {
  *reinterpret_cast<volatile uint8_t*>(IPR + irq) = p;
}

inline void setSystemPriorities() {
  // SHPR2[31:24] = SVCall, SHPR3[23:16] = PendSV, SHPR3[31:24] = SysTick
  reg32(SHPR2) = (reg32(SHPR2) & 0x00FFFFFF) | (uint32_t(PrioritySVCall) << 24);
  reg32(SHPR3) = (reg32(SHPR3) & 0x0000FFFF) | (uint32_t(PriorityPendSV) << 16) |
                 (uint32_t(PrioritySysTick) << 24);
}

inline void pendPendSV() { reg32(ICSR) = 1u << 28; }

/* Masks interrupts for the lifetime of the object (restores PRIMASK). */
class CriticalSection {
 public:
  CriticalSection() {
    asm volatile("mrs %0, primask\n cpsid i" : "=r"(m_primask)::"memory");
  }
  ~CriticalSection() { asm volatile("msr primask, %0" ::"r"(m_primask) : "memory"); }

 private:
  uint32_t m_primask;
};

}  // namespace NVIC
}  // namespace Device
}  // namespace Ion
