/* N0120-Ion kernel linker script (shared by slots A and B).
 *
 * Expects board.ld (generated from include/n0120/config/board.h) and
 * EPSILON_OFFSET (SlotAOffset or SlotBOffset) to be defined beforehand.
 *
 * Flash layout of one slot, as described in include/n0120/config/board.h:
 *
 *   SlotOrigin + 0x00 | signed payload prefix (8 B: security level, length)
 *   SlotOrigin + 0x08 | KernelHeader (24 B, magic 0xDEC00DF0)
 *   SlotOrigin + 0x20 | initialisation vector (INITIALISATION_VECTOR_SIZE words)
 *                     | .text / .rodata / .data load image
 *                     | 0xFF padding up to KernelLength (64 KiB)
 *   SlotOrigin + 64K  | userland (UserlandHeader, vector, code ...)
 *
 * SRAM layout (top of AXI SRAM, see KernelSRAMOrigin):
 *
 *   KernelSRAMOrigin  | kernel main stack (KernelStackLength)
 *                     | relocated vector table (1 KiB aligned, VTOR)
 *                     | .data | .bss | ... | stack canary (last 4 bytes)
 *
 * Tightly coupled memories (not used by the userland, whose RAM is the AXI
 * SRAM above; sizes assume the TCM_AXI_SHARED option bytes that give the
 * 256 KiB AXI SRAM board.h describes, i.e. ITCM >= 64 KiB):
 *   ITCM 0x00000400.. | .itcm_text: code that must run while the external
 *                     | flash is not memory-mapped (erase / program)
 *   DTCM 0x20000000.. | .dtcm_bss: larger kernel buffers (zeroed at boot)
 *
 * The bootloader's exact expectations are not public. This layout follows
 * the public headers (board.h, kernel_header.h, board_unprivileged.cpp).
 * Check it against what your unlocked bootloader does. */

KERNEL_ORIGIN = KernelVirtualOrigin + EPSILON_OFFSET;
PERSISTING_BYTES_ORIGIN = PersistingBytesVirtualOrigin + EPSILON_OFFSET;

MEMORY {
  KERNEL (rx)        : ORIGIN = KERNEL_ORIGIN, LENGTH = KernelLength
  PERSISTING_BYTES (r) : ORIGIN = PERSISTING_BYTES_ORIGIN, LENGTH = PersistingBytesLength
  SRAM_STACK (rw)    : ORIGIN = KernelSRAMOrigin, LENGTH = KernelStackLength
  SRAM_DATA_BSS (rw) : ORIGIN = KernelSRAMOrigin + KernelStackLength, LENGTH = KernelDataBSSLength
  /* Skip the first KiB of ITCM so that a null function pointer never lands
   * on kernel code. */
  ITCM (rwx)         : ORIGIN = 0x00000400, LENGTH = 0x10000 - 0x400
  DTCM (rw)          : ORIGIN = 0x20000000, LENGTH = 0x20000
}

SECTIONS {
  .signed_payload_prefix ORIGIN(KERNEL) : {
    /* Security level + payload length. Filled by a signing/packaging tool;
     * left erased (0xFF) here like upstream's unsigned builds. */
    LONG(0xFFFFFFFF)
    LONG(0xFFFFFFFF)
  } >KERNEL
  ASSERT(SIZEOF(.signed_payload_prefix) == SignedPayloadLength, "Signed payload prefix size mismatch")

  .kernel_header : {
    KEEP(*(.kernel_header))
  } >KERNEL
  ASSERT(SIZEOF(.kernel_header) == 24, "KernelHeader must be 24 bytes (see shared/drivers/kernel_header.h)")

  /* Linked in SRAM (VTOR cannot point to 0x9xxxxxxx), loaded right after the
   * kernel header so that the bootloader finds [initial MSP, reset handler]. */
  .isr_vector_table : {
    . = ALIGN(1024);
    _isr_vector_table_start_ram = .;
    KEEP(*(.isr_vector_table))
    _isr_vector_table_end_ram = .;
  } >SRAM_DATA_BSS AT>KERNEL
  _isr_vector_table_start_flash = LOADADDR(.isr_vector_table);
  ASSERT(_isr_vector_table_start_ram == ORIGIN(SRAM_DATA_BSS), "Vector table must start the kernel data/bss region")
  ASSERT((_isr_vector_table_start_ram & 0x3FF) == 0, "VTOR needs a 1 KiB aligned table for 145 entries")
  ASSERT(_isr_vector_table_start_flash == ORIGIN(KERNEL) + SignedPayloadLength + 24, "Initialisation vector must follow the kernel header")

  .text : {
    . = ALIGN(4);
    *(.text)
    *(.text.*)
  } >KERNEL

  .rodata : {
    . = ALIGN(4);
    *(.rodata)
    *(.rodata.*)
  } >KERNEL

  .init_array : {
    ALLOW_INIT_ARRAY = 0;
    INCLUDE init_array.ld
  } >KERNEL

  .data : {
    . = ALIGN(4);
    _data_section_start_flash = LOADADDR(.data);
    _data_section_start_ram = .;
    *(.data)
    *(.data.*)
    . = ALIGN(4);
    _data_section_end_ram = .;
  } >SRAM_DATA_BSS AT>KERNEL

  /* Code copied to ITCM by start(). Must not call anything in external
   * flash: see drivers/external_flash.cpp. */
  .itcm_text : {
    . = ALIGN(8);
    _itcm_text_start_ram = .;
    *(.itcm_text)
    *(.itcm_text.*)
    . = ALIGN(8);
    _itcm_text_end_ram = .;
  } >ITCM AT>KERNEL
  _itcm_text_start_flash = LOADADDR(.itcm_text);

  .fill : {
    FILL(0xFF);
    . = ORIGIN(KERNEL) + LENGTH(KERNEL) - 1;
    BYTE(0xFF)
  } >KERNEL

  .bss (NOLOAD) : {
    . = ALIGN(4);
    _bss_section_start_ram = .;
    *(.bss)
    *(.bss.*)
    *(COMMON)
    . = ALIGN(4);
    _bss_section_end_ram = .;
  } >SRAM_DATA_BSS

  .canary (NOLOAD) : {
    . = ORIGIN(SRAM_DATA_BSS) + LENGTH(SRAM_DATA_BSS) - CanaryLength;
    _canary_section_start_ram = .;
    KEEP(*(.canary))
    _canary_section_end_ram = .;
  } >SRAM_DATA_BSS
  ASSERT(_canary_section_end_ram - _canary_section_start_ram == CanaryLength, "Canary section must only hold __stack_chk_guard")

  .dtcm_bss (NOLOAD) : {
    . = ALIGN(8);
    _dtcm_bss_start = .;
    *(.dtcm_bss)
    *(.dtcm_bss.*)
    . = ALIGN(8);
    _dtcm_bss_end = .;
  } >DTCM

  .main_stack (NOLOAD) : {
    _main_stack_end = .;
    . = ORIGIN(SRAM_STACK) + LENGTH(SRAM_STACK);
    _main_stack_start = .;
  } >SRAM_STACK

  /* Not loaded: the userland owns these bytes; the kernel only needs their
   * addresses (exam mode / persisting bytes live here). */
  _persisting_bytes_buffer_start = ORIGIN(PERSISTING_BYTES);
  _persisting_bytes_buffer_end = ORIGIN(PERSISTING_BYTES) + LENGTH(PERSISTING_BYTES);

  /DISCARD/ : {
    *(.ARM.exidx*)
    *(.ARM.extab*)
  }
}
