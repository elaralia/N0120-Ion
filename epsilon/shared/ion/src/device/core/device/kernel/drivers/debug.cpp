#include "debug.h"

#include <assert.h>
#include <stdlib.h>

#include "../boot/isr.h"
#include "cortex.h"

namespace Ion {
namespace Device {
namespace Debug {

volatile FaultRecord g_lastFault;

void panic() {
  while (true) {
    if (Cortex::debuggerAttached()) {
      /* Look at g_lastFault (n0120-fault in GDB), or "bt".
       * Stepping past this BKPT loops back here. */
      Cortex::breakpoint();
    } else {
      // TODO(port): show a message on screen before resetting?
      Cortex::resetCore();
    }
  }
}

}  // namespace Debug
}  // namespace Device
}  // namespace Ion

using Ion::Device::Cortex::reg;
namespace Cortex = Ion::Device::Cortex;
namespace Debug = Ion::Device::Debug;

extern "C" {

/* Called from the naked fault entries with the stacked frame and EXC_RETURN. */
__attribute__((used, noreturn)) void kernel_fault(uint32_t* frame,
                                                  uint32_t excReturn,
                                                  uint32_t kind) {
  volatile Debug::FaultRecord& f = Debug::g_lastFault;
  f.kind = kind;
  f.excReturn = excReturn;
  f.stackPointer = reinterpret_cast<uint32_t>(frame);
  f.r0 = frame[0];
  f.r1 = frame[1];
  f.r2 = frame[2];
  f.r3 = frame[3];
  f.r12 = frame[4];
  f.lr = frame[5];
  f.pc = frame[6];
  f.xpsr = frame[7];
  f.cfsr = reg(Cortex::CFSR);
  f.hfsr = reg(Cortex::HFSR);
  f.mmfar = reg(Cortex::MMFAR);
  f.bfar = reg(Cortex::BFAR);
  uint32_t ipsr;
  asm volatile("mrs %0, ipsr" : "=r"(ipsr));
  f.ipsr = ipsr;
  Debug::panic();
}

/* r0 <- active stack pointer (bit 2 of EXC_RETURN), r1 <- EXC_RETURN. */
#define FAULT_ENTRY(name, kind)                       \
  __attribute__((naked)) void name(void) {    \
    asm volatile(                                     \
        "tst lr, #4\n"                                \
        "ite eq\n"                                    \
        "mrseq r0, msp\n"                             \
        "mrsne r0, psp\n"                             \
        "mov r1, lr\n"                                \
        "movs r2, #" #kind                            \
        "\n"                                          \
        "b kernel_fault\n");                          \
  }

FAULT_ENTRY(hard_fault_handler, 3)
FAULT_ENTRY(mem_manage_handler, 4)
FAULT_ENTRY(bus_fault_handler, 5)
FAULT_ENTRY(usage_fault_handler, 6)
FAULT_ENTRY(default_irq_handler, 255)
#define WEAK_FAULT_ENTRY(name, kind) __attribute__((weak)) FAULT_ENTRY(name, kind)
WEAK_FAULT_ENTRY(nmi_handler, 2)
WEAK_FAULT_ENTRY(debug_monitor_handler, 12)
/* pendsv_handler (circuit_breaker_as.S) and systick_handler (timing.cpp)
 * have real implementations. Do not add weak defaults for them here: a weak
 * LTO definition overridden by the assembly one crashes GCC 13's IPA ICF
 * pass ("during IPA pass: icf ... Segmentation fault"). */

void abort(void) {
  Debug::panic();
}

void __assert(const char* expression, const char* file, int line) {
  Debug::g_lastFault.kind = 0xA5;
  Debug::g_lastFault.assertExpression = expression;
  Debug::g_lastFault.assertFile = file;
  Debug::g_lastFault.assertLine = line;
  Debug::panic();
}

}  // extern "C"
