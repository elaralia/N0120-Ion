#include "main.h"

#include "drivers/cortex.h"
#include "drivers/userland.h"

namespace Ion {
namespace Device {
namespace Kernel {

/* Kernel bring-up, called by start() once RAM and the vector table are set.
 *
 * What the bootloader is assumed to have done already (the kernel runs from
 * the external flash, so at least the first two must hold):
 *   - clock tree (PLLs, flash wait states, voltage scaling),
 *   - OCTOSPI in memory-mapped mode for the external flash at 0x90000000,
 *   - probably the LCD (the boot logo is drawn by the bootloader).
 *
 * Porting order that gives visible progress early (see PORTING.md):
 *   timing (SysTick) -> keyboard -> display -> backlight -> LED -> battery
 *   -> USB/DFU -> flash write -> power/standby -> circuit breaker. */
void main() {
  /* TODO(port): init drivers here, e.g.
   *   Timing::init();     // SysTick at 1 kHz, needed by msleep/millis
   *   Keyboard::init();
   *   Display::init();    // if the bootloader's LCD setup is not enough
   * then hook their SVCs in drivers/svcall_table.cpp. */

  /* Global interrupts were masked in start(). */
  asm volatile("cpsie i" ::: "memory");

  Userland::launch();
}

}  // namespace Kernel
}  // namespace Device
}  // namespace Ion
