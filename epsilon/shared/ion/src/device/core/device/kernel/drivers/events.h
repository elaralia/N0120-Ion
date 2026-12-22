#pragma once

#include <ion/events.h>
#include <stddef.h>
#include <stdint.h>

namespace Ion {
namespace Device {
namespace Events {

/* Kernel side of Ion::Events. The event logic itself (repetition, shift /
 * alpha, long press) is upstream's public shared/ion/src/shared/events.cpp;
 * this file provides its platform hooks plus:
 *   - stall detection: if the userland has not asked for an event for
 *     k_stallDelayMs, it is "stalling" (busy computing). Preemptive keys
 *     (Home, Back, OnOff, any key with an AnyKey checkpoint) then load a
 *     circuit-breaker checkpoint, and the spinner is shown if enabled.
 * The stalling work runs in the deferred interrupt (below SVC priority), so
 * it never draws in the middle of a userland display call. */
void init();
void tick(uint32_t nowMs);

// SVC entry points
Ion::Events::Event getEvent(int* timeout);
size_t copyTextSecure(uint8_t eventId, char* buffer, size_t bufferSize);
bool isDefinedSecure(uint8_t eventId);
void setSpinner(bool enabled);

/* Off while the userland runs DFU (it does not ask for events then). */
void setStallDetectionEnabled(bool enabled);

}  // namespace Events
}  // namespace Device
}  // namespace Ion
