#pragma once

/* Memory placement for kernel objects (see flash/kernel_shared.ld).
 *
 * The kernel's own AXI SRAM slice is only ~2.4 KiB (board.h), and it holds
 * the vector table and the hot state. Anything bigger or rarely used goes in
 * DTCM. DTCM objects are zero-initialised by start(); they cannot have
 * initial values (put those in .data, or set them in an init function).
 *
 * KERNEL_RAMFUNC code is copied to ITCM at boot. Use it only for code that
 * runs while the external flash is not readable (erase / program); such code
 * must not call any function outside ITCM, which also rules out compiler
 * generated memcpy/memset and jump tables in .rodata. */

#define KERNEL_DTCM __attribute__((section(".dtcm_bss")))
#define KERNEL_RAMFUNC                                                    \
  __attribute__((section(".itcm_text"), noinline, long_call,              \
                 optimize("no-tree-loop-distribute-patterns", "no-jump-tables")))
#define KERNEL_RAMFUNC_INLINE __attribute__((always_inline)) inline
