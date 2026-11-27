#pragma once

#include <stddef.h>
#include <stdint.h>

namespace Ion {
namespace Device {
namespace Flash {

/* External NOR flash (8 MiB, OCTOSPI1, memory-mapped at 0x90000000) erase
 * and program, for storage, persisting bytes, external apps and DFU.
 *
 * The kernel itself executes from this flash, so every operation:
 *   1. copies source data to DTCM (the flash is unreadable meanwhile),
 *   2. masks interrupts and runs from ITCM (.itcm_text),
 *   3. takes OCTOSPI out of memory-mapped mode, issues the command with the
 *      same instruction/address width the bootloader configured (1-line SPI
 *      or 4-line QPI, 3- or 4-byte addresses), polls WIP,
 *   4. restores the memory-mapped configuration exactly, invalidates caches.
 * Octal or DTR configurations are refused (g_lastStatus = Unsupported).
 *
 * Writes overlapping the running slot's kernel + userland image are
 * refused: they would overwrite the code being executed. */

void init();  // protects the running image, once the userland is known

// SVC entry points (same signatures as the userland stubs)
void MassEraseWithInterruptions(bool handleInterrupts);
bool EraseSectorWithInterruptions(int i, bool handleInterrupts);
bool WriteMemoryWithInterruptions(uint8_t* destination, const uint8_t* source,
                                  size_t length, bool handleInterrupts);

}  // namespace Flash
}  // namespace Device
}  // namespace Ion
