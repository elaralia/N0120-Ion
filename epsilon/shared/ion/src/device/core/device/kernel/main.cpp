#include "main.h"

#include "drivers/backlight.h"
#include "drivers/battery.h"
#include "drivers/circuit_breaker.h"
#include "drivers/clocks.h"
#include "drivers/cortex.h"
#include "drivers/display.h"
#include "drivers/events.h"
#include "drivers/external_flash.h"
#include "drivers/keyboard.h"
#include "drivers/led.h"
#include "drivers/nvic.h"
#include "drivers/system.h"
#include "drivers/timing.h"
#include "drivers/usb.h"
#include "drivers/userland.h"

namespace Ion {
namespace Device {
namespace Kernel {

/* Kernel bring-up, called by start() once RAM and the vector table are set.
 *
 * Assumed done by the bootloader (the kernel runs from the external flash,
 * so at least the first two must hold): clock tree, OCTOSPI memory-mapped
 * mode, and probably the LCD (it drew the logo).
 *
 * Board-specific drivers stay inert until their section of
 * config/port_board.h is filled in and its `Configured` flag set. */
void main() {
  Clocks::init();  // first: everything else needs the frequencies
  NVIC::setSystemPriorities();
  NVIC::setPriority(NVIC::DeferredIRQn, NVIC::PriorityDeferred);
  NVIC::clearPending(NVIC::DeferredIRQn);
  NVIC::enable(NVIC::DeferredIRQn);

  System::init();  // reset cause, RNG
  System::seedStackCanary();
  CircuitBreaker::init();
  Events::init();

  /* Time base before the drivers: some of them wait (msleep) while
   * initialising (display init sequence, USB). Interrupts were masked in
   * start(). */
  asm volatile("cpsie i" ::: "memory");
  Timing::init();

  Keyboard::init();
  Display::init();
  Backlight::init();
  LED::init();
  Battery::init();
  Flash::init();

  USB::init();

  Userland::launch();
}

}  // namespace Kernel
}  // namespace Device
}  // namespace Ion
