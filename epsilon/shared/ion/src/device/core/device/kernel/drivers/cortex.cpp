#include "cortex.h"

namespace Ion {
namespace Device {
namespace Cortex {

void setVectorTable(const void* table) {
  dsb();
  reg(VTOR) = reinterpret_cast<uint32_t>(table);
  dsb();
  isb();
}

void enableFPU() {
  // Full access to CP10 and CP11 for privileged and unprivileged code.
  reg(CPACR) |= (0xF << 20);
  /* Keep automatic + lazy FP state preservation (reset value): the SVC entry
   * relies on the extended frame to pass float arguments and return values. */
  reg(FPCCR) |= (1u << 31) | (1u << 30);  // ASPEN | LSPEN
  dsb();
  isb();
}

void enableFaultHandlers() {
  // Route MemManage, BusFault and UsageFault to their own handlers.
  reg(SHCSR) |= (1 << 16) | (1 << 17) | (1 << 18);
  // Trap divisions by zero (unaligned accesses stay allowed).
  reg(CCR) |= (1 << 4);
  dsb();
  isb();
}

void resetCore() {
  dsb();
  constexpr uint32_t VectKey = 0x05FA << 16;
  constexpr uint32_t SysResetReq = 1 << 2;
  reg(AIRCR) = VectKey | (reg(AIRCR) & (0x7 << 8)) | SysResetReq;
  dsb();
  while (true) {
  }
}

}  // namespace Cortex
}  // namespace Device
}  // namespace Ion
