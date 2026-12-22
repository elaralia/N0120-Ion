/* QEMU mps2-an500 layout for the kernel harness (see include/config/board.h). */

MEMORY {
  CODE (rx)  : ORIGIN = 0x00000000, LENGTH = 4M
  URAM (rw)  : ORIGIN = 0x20000000, LENGTH = 0x3E000   /* UserlandSRAM */
  KSTACK (rw): ORIGIN = 0x2003E000, LENGTH = 0x800     /* KernelStackLength */
  KRAM (rw)  : ORIGIN = 0x2003E800, LENGTH = 0x1800    /* KernelDataBSSLength */
}

SECTIONS {
  .vectors 0 : { KEEP(*(.vectors)) } >CODE
  .text : { *(.text) *(.text.*) *(.itcm_text*) } >CODE
  .rodata : { . = ALIGN(4); *(.rodata) *(.rodata.*) } >CODE
  .init_array : { _init_array_start = .; KEEP(*(.init_array*)) _init_array_end = .; } >CODE
  ASSERT(_init_array_start == _init_array_end, "static constructors are not allowed")

  .kernel_data : {
    . = ALIGN(4);
    _kernel_data_start = .;
    *(.data) *(.data.*)
    . = ALIGN(4);
    _kernel_data_end = .;
  } >KRAM AT>CODE
  _kernel_data_flash = LOADADDR(.kernel_data);

  .kernel_bss (NOLOAD) : {
    . = ALIGN(8);
    _kernel_bss_start = .;
    *(.bss) *(.bss.*) *(COMMON) *(.dtcm_bss*)
    . = ALIGN(4);
    _kernel_bss_end = .;
    *(.canary)
  } >KRAM

  .userland_data : {
    _userland_data_start = .;
    _userland_data_end = .;
  } >URAM AT>CODE
  _userland_data_flash = LOADADDR(.userland_data);

  .userland_bss (NOLOAD) : {
    . = ALIGN(8);
    _userland_bss_start = .;
    *(.userland_bss*)
    . = ALIGN(4);
    _userland_bss_end = .;
  } >URAM

  _main_stack_start = ORIGIN(KSTACK) + LENGTH(KSTACK);
  _process_stack_start = ORIGIN(URAM) + LENGTH(URAM);

  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) }
}
