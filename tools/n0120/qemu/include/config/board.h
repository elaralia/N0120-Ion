#ifndef ION_DEVICE_N0120_SHARED_DRIVERS_CONFIG_BOARD_H
#define ION_DEVICE_N0120_SHARED_DRIVERS_CONFIG_BOARD_H

/* QEMU test replacement for include/n0120/config/board.h.
 *
 * Same names, addresses moved onto the RAM of QEMU's mps2-an500 (Cortex-M7):
 *   0x00000000 4 MiB SSRAM1   -> "external flash": code + constants
 *   0x20000000 4 MiB SSRAM2/3 -> "AXI SRAM": userland 0x20000000.., kernel
 *                                RAM in the top 8 KiB of the first 256 KiB
 *   0x60000000 16 MiB PSRAM   -> "internal flash" (unused by the tests)
 * Only what the kernel files under test use is defined. Same include guard
 * as the real header, so whichever comes first on the include path wins. */

#include <stdint.h>

namespace Ion {
namespace Device {
namespace Board {
namespace Config {

constexpr uint32_t InternalFlashOrigin = 0x60000000;
constexpr uint32_t InternalFlashLength = 0x80000;
constexpr uint32_t PseudoOTPLength = 512;
constexpr uint32_t TrampolineLength = 0x400;
constexpr uint32_t BootloaderOrigin = InternalFlashOrigin;
constexpr uint32_t BootloaderLength = InternalFlashLength - PseudoOTPLength - TrampolineLength;
constexpr uint32_t TrampolineOrigin = BootloaderOrigin + BootloaderLength + PseudoOTPLength;

constexpr uint32_t ExternalFlashOrigin = 0x00000000;
constexpr uint32_t ExternalFlashLength = 0x400000;

constexpr uint32_t SRAMOrigin = 0x20000000;
constexpr uint32_t SRAMLength = 0x40000;
constexpr uint32_t KernelStackLength = 0x800;
constexpr uint32_t KernelDataBSSLength = 0x1800;
constexpr uint32_t KernelSRAMLength = KernelStackLength + KernelDataBSSLength;  // 8 KiB
constexpr uint32_t KernelSRAMOrigin = SRAMOrigin + SRAMLength - KernelSRAMLength;
constexpr uint32_t UserlandStackLength = 0x8000;
constexpr uint32_t UserlandSRAMOrigin = SRAMOrigin;
constexpr uint32_t UserlandSRAMLength = SRAMLength - KernelSRAMLength;

constexpr uint32_t CanaryLength = 4;
constexpr int NumberOfMPUSectors = 8;

}  // namespace Config
}  // namespace Board
}  // namespace Device
}  // namespace Ion

#endif
