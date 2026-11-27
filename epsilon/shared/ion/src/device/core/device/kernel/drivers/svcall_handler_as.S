/* SVCall entry: userland -> kernel system calls.
 *
 * Userland stubs (shared/ion/src/device/userland/drivers/) are ordinary
 * AAPCS functions whose body is "svc #N" (see shared/drivers/svcall.h). On
 * SVC entry their arguments are in the stacked frame on the process stack:
 *
 *   PSP + 0x00  r0 r1 r2 r3 r12 lr pc xPSR        (basic frame, 32 B)
 *   PSP + 0x20  s0 ... s15 FPSCR (reserved)       (extended frame only)
 *
 * The kernel implementation of SVC N has the same C++ signature as its
 * userland stub, so we reload r0-r3 (and s0-s15 when the caller had an
 * active FP context), call it, and write its return registers (r0, r1, s0)
 * back into the frame. Exception return then restores them into the
 * userland's registers, where the stub picks them up (r0, r0:r1 or s0).
 * Struct returns use a pointer passed in r0 (SVC_RETURNING_STASH_ADDRESS_IN_R0)
 * and need nothing special here.
 *
 * TODO(port): pointers coming from the userland are not validated yet.
 * Check them against the userland's RAM/flash ranges before dereferencing
 * (upstream calls these the "...Secure" variants), or configure the MPU. */

#include "svcall_count.h"

  .syntax unified
  .thumb

  .section .text.svcall_handler_as, "ax", %progbits
  .align 2
  .global svcall_handler_as
  .type svcall_handler_as, %function
  .thumb_func
svcall_handler_as:
  /* SVCs are only legal from thread mode using the process stack:
   * EXC_RETURN bits [3:2] must both be set. */
  and r12, lr, #0xC
  cmp r12, #0xC
  bne svcall_bad_caller_as

  mrs r12, psp
  ldr r0, [r12, #24]          // stacked pc = address following "svc #N"
  ldrb r0, [r0, #-2]          // N = low byte of the 16-bit SVC encoding 0xDFNN
  cmp r0, #PORT_SVC_NUMBER_OF_CALLS
  bhs svcall_bad_number_as

  ldr r1, =g_currentSVC
  str r0, [r1]
  ldr r1, =k_svcallTable
  ldr r1, [r1, r0, lsl #2]

  push {r4, r5, r6, lr}       // 16 bytes: keeps MSP 8-byte aligned
  mov r4, r12                 // r4 = exception frame
  mov r5, r1                  // r5 = kernel function
  mov r6, lr                  // r6 = EXC_RETURN

  tst r6, #0x10               // EXC_RETURN[4] == 0: extended (FP) frame
  bne 1f
  add r0, r4, #32
  vldmia r0, {s0-s15}         // also triggers lazy FP state preservation
1:
  ldmia r4, {r0-r3}
  blx r5
  stmia r4, {r0, r1}
  tst r6, #0x10
  bne 2f
  vstr s0, [r4, #32]
2:
  pop {r4, r5, r6, pc}        // pc <- EXC_RETURN: back to the userland

svcall_bad_number_as:
  b svc_invalid_number        // r0 = N (C++, drivers/svcall_unimplemented.cpp)

svcall_bad_caller_as:
  mov r0, lr
  b svc_bad_caller            // r0 = EXC_RETURN

  .size svcall_handler_as, . - svcall_handler_as
  .ltorg
