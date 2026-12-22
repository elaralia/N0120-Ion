#pragma once

#include <config/port_board.h>
#include <ion/keyboard.h>
#include <stdint.h>

namespace Ion {
namespace Device {
namespace Keyboard {

/* Matrix keyboard, polled from SysTick (no EXTI: simpler, and a 5 ms poll
 * of 9 rows costs ~0.5 % CPU). New debounced states go into the shared
 * Ion::Keyboard::Queue, which is safe against this kind of preemption.
 * Inert (always "no key") until Port::Board::Keyboard::Configured. */
void init();
void shutdown();
void tick(uint32_t nowMs);

/* Pause/resume polling (DFU, suspend): the scan routine lives in external
 * flash and drives GPIOs. */
void setPollingEnabled(bool enabled);

/* Immediate scan of the matrix, without debouncing and without touching the
 * queue. Callable with interrupts masked. */
Ion::Keyboard::State scanRaw();

/* Stop-mode wake-up: drive only the ON/OFF key's row (or use its dedicated
 * pin) so that only ON/OFF changes a pin level. Gives back the pin to watch
 * and whether pressing reads low. false if the keyboard is not configured.
 * endOnOffWakeUp() releases the row again. */
bool prepareOnOffWakeUp(Port::Board::Pin* pin, bool* activeLow);
void endOnOffWakeUp();

// SVC entry points (userland: privateScan / privatePopState return uint64_t)
uint64_t scanSVC();
uint64_t popStateSVC();

}  // namespace Keyboard
}  // namespace Device
}  // namespace Ion
