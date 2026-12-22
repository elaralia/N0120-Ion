#pragma once

#include <stdint.h>

namespace Ion {
namespace Device {
namespace Timing {

/* 1 kHz SysTick time base. The SysTick handler is also the kernel's
 * heartbeat: keyboard polling, LED blinking and stall detection hang off it
 * (see systick_handler in timing.cpp), so the kernel needs no other timer. */
void init();
void shutdown();

/* Account for time spent with interrupts masked (external flash erase):
 * adds the elapsed DWT cycles since `startCycles` to the millisecond
 * counter. */
void compensateMaskedInterval(uint32_t startCycles);

}  // namespace Timing
}  // namespace Device
}  // namespace Ion

namespace Ion {
namespace Timing {
// Same signatures as the userland stubs (SVC_TIMING_*).
void usleep(uint32_t us);
void msleep(uint32_t ms);
uint64_t millis();
}  // namespace Timing
}  // namespace Ion
