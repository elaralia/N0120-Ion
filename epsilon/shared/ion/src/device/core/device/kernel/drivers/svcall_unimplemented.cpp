#include <shared/drivers/svcall.h>
#include <stdint.h>

#include "cortex.h"
#include "debug.h"
#include "svcall_count.h"

/* Placeholder for every SVC the port does not implement yet.
 *
 * It returns 0 in r0/r1/s0, which most of the userland copes with (no key
 * pressed, display calls ignored, battery 0 V...). Keep an eye on the hit
 * counters to see which SVC the userland needs next:
 *
 *   (gdb) n0120-svc-report        # from tools/n0120/gdb/n0120-kernel.gdb
 *
 * The first hit of each SVC halts in the debugger when one is attached.
 * Disable that with:
 *   (gdb) set var g_breakOnUnimplementedSVC = 0 */

extern "C" {

volatile uint32_t g_currentSVC;
volatile uint8_t g_unimplementedSVCHits[PORT_SVC_NUMBER_OF_CALLS];
volatile bool g_breakOnUnimplementedSVC = true;
volatile uint32_t g_invalidSVCNumber = 0xFFFFFFFF;

__attribute__((used)) uint64_t svc_unimplemented() {
  uint32_t n = g_currentSVC;
  if (n < PORT_SVC_NUMBER_OF_CALLS) {
    uint8_t hits = g_unimplementedSVCHits[n];
    if (hits < 0xFF) {
      g_unimplementedSVCHits[n] = hits + 1;
    }
    if (hits == 0 && g_breakOnUnimplementedSVC &&
        Ion::Device::Cortex::debuggerAttached()) {
      /* "p g_currentSVC" and look it up in shared/drivers/svcall.h. */
      Ion::Device::Cortex::breakpoint();
    }
  }
  asm volatile("vmov s0, %0" : : "r"(0) : "s0");
  return 0;
}

/* Tail-called from svcall_handler_as, returns straight to the userland. */
__attribute__((used)) void svc_invalid_number(uint32_t number) {
  g_invalidSVCNumber = number;
  if (Ion::Device::Cortex::debuggerAttached()) {
    Ion::Device::Cortex::breakpoint();
  }
}

/* The kernel itself executed an SVC: that is a kernel bug. */
__attribute__((used, noreturn)) void svc_bad_caller(uint32_t excReturn) {
  Ion::Device::Debug::g_lastFault.kind = 11;  // SVCall exception number
  Ion::Device::Debug::g_lastFault.excReturn = excReturn;
  Ion::Device::Debug::panic();
}

}  // extern "C"
