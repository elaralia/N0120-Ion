#pragma once

#include <ion/circuit_breaker.h>

namespace Ion {
namespace Device {
namespace CircuitBreaker {

/* Checkpoints let the kernel abort a long userland computation (e.g. a
 * Python script, a graph being plotted) when Home / Back / any key is
 * pressed, by resuming the userland where it set the checkpoint, with
 * Ion::CircuitBreaker::status() == Interrupted.
 *
 * Mechanism (PendSV, lowest priority, so no other handler is active):
 *   set:  save the userland's r4-r11, s16-s31, PSP, EXC_RETURN and the top
 *         k_stackSnapshotSize bytes of its stack (the exception frame plus
 *         the frames of setCheckpoint/stallUntilReady), status -> Set;
 *   load: copy that stack snapshot back, restore the registers and return
 *         from PendSV into the saved context, status -> Interrupted.
 * The userland frames above the snapshot stay valid as long as the caller
 * of setCheckpoint has not returned; hasCheckpoint() checks that through
 * the stack pointer. */

using Ion::CircuitBreaker::CheckpointType;
using Ion::CircuitBreaker::Status;

void init();

// SVC entry points (same signatures as the userland stubs)
bool hasCheckpoint(CheckpointType type);
void loadCheckpoint(CheckpointType type);
bool setCheckpoint(CheckpointType type);
Status status();
void unsetCheckpoint(CheckpointType type);
void lock();
void unlock();

}  // namespace CircuitBreaker
}  // namespace Device
}  // namespace Ion
