#pragma once

#include <stdint.h>

namespace Ion {
namespace Device {
namespace MPU {

/* Memory protection set up before the kernel drops to the unprivileged
 * userland (ARMv7-M PMSA, Cortex-M7: 16 regions, higher number wins).
 *
 *  # region                 size    unprivileged      attributes
 *  0 OCTOSPI window 0x9...  256 MiB no access, XN     strongly ordered (*)
 *  1 external flash         8 MiB   read + execute    normal WBWA (default)
 *  2 internal flash         512 KiB read + execute    normal WT (default)
 *  3 AXI SRAM (userland)    256 KiB read/write, XN    normal WBWA (default)
 *  4 kernel AXI RAM         4 KiB   no access, XN     normal WBWA
 *  5 FMC bank 1 0x6...      256 MiB no access, XN     device (**)
 *  6 OTG_HS registers       256 KiB read/write, XN    device (default)
 *  privileged code: background default memory map (PRIVDEFENA)
 *
 * (*)  stops speculative reads past the 8 MiB flash, which hang OCTOSPI
 *      (ST AN4760 recommendation).
 * (**) the default map makes 0x60000000 normal cacheable memory: LCD
 *      command/data writes could then sit in the D-cache. Device memory
 *      keeps them ordered and uncached.
 *
 * Why the userland needs each grant:
 *   - internal flash: its memcpy/memset/str* go through the bootloader
 *     trampoline table at TrampolineOrigin (shared/drivers/trampoline.cpp)
 *     and execute bootloader code;
 *   - OTG_HS: its DFU stack drives the USB core directly.
 * Everything else (kernel RAM, TCMs, other peripherals) faults with a
 * MemManage, visible with n0120-fault in GDB. */
void configureForUserland();

/* Disable protection (e.g. before resetting). */
void disable();

/* Policy switch: set false in mpu.cpp to run the userland without
 * protection while bringing up a new board. */
bool enabled();

}  // namespace MPU
}  // namespace Device
}  // namespace Ion
