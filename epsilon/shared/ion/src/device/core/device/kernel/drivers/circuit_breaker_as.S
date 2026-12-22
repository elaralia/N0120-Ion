/* PendSV: circuit-breaker context switch (see circuit_breaker.h).
 *
 * Runs at the lowest priority, so it is only entered once every other
 * handler has finished: the main stack is empty and the interrupted code is
 * the userland (thread mode, PSP).
 *
 *  1. Save the userland r4-r11 (and s16-s31 if it had an FP context; that
 *     VSTM also forces the lazy FP state of s0-s15 into its exception frame)
 *     plus PSP and EXC_RETURN into g_circuitBreakerCurrent.
 *  2. circuit_breaker_pendsv() picks the context to resume (the same one, or
 *     a saved checkpoint whose stack it has copied back).
 *  3. Restore r4-r11 / s16-s31 and PSP from it and exception-return. */

  .syntax unified
  .thumb

  .section .text.pendsv_handler, "ax", %progbits
  .align 2
  .global pendsv_handler
  .type pendsv_handler, %function
  .thumb_func
pendsv_handler:
  ldr r0, =g_circuitBreakerCurrent
  mrs r1, psp
  str r1, [r0, #0]
  str lr, [r0, #4]
  add r2, r0, #8
  stmia r2, {r4-r11}
  tst lr, #0x10
  bne 1f
  add r2, r0, #40
  vstmia r2, {s16-s31}
1:
  bl circuit_breaker_pendsv   // r0 <- CircuitBreakerContext* to resume
  ldr r1, [r0, #0]            // psp
  ldr lr, [r0, #4]            // EXC_RETURN
  add r2, r0, #8
  ldmia r2, {r4-r11}
  tst lr, #0x10
  bne 2f
  add r2, r0, #40
  vldmia r2, {s16-s31}
2:
  msr psp, r1
  isb
  bx lr

  .size pendsv_handler, . - pendsv_handler
  .ltorg
