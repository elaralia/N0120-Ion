#include "debug.h"

#include <assert.h>
#include <stdlib.h>

#include "../boot/isr.h"
#include "clocks.h"
#include "cortex.h"
#include "display.h"

namespace Ion {
namespace Device {
namespace Debug {

volatile FaultRecord g_lastFault;

static char* appendString(char* p, const char* end, const char* s) {
  while (*s && p < end - 1) {
    *p++ = *s++;
  }
  *p = 0;
  return p;
}

static char* appendHex(char* p, const char* end, uint32_t v) {
  char digits[11] = {'0', 'x'};
  for (int i = 0; i < 8; i++) {
    digits[2 + i] = "0123456789ABCDEF"[(v >> (28 - 4 * i)) & 0xF];
  }
  digits[10] = 0;
  return appendString(p, end, digits);
}

static char* appendDecimal(char* p, const char* end, uint32_t v) {
  char digits[11];
  int n = 0;
  do {
    digits[n++] = '0' + v % 10;
    v /= 10;
  } while (v && n < 10);
  while (n && p < end - 1) {
    *p++ = digits[--n];
  }
  *p = 0;
  return p;
}

static const char* kindName(uint32_t kind) {
  switch (kind) {
    case 2: return "NMI";
    case 3: return "HardFault";
    case 4: return "MemManage (MPU / bad access)";
    case 5: return "BusFault";
    case 6: return "UsageFault";
    case 11: return "SVC from the kernel";
    case 12: return "DebugMonitor";
    case 0xA5: return "Kernel assertion failed";
    case 0xFF: return "Unexpected interrupt";
    default: return "Panic";
  }
}

/* Without a debugger: report on screen, wait, reset (the bootloader then
 * starts again). The wait uses the cycle counter: SysTick may not run here
 * (we can be inside a fault handler). */
static void reportAndReset() {
  constexpr int k_lineLength = 46;
  static char lines[8][k_lineLength];
  const volatile FaultRecord& f = g_lastFault;
  int n = 0;
  auto line = [&]() { return lines[n]; };
  auto lineEnd = [&]() { return lines[n] + k_lineLength; };

  appendString(line(), lineEnd(), "N0120-Ion kernel panic");
  n++;
  appendString(line(), lineEnd(), kindName(f.kind));
  n++;
  if (f.kind == 0xA5) {
    appendString(line(), lineEnd(), f.assertExpression ? f.assertExpression : "?");
    n++;
    char* p = appendString(line(), lineEnd(), f.assertFile ? f.assertFile : "?");
    p = appendString(p, lineEnd(), ":");
    appendDecimal(p, lineEnd(), f.assertLine);
    n++;
  } else if (f.kind != 0) {
    char* p = appendString(line(), lineEnd(), "pc ");
    p = appendHex(p, lineEnd(), f.pc);
    p = appendString(p, lineEnd(), "  lr ");
    appendHex(p, lineEnd(), f.lr);
    n++;
    p = appendString(line(), lineEnd(), "CFSR ");
    p = appendHex(p, lineEnd(), f.cfsr);
    p = appendString(p, lineEnd(), "  HFSR ");
    appendHex(p, lineEnd(), f.hfsr);
    n++;
    p = appendString(line(), lineEnd(), "MMFAR ");
    p = appendHex(p, lineEnd(), f.mmfar);
    p = appendString(p, lineEnd(), " BFAR ");
    appendHex(p, lineEnd(), f.bfar);
    n++;
    appendString(line(), lineEnd(), (f.excReturn & 4) ? "in the userland" : "in the kernel");
    n++;
  }
  appendString(line(), lineEnd(), "Restarting in 10 seconds...");
  n++;
  const char* pointers[8];
  for (int i = 0; i < n; i++) {
    pointers[i] = lines[i];
  }
  Display::showPanicScreen(pointers, n);

  uint32_t perSecond = Clocks::coreFrequency();
  for (int s = 0; s < 10; s++) {
    uint32_t start = Clocks::cycles();
    while (Clocks::cycles() - start < perSecond) {
      if (Cortex::debuggerAttached()) {
        return;  // a debugger showed up: let panic() break instead
      }
    }
  }
  Cortex::resetCore();
}

void panic() {
  while (true) {
    if (Cortex::debuggerAttached()) {
      /* Look at g_lastFault (n0120-fault in GDB), or "bt".
       * Stepping past this BKPT loops back here. */
      Cortex::breakpoint();
    } else {
      reportAndReset();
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
