#pragma once

/* Validation of pointers received from the userland through SVCs.
 *
 * The kernel runs privileged: without these checks, an SVC such as
 * pullRect or copyText could be used to write kernel RAM or peripherals.
 * Upstream calls the checked variants "...Secure". */

#include <config/board.h>
#include <stddef.h>
#include <stdint.h>

namespace Ion {
namespace Device {
namespace UserlandMemory {

using namespace Board::Config;

inline bool rangeWithin(uintptr_t start, size_t length, uintptr_t origin,
                        size_t size) {
  return start >= origin && length <= size && start - origin <= size - length;
}

/* Userland RAM: data, heap and process stack. */
inline bool isWritable(const void* p, size_t length) {
  uintptr_t a = reinterpret_cast<uintptr_t>(p);
  return p != nullptr && rangeWithin(a, length, UserlandSRAMOrigin, UserlandSRAMLength);
}

/* Userland RAM, or anything in the memory-mapped external flash (userland
 * code and constants, storage, external apps of either slot). */
inline bool isReadable(const void* p, size_t length) {
  uintptr_t a = reinterpret_cast<uintptr_t>(p);
  return isWritable(p, length) ||
         (p != nullptr && rangeWithin(a, length, ExternalFlashOrigin, ExternalFlashLength));
}

}  // namespace UserlandMemory
}  // namespace Device
}  // namespace Ion
