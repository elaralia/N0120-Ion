/* QEMU harness, kernel side (privileged).
 *
 * Exercises the real kernel code that does not depend on STM32 peripherals:
 *   drivers/svcall_handler_as.S   SVC entry, argument/return marshalling
 *   drivers/circuit_breaker*.{cpp,S}  PendSV checkpoint context switch
 *   drivers/mpu.cpp               privilege separation
 *   drivers/debug.cpp             fault capture and panic path
 *   drivers/svcall_unimplemented.cpp
 * against a test SVC table whose functions have the same kinds of
 * signatures the Epsilon userland uses. test_userland.cpp is the
 * unprivileged side. */

#include <config/board.h>
#include <kandinsky/rect.h>
#include <stdint.h>
#include <string.h>

#include "../../../epsilon/shared/ion/src/device/core/device/kernel/drivers/circuit_breaker.h"
#include "../../../epsilon/shared/ion/src/device/core/device/kernel/drivers/cortex.h"
#include "../../../epsilon/shared/ion/src/device/core/device/kernel/drivers/debug.h"
#include "../../../epsilon/shared/ion/src/device/core/device/kernel/drivers/mpu.h"
#include "../../../epsilon/shared/ion/src/device/core/device/kernel/drivers/nvic.h"
#include "../../../epsilon/shared/ion/src/device/core/device/kernel/drivers/svcall_count.h"
#include "semihosting.h"
#include "test_shared.h"

using namespace Ion::Device;

// Linker symbols (qemu.ld)
extern "C" {
extern char _kernel_data_flash, _kernel_data_start, _kernel_data_end;
extern char _kernel_bss_start, _kernel_bss_end;
extern char _userland_data_flash, _userland_data_start, _userland_data_end;
extern char _userland_bss_start, _userland_bss_end;
extern char _main_stack_start, _process_stack_start;
extern uintptr_t __stack_chk_guard;
extern volatile uint8_t g_unimplementedSVCHits[];
extern volatile uint32_t g_invalidSVCNumber;
extern volatile bool g_breakOnUnimplementedSVC;
void svcall_handler_as();
void pendsv_handler();
void hard_fault_handler();
void mem_manage_handler();
void bus_fault_handler();
void usage_fault_handler();
void default_irq_handler();
uint64_t svc_unimplemented();
void userland_main();
}

// Stubs for what debug.cpp's panic path reaches on real hardware -------------

namespace Ion {
namespace Device {
namespace Clocks {
uint32_t coreFrequency() { return 1000; }  // panic waits "10 s" = 10000 cycles
uint32_t cycles() {
  static uint32_t fake = 0;
  return fake += 7;
}
}  // namespace Clocks
namespace Display {
void showPanicScreen(const char* const*, int) {}
}  // namespace Display

/* The panic path ends here after drawing the crash screen. The fault test
 * (last userland test) expects a MemManage on the kernel RAM. */
namespace Cortex {
void resetCore() {
  const volatile Debug::FaultRecord& f = Debug::g_lastFault;
  bool ok = f.kind == 4 && (f.cfsr & 0x82) == 0x82 &&  // DACCVIOL + MMARVALID
            f.mmfar == Board::Config::KernelSRAMOrigin + 0x100 && (f.excReturn & 4);
  Semihosting::write(ok ? "PASS  MPU blocks userland access to kernel RAM (MemManage captured)\n"
                        : "FAIL  expected MemManage on kernel RAM, got kind ");
  if (!ok) {
    Semihosting::writeHex(f.kind);
    Semihosting::write(" mmfar ");
    Semihosting::writeHex(f.mmfar);
    Semihosting::write("\n");
  }
  bool all = ok && g_testFailures == 0;
  Semihosting::write(all ? "ALL TESTS PASSED\n" : "SOME TESTS FAILED\n");
  Semihosting::exit(all);
}
void setVectorTable(const void*) {}
void enableFPU() {}
void enableFaultHandlers() {}
}  // namespace Cortex
}  // namespace Device
}  // namespace Ion

// Test SVC implementations (same signatures as the stubs in test_userland) ---

namespace K {

int add4(int a, int b, int c, int d) { return a + 2 * b + 3 * c + 4 * d; }
uint64_t big() { return 0x123456789ABCDEF0ull; }
float mulf(float a, float b) { return a * b; }
uint32_t rectArea(KDRect r, const uint16_t* p) {
  return uint32_t(r.width()) * uint32_t(r.height()) + p[0];
}
uint64_t scanLike() { return 0x0000210000400001ull; }

/* Deliberately trashes every caller-saved core and FP register, and uses
 * callee-saved ones (the compiler saves those): the userland checks that
 * its r4-r11 / s16-s31 survive. */
void clobber() {
  asm volatile(
      "mov r0, #0xA0\n mov r1, #0xA1\n mov r2, #0xA2\n mov r3, #0xA3\n mov r12, #0xAC\n"
      "vmov s0, r0\n vmov s1, r0\n vmov s2, r0\n vmov s3, r0\n vmov s4, r0\n"
      "vmov s5, r0\n vmov s6, r0\n vmov s7, r0\n vmov s8, r0\n vmov s9, r0\n"
      "vmov s10, r0\n vmov s11, r0\n vmov s12, r0\n vmov s13, r0\n vmov s14, r0\n"
      "vmov s15, r0\n" ::: "r0", "r1", "r2", "r3", "r12", "s0", "s1", "s2", "s3", "s4",
      "s5", "s6", "s7", "s8", "s9", "s10", "s11", "s12", "s13", "s14", "s15");
  volatile float x = 2.0f;
  x = x * 3.0f;  // FP use in the handler (lazy stacking path)
}

uint32_t unimplementedHits(int n) { return g_unimplementedSVCHits[n]; }
uint32_t invalidNumber() { return g_invalidSVCNumber; }
float mixed(uint16_t a, float b, int c, float d) { return float(a) + b * float(c) + d; }
bool keyBit(TestState s, bool flag) { return ((uint64_t(s) >> 40) & 1) && flag; }

/* Asynchronous load: like a Home key press seen by the keyboard interrupt
 * while the userland computes. SysTick stands in for that interrupt. */
static volatile int s_ticksBeforeLoad = -1;
void armAsyncLoad(int ticks) {
  s_ticksBeforeLoad = ticks;
  Cortex::reg(Cortex::SYST_RVR) = 20000 - 1;
  Cortex::reg(Cortex::SYST_CVR) = 0;
  Cortex::reg(Cortex::SYST_CSR) = 0b111;
}

}  // namespace K

extern "C" void test_systick_handler() {
  if (K::s_ticksBeforeLoad > 0) {
    K::s_ticksBeforeLoad = K::s_ticksBeforeLoad - 1;
  }
  if (K::s_ticksBeforeLoad == 0) {
    K::s_ticksBeforeLoad = -1;
    Cortex::reg(Cortex::SYST_CSR) = 0;
    CircuitBreaker::loadCheckpoint(Ion::CircuitBreaker::CheckpointType::AnyKey);
  }
}

namespace K {

}  // namespace K

#define ENTRY(f) reinterpret_cast<void*>(&f)

extern "C" void* const k_svcallTable[PORT_SVC_NUMBER_OF_CALLS] = {
    ENTRY(K::add4),            // 0
    ENTRY(K::big),             // 1
    ENTRY(K::mulf),            // 2
    ENTRY(K::rectArea),        // 3
    ENTRY(K::scanLike),        // 4
    ENTRY(K::clobber),         // 5
    ENTRY(K::unimplementedHits),  // 6
    ENTRY(K::invalidNumber),   // 7
    ENTRY(CircuitBreaker::hasCheckpoint),    // 8  SVC_CIRCUIT_BREAKER_HAS_CHECKPOINT
    ENTRY(CircuitBreaker::loadCheckpoint),   // 9
    ENTRY(CircuitBreaker::lock),             // 10
    ENTRY(CircuitBreaker::setCheckpoint),    // 11
    ENTRY(CircuitBreaker::status),           // 12
    ENTRY(CircuitBreaker::unlock),           // 13
    ENTRY(CircuitBreaker::unsetCheckpoint),  // 14
    ENTRY(K::mixed),           // 15
    ENTRY(K::keyBit),          // 16
    ENTRY(K::armAsyncLoad),    // 17
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),                             // 18-19
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 20-22
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 23-25
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 26-28
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 29-31
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 32-34
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 35-37
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 38-40
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 41-43
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 44-46
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 47-49
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 50-52
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 53-55
    ENTRY(svc_unimplemented), ENTRY(svc_unimplemented), ENTRY(svc_unimplemented),  // 56-58
    ENTRY(svc_unimplemented),                                                       // 59
};

// Boot -------------------------------------------------------------------------

extern "C" [[noreturn]] void test_reset();
extern "C" void test_systick_handler();

typedef void (*ISR)();
extern "C" __attribute__((section(".vectors"), used)) const ISR k_vectors[16 + 32] = {
    reinterpret_cast<ISR>(&_main_stack_start),
    test_reset,
    default_irq_handler,  // NMI
    hard_fault_handler,
    mem_manage_handler,
    bus_fault_handler,
    usage_fault_handler,
    nullptr, nullptr, nullptr, nullptr,
    svcall_handler_as,
    default_irq_handler,  // DebugMon
    nullptr,
    pendsv_handler,
    test_systick_handler,  // SysTick: asynchronous checkpoint load test
    // IRQs: none used
};

extern "C" [[noreturn]] void test_reset() {
  memcpy(&_kernel_data_start, &_kernel_data_flash, &_kernel_data_end - &_kernel_data_start);
  memset(&_kernel_bss_start, 0, &_kernel_bss_end - &_kernel_bss_start);
  memcpy(&_userland_data_start, &_userland_data_flash,
         &_userland_data_end - &_userland_data_start);
  memset(&_userland_bss_start, 0, &_userland_bss_end - &_userland_bss_start);
  __stack_chk_guard = 0x5EED5EED;

  // FPU on (CP10/CP11), lazy stacking (reset default on M7)
  Cortex::reg(Cortex::CPACR) |= 0xF << 20;
  Cortex::dsb();
  Cortex::isb();
  // Separate MemManage / BusFault / UsageFault handlers
  Cortex::reg(Cortex::SHCSR) |= (1 << 16) | (1 << 17) | (1 << 18);
  NVIC::setSystemPriorities();

  g_breakOnUnimplementedSVC = false;  // QEMU has no debugger to break into
  CircuitBreaker::init();
  Semihosting::write("N0120-Ion QEMU kernel harness (mps2-an500, Cortex-M7)\n");

  MPU::configureForUserland();
  uint32_t psp = reinterpret_cast<uint32_t>(&_process_stack_start);
  asm volatile(
      "msr psp, %[psp]\n"
      "movs r0, #3\n"  // unprivileged, PSP
      "msr control, r0\n"
      "isb\n"
      "bl userland_main\n"
      :
      : [psp] "r"(psp)
      : "r0", "lr", "memory");
  Semihosting::write("FAIL  userland_main returned\n");
  Semihosting::exit(false);
}
