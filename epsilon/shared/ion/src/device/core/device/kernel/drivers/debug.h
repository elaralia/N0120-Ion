#pragma once

#include <stdint.h>

namespace Ion {
namespace Device {
namespace Debug {

/* Snapshot of the last fault, kept in kernel RAM so GDB can inspect it:
 *   (gdb) p/x 'Ion::Device::Debug::g_lastFault'
 * or with the helper from tools/n0120/gdb/n0120-kernel.gdb:
 *   (gdb) n0120-fault */
struct FaultRecord {
  uint32_t kind;  // 2 NMI, 3 HardFault, 4 MemManage, 5 BusFault, 6 UsageFault,
                 // 11 SVC misuse, 12 DebugMon, 14 PendSV, 15 SysTick,
                 // 0xA5 assertion, 0xFF unhandled IRQ
  uint32_t excReturn;
  uint32_t stackPointer;  // MSP or PSP at fault time (points to r0..xPSR)
  uint32_t r0, r1, r2, r3, r12, lr, pc, xpsr;
  uint32_t cfsr, hfsr, mmfar, bfar;
  uint32_t ipsr;
  // Last failed kernel assertion (kind 0xA5, only with ASSERTIONS=1)
  const char* assertExpression;
  const char* assertFile;
  int assertLine;
};

extern volatile FaultRecord g_lastFault;

/* Halt for the debugger if one is attached, otherwise reset. */
[[noreturn]] void panic();

}  // namespace Debug
}  // namespace Device
}  // namespace Ion
