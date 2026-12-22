/* QEMU harness, userland side (unprivileged thread mode on PSP).
 *
 * The SVC stubs below are written exactly like Epsilon's userland drivers
 * (shared/ion/src/device/userland/drivers/*.cpp), with the same macros from
 * shared/drivers/svcall.h, and the circuit-breaker API is upstream's real
 * userland/drivers/circuit_breaker.cpp. */

#include <config/board.h>
#include <ion/circuit_breaker.h>
#include <kandinsky/rect.h>
#include <stdint.h>

#include "semihosting.h"
#include "test_shared.h"

using Ion::CircuitBreaker::CheckpointType;
using Ion::CircuitBreaker::Status;

extern "C" USERLAND_DATA volatile int g_testFailures;
USERLAND_DATA volatile int g_testFailures;

static void check(bool ok, const char* what) {
  Semihosting::write(ok ? "PASS  " : "FAIL  ");
  Semihosting::write(what);
  Semihosting::write("\n");
  if (!ok) {
    g_testFailures = g_testFailures + 1;
  }
}

// Stubs (test_userland_stubs.cpp) -------------------------------------------------
/* Like upstream (epsilon.device.userland.mak compiles the userland SVC stub
 * files with -fno-lto), the stubs live in their own translation unit: if
 * the compiler could see their bodies (an asm that names no inputs), it
 * would clone them for constant arguments or drop stores to buffers they
 * pass, and the SVC would read garbage. */
namespace U {
int add4(int a, int b, int c, int d);
uint64_t big();
float mulf(float a, float b);
uint32_t rectArea(KDRect r, const uint16_t* p);
uint64_t scanLike();
void clobber();
uint32_t unimplementedHits(int n);
uint32_t invalidNumber();
float mixed(uint16_t a, float b, int c, float d);
bool keyBit(TestState s, bool flag);
uint64_t unimplemented25();
void outOfRange();
void armAsyncLoad(int ticks);
}  // namespace U

// Tests --------------------------------------------------------------------------

static void testPrivilege() {
  uint32_t control;
  asm volatile("mrs %0, control" : "=r"(control));
  check((control & 3) == 3, "userland runs unprivileged on the process stack");
}

static void testArguments() {
  check(U::add4(1, 2, 3, 4) == 1 + 4 + 9 + 16, "4 integer arguments, int return (r0)");
  check(U::big() == 0x123456789ABCDEF0ull, "64-bit return (r0:r1)");
  check(U::mulf(1.5f, -2.25f) == -3.375f, "float arguments and float return (s0)");
  uint16_t pixel[1] = {7};
  check(U::rectArea(KDRect(1, 2, 30, 40), pixel) == 30 * 40 + 7,
        "KDRect by value + pointer");
  check(U::scanLike() == 0x0000210000400001ull,
        "64-bit return into a class type (keyboard scan pattern)");
  check(U::mixed(3, 0.5f, 4, 0.25f) == 5.25f, "mixed integer/float arguments");
  check(U::keyBit(TestState(uint64_t(1) << 40), true) &&
            !U::keyBit(TestState(uint64_t(1) << 40), false),
        "8-byte class by value (Keyboard::State) + bool");
}

static void testRegisterPreservation() {
  /* Load patterns into callee-saved core and FP registers, call an SVC whose
   * kernel side trashes everything it may, and compare. */
  uint32_t core[8];
  uint32_t fp[16];
  /* Pointers pinned to r2/r3: not among the registers under test, and an
   * SVC returns them unchanged (the frame restores r0-r3; the kernel only
   * writes back r0/r1). */
  register uint32_t* corePtr asm("r2") = core;
  register uint32_t* fpPtr asm("r3") = fp;
  asm volatile(
      "push {r4-r11}\n"
      "ldr r4, =0x40404040\n ldr r5, =0x50505050\n ldr r6, =0x60606060\n"
      "ldr r7, =0x70707070\n ldr r8, =0x80808080\n ldr r9, =0x90909090\n"
      "ldr r10, =0xA0A0A0A0\n ldr r11, =0xB0B0B0B0\n"
      "vpush {s16-s31}\n"
      "vmov.f32 s16, #16.0\n vmov.f32 s17, #17.0\n vmov.f32 s18, #18.0\n"
      "vmov.f32 s19, #19.0\n vmov.f32 s20, #20.0\n vmov.f32 s21, #21.0\n"
      "vmov.f32 s22, #22.0\n vmov.f32 s23, #23.0\n vmov.f32 s24, #24.0\n"
      "vmov.f32 s25, #25.0\n vmov.f32 s26, #26.0\n vmov.f32 s27, #27.0\n"
      "vmov.f32 s28, #28.0\n vmov.f32 s29, #29.0\n vmov.f32 s30, #30.0\n"
      "vmov.f32 s31, #31.0\n"
      "svc #5\n"
      "stmia %[core], {r4-r11}\n"
      "vstmia %[fp], {s16-s31}\n"
      "vpop {s16-s31}\n"
      "pop {r4-r11}\n"
      "b 2f\n"
      ".ltorg\n"
      "2:\n"
      :
      : [core] "r"(corePtr), [fp] "r"(fpPtr)
      : "r0", "r1", "r12", "lr", "memory", "s0", "s1", "s2", "s3", "s4",
        "s5", "s6", "s7", "s8", "s9", "s10", "s11", "s12", "s13", "s14", "s15");
  bool coreOK = core[0] == 0x40404040 && core[1] == 0x50505050 && core[2] == 0x60606060 &&
                core[3] == 0x70707070 && core[4] == 0x80808080 && core[5] == 0x90909090 &&
                core[6] == 0xA0A0A0A0 && core[7] == 0xB0B0B0B0;
  check(coreOK, "r4-r11 preserved across an SVC");
  bool fpOK = true;
  for (int i = 0; i < 16; i++) {
    float f;
    __builtin_memcpy(&f, &fp[i], 4);
    fpOK = fpOK && f == float(16 + i);
  }
  check(fpOK, "s16-s31 preserved across an SVC (with FP use in the handler)");
}

static void testUnimplemented() {
  uint32_t before = U::unimplementedHits(25);
  uint64_t r = U::unimplemented25();
  check(r == 0 && U::unimplementedHits(25) == before + 1,
        "unimplemented SVC returns 0 and is counted");
  U::outOfRange();
  check(U::invalidNumber() == 61, "out-of-range SVC number is recorded and returns");
}

/* Circuit breaker --------------------------------------------------------------
 * Upstream usage pattern (escher/apps): set a checkpoint, start a long
 * computation; Home/Back/any key makes the kernel load the checkpoint, so
 * setCheckpoint "returns again" with Status::Interrupted. Here the
 * computation loads the checkpoint itself, through the SVC. */

static volatile int s_phase USERLAND_DATA;

/* The kernel treats a checkpoint as valid only while the userland runs
 * deeper than the setCheckpoint call chain (upstream's rule): that is when
 * Home/Back interrupt a computation. So queries and loads come from deeper
 * calls here. */
__attribute__((noinline)) static bool deepHas(int depth, CheckpointType type) {
  volatile char pad[32];
  pad[0] = char(depth);
  return depth > 0 ? deepHas(depth - 1, type) && pad[0] == char(depth)
                   : Ion::CircuitBreaker::hasCheckpoint(type);
}

/* Work after the recursive call keeps -Os from turning these into loops
 * (which would not go any deeper). */
__attribute__((noinline)) static void deepLoad(int depth, CheckpointType type) {
  volatile char pad[32];
  pad[0] = char(depth);
  if (depth > 0) {
    deepLoad(depth - 1, type);
  } else {
    Ion::CircuitBreaker::loadCheckpoint(type);
  }
  pad[1] = pad[0];
}

__attribute__((noinline)) static void deepUnlock(int depth) {
  volatile char pad[32];
  pad[0] = char(depth);
  if (depth > 0) {
    deepUnlock(depth - 1);
  } else {
    Ion::CircuitBreaker::unlock();
  }
  pad[1] = pad[0];
}

__attribute__((noinline)) static int deepWork(int depth, CheckpointType type) {
  volatile char scratch[96];  // overwrite the stack area of setCheckpoint
  for (int i = 0; i < 96; i++) {
    scratch[i] = char(0xEE ^ i ^ depth);
  }
  if (depth > 0) {
    return deepWork(depth - 1, type) + scratch[depth];
  }
  s_phase = 2;
  Ion::CircuitBreaker::loadCheckpoint(type);  // does not return
  s_phase = 99;
  return 0;
}

__attribute__((noinline)) static void testCheckpoint() {
  volatile float keepInRegister = 2.5f;  // must survive the jump back
  float sum = 1.0f;
  s_phase = 0;
  Status s = Ion::CircuitBreaker::setCheckpoint(CheckpointType::Home);
  sum += keepInRegister;
  if (s == Status::Set) {
    check(s_phase == 0, "setCheckpoint returns Set first");
    check(deepHas(4, CheckpointType::Home), "hasCheckpoint from deeper code");
    s_phase = 1;
    deepWork(8, CheckpointType::Home);
    check(false, "loadCheckpoint returned instead of jumping");
    return;
  }
  check(s == Status::Interrupted && s_phase == 2,
        "loadCheckpoint resumes at setCheckpoint with Interrupted");
  check(sum == 3.5f, "FP state and locals valid after the jump");
  Ion::CircuitBreaker::unsetCheckpoint(CheckpointType::Home);
  check(!Ion::CircuitBreaker::hasCheckpoint(CheckpointType::Home), "unsetCheckpoint");
}

__attribute__((noinline)) static void testLockDefersLoad() {
  s_phase = 0;
  Status s = Ion::CircuitBreaker::setCheckpoint(CheckpointType::Back);
  if (s == Status::Set) {
    Ion::CircuitBreaker::lock();
    s_phase = 1;
    deepLoad(4, CheckpointType::Back);  // deferred: we are locked
    check(s_phase == 1, "loadCheckpoint is deferred while locked");
    s_phase = 2;
    deepUnlock(4);  // jumps now
    check(false, "unlock did not perform the deferred load");
    return;
  }
  check(s == Status::Interrupted && s_phase == 2, "deferred load happens at unlock");
  Ion::CircuitBreaker::unsetCheckpoint(CheckpointType::Back);
}

__attribute__((noinline)) static void outOfScope() {
  Ion::CircuitBreaker::setCheckpoint(CheckpointType::AnyKey);
}

static void testStaleCheckpoint() {
  outOfScope();  // its frame is gone once it returns
  check(!Ion::CircuitBreaker::hasCheckpoint(CheckpointType::AnyKey),
        "checkpoint whose frame has returned is no longer valid");
  /* The stack-depth rule cannot tell a stale checkpoint from a live one if
   * a later call chain goes deeper, so (like upstream) real users always
   * unset: Poincare::CircuitBreakerCheckpoint does it in its destructor. */
  Ion::CircuitBreaker::unsetCheckpoint(CheckpointType::AnyKey);
}

/* Endless FP computation, several calls deep: only an interrupt-driven
 * checkpoint load gets us out. */
__attribute__((noinline)) static float computeForever(int depth, float x) {
  volatile float acc = x;
  if (depth > 0) {
    return computeForever(depth - 1, x * 1.0001f) + acc;
  }
  while (true) {
    acc = acc * 0.999f + 1.0f;  // keeps the FPU (and lazy stacking) busy
  }
}

__attribute__((noinline)) static void testAsynchronousLoad() {
  volatile float before = 0.75f;
  Status s = Ion::CircuitBreaker::setCheckpoint(CheckpointType::AnyKey);
  if (s == Status::Set) {
    U::armAsyncLoad(3);
    computeForever(6, 1.0f);
    check(false, "computation was not interrupted");
    return;
  }
  bool ok = s == Status::Interrupted && before == 0.75f;
  check(ok, "checkpoint loaded from an interrupt in the middle of FP work");
  if (!ok) {
    float b = before;
    uint32_t bits;
    __builtin_memcpy(&bits, &b, 4);
    Semihosting::write("      status ");
    Semihosting::writeHex(uint32_t(s));
    Semihosting::write(" before ");
    Semihosting::writeHex(bits);
    Semihosting::write("\n");
  }
  Ion::CircuitBreaker::unsetCheckpoint(CheckpointType::AnyKey);
}

static void testFault() {
  // Last test: kernel RAM must be off limits. Ends in the kernel's panic
  // path (debug.cpp), which reports and exits from Cortex::resetCore().
  volatile uint32_t* kernelRAM =
      reinterpret_cast<volatile uint32_t*>(Ion::Device::Board::Config::KernelSRAMOrigin + 0x100);
  (void)*kernelRAM;
  check(false, "read of kernel RAM did not fault");
}

extern "C" void userland_main() {
  testPrivilege();
  testArguments();
  testRegisterPreservation();
  testUnimplemented();
  testCheckpoint();
  testLockDefersLoad();
  testStaleCheckpoint();
  testAsynchronousLoad();
  testFault();
}
