#include <shared/boot/rt0.h>
#include <stdint.h>
#include <string.h>

#include "../drivers/cortex.h"
#include "../main.h"
#include "isr.h"

extern "C" {
extern char _isr_vector_table_start_flash;
extern char _isr_vector_table_start_ram;
extern char _isr_vector_table_end_ram;
extern char _main_stack_start;
extern char _itcm_text_start_flash;
extern char _itcm_text_start_ram;
extern char _itcm_text_end_ram;
extern char _dtcm_bss_start;
extern char _dtcm_bss_end;
extern uintptr_t __stack_chk_guard;
}

using namespace Ion::Device;

/* Second stage of the reset handler, running on the kernel main stack. */
extern "C" __attribute__((used, noreturn, noinline)) void kernel_start() {
  /* .data, .bss. The external flash is already memory-mapped by the
   * bootloader: the kernel itself executes from it. */
  Init::configureRAM();

  /* Relocate the vector table to SRAM: VTOR cannot point to 0x9xxxxxxx. */
  memcpy(&_isr_vector_table_start_ram, &_isr_vector_table_start_flash,
         &_isr_vector_table_end_ram - &_isr_vector_table_start_ram);
  Cortex::setVectorTable(&_isr_vector_table_start_ram);

  /* Tightly coupled memories: zero the DTCM buffers, copy the code that has
   * to run while the external flash is busy into ITCM. */
  memset(&_dtcm_bss_start, 0, &_dtcm_bss_end - &_dtcm_bss_start);
  memcpy(&_itcm_text_start_ram, &_itcm_text_start_flash,
         &_itcm_text_end_ram - &_itcm_text_start_ram);
  Cortex::dsb();
  Cortex::isb();

  /* Fixed until Kernel::main reseeds it from the RNG. */
  __stack_chk_guard = 0x5EED5EED;

  Cortex::enableFPU();
  Cortex::enableFaultHandlers();

  Kernel::main();
}

/* Reset handler. The bootloader jumps here with the kernel image mapped at
 * 0x90000000 (slot A) or 0x90400000 (slot B). Do not rely on the stack
 * pointer it leaves us: switch to our own main stack first, with interrupts
 * masked until the vector table is ours. Naked: no prologue, so nothing
 * touches the stack (or the not-yet-initialised canary) before the switch. */
extern "C" __attribute__((naked, noreturn)) void start() {
  asm volatile(
      "cpsid i\n"
      "ldr r0, =_main_stack_start\n"
      "msr msp, r0\n"
      "movs r0, #0\n"
      "msr control, r0\n"  // privileged, MSP, no FP context
      "isb\n"
      "b kernel_start\n"
      ".ltorg\n");
}
