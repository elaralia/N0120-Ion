#pragma once

#include <stdint.h>

namespace Ion {
namespace Device {
namespace Userland {

/* Slot the kernel is executing from, derived from its own link address. */
bool kernelRunsFromSlotA();

/* Address of the UserlandHeader that sits next to this kernel. */
uint32_t headerAddress();

/* Validate the userland next to this kernel, switch to unprivileged thread
 * mode on the userland's process stack and jump to its entry point. */
[[noreturn]] void launch();

}  // namespace Userland
}  // namespace Device
}  // namespace Ion
