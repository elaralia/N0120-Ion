#pragma once

/* Small SVCs: reset, random numbers, device identity, build flags. */

#include <ion/reset.h>
#include <stdint.h>

namespace Ion {
namespace Device {
namespace System {

void init();  // records the reset cause, starts the RNG

/* Replace the fixed boot-time stack-protector canary with a random one.
 * Call from a function that never returns (Kernel::main). */
void seedStackCanary();

// SVC entry points (same signatures as the userland stubs)
void resetCore();
Ion::Reset::ResetType lastResetType();
uint32_t random();
void serialNumberCopy(char* buffer);
const char* fccId();
uint32_t pcbVersion();
uint16_t kernelCompilationFlags();
uint32_t bootloaderCRC32();

}  // namespace System
}  // namespace Device
}  // namespace Ion
