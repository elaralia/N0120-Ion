#pragma once

#include <config/port_board.h>

namespace Ion {
namespace Device {
namespace StopMode {

/* Stop mode (RM0468 §6.6.8): CPU and D1/D2 clocks off, RAM and registers
 * retained, wake-up on an EXTI line. Used by Power::suspend.
 *
 * Why the entry/exit lives in ITCM (stop_mode.cpp, ram_stop_and_restore):
 * after wake-up the system runs from HSI with every PLL and HSE off. If the
 * OCTOSPI kernel clock comes from a PLL, the external flash (where all
 * other kernel code lives) cannot be read until the clock tree is back, so
 * nothing in flash may run in between, not even an interrupt handler:
 * interrupts stay masked (PRIMASK) across the whole sequence; a pending
 * EXTI interrupt still wakes WFI.
 *
 * Wake-up sources: up to two GPIO lines (ON/OFF key, VBUS). Returns false
 * if Stop could not be used (no pin, line conflict); the caller then falls
 * back to a WFI loop. */
struct WakeUpLine {
  Port::Board::Pin pin;
  bool risingEdge;
  bool fallingEdge;
};

bool enter(const WakeUpLine* lines, int numberOfLines);

/* Number of Stop periods so far and of wake-ups that timed out on a clock
 * (diagnostics: 'Ion::Device::StopMode::g_...' in GDB). */
extern volatile uint32_t g_stopCount;
extern volatile uint32_t g_clockRestoreFailures;

}  // namespace StopMode
}  // namespace Device
}  // namespace Ion
