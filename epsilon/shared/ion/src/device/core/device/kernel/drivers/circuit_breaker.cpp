#include "circuit_breaker.h"

#include <config/board.h>
#include <ion/src/shared/keyboard_queue.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "nvic.h"
#include "placement.h"

/* Register context exchanged with pendsv_handler (circuit_breaker_as.S).
 * Layout is fixed: the assembly uses these offsets. */
struct CircuitBreakerContext {
  uint32_t psp;         // +0
  uint32_t excReturn;   // +4
  uint32_t r4_r11[8];   // +8
  uint32_t s16_s31[16]; // +40 (only meaningful if EXC_RETURN[4] == 0)
};
static_assert(offsetof(CircuitBreakerContext, r4_r11) == 8, "asm layout");
static_assert(offsetof(CircuitBreakerContext, s16_s31) == 40, "asm layout");

extern "C" {
/* Filled by pendsv_handler with the interrupted userland context. In kernel
 * AXI RAM: PendSV writes it before calling C. */
CircuitBreakerContext g_circuitBreakerCurrent;
CircuitBreakerContext* circuit_breaker_pendsv();
}

namespace Ion {
namespace Device {
namespace CircuitBreaker {

/* Bytes of userland stack saved from the PSP upwards. It must cover the
 * exception frame (up to 104 bytes with FP state) plus the frames of
 * Ion::CircuitBreaker::setCheckpoint and stallUntilReady. Upstream measured
 * 120-152 bytes; keep a margin. */
constexpr size_t k_stackSnapshotSize = 256;
constexpr int k_numberOfTypes =
    static_cast<int>(CheckpointType::NumberOfCheckpoints);

struct Checkpoint {
  CircuitBreakerContext context;
  uint8_t stack[k_stackSnapshotSize];
  uint32_t stackBytes;
  bool valid;
};

KERNEL_DTCM static Checkpoint s_checkpoints[k_numberOfTypes];

enum class Pending : uint8_t { None, Set, Load };
static volatile Pending s_pending = Pending::None;
static volatile CheckpointType s_pendingType = CheckpointType::Home;
volatile Status s_status = Status::Interrupted;  // extern: visible in GDB
volatile int s_locks = 0;
static volatile bool s_loadDeferred = false;
static volatile CheckpointType s_deferredType = CheckpointType::Home;

static int index(CheckpointType t) { return static_cast<int>(t); }

static uint32_t currentPSP() {
  uint32_t psp;
  asm volatile("mrs %0, psp" : "=r"(psp));
  return psp;
}

void init() {
  for (auto& c : s_checkpoints) {
    c.valid = false;
  }
  s_pending = Pending::None;
  s_status = Status::Interrupted;
  s_locks = 0;
  s_loadDeferred = false;
}

Status status() { return s_status; }

bool hasCheckpoint(CheckpointType type) {
  int i = index(type);
  if (i < 0 || i >= k_numberOfTypes || !s_checkpoints[i].valid) {
    return false;
  }
  /* Valid only while the userland is still deeper in its (descending) stack
   * than when the checkpoint was set. */
  return currentPSP() < s_checkpoints[i].context.psp;
}

void unsetCheckpoint(CheckpointType type) {
  // Unsetting a checkpoint also unsets the lower-priority ones after it.
  for (int i = index(type); i < k_numberOfTypes; i++) {
    s_checkpoints[i].valid = false;
  }
}

static void request(Pending action, CheckpointType type) {
  s_pendingType = type;
  s_pending = action;
  s_status = Status::Busy;
  NVIC::pendPendSV();
}

bool setCheckpoint(CheckpointType type) {
  if (index(type) >= k_numberOfTypes || Device::CircuitBreaker::hasCheckpoint(type) ||
      s_pending != Pending::None) {
    return false;  // keep the oldest (outermost) checkpoint
  }
  request(Pending::Set, type);
  return true;
}

void loadCheckpoint(CheckpointType type) {
  if (!Device::CircuitBreaker::hasCheckpoint(type) || s_pending != Pending::None) {
    return;
  }
  if (s_locks > 0) {
    // e.g. the userland is writing storage: jump once it unlocks.
    if (!s_loadDeferred) {
      s_loadDeferred = true;
      s_deferredType = type;
    }
    return;
  }
  s_loadDeferred = false;
  Ion::Keyboard::Queue::sharedQueue()->flush();
  // Lower checkpoints refer to stack that is about to be unwound.
  if (index(type) + 1 < k_numberOfTypes) {
    Device::CircuitBreaker::unsetCheckpoint(static_cast<CheckpointType>(index(type) + 1));
  }
  request(Pending::Load, type);
}

void lock() { s_locks = s_locks + 1; }

void unlock() {
  if (s_locks > 0) {
    s_locks = s_locks - 1;
  }
  if (s_locks == 0 && s_loadDeferred) {
    Device::CircuitBreaker::loadCheckpoint(s_deferredType);
  }
}

}  // namespace CircuitBreaker
}  // namespace Device
}  // namespace Ion

using namespace Ion::Device::CircuitBreaker;

/* Called by pendsv_handler with the userland context saved in
 * g_circuitBreakerCurrent. Returns the context to resume. */
CircuitBreakerContext* circuit_breaker_pendsv() {
  Pending action = s_pending;
  s_pending = Pending::None;
  int i = index(s_pendingType);
  Checkpoint& c = s_checkpoints[i];

  uint32_t stackTop = Ion::Device::Board::Config::UserlandSRAMOrigin +
                      Ion::Device::Board::Config::UserlandSRAMLength;

  if (action == Pending::Set) {
    uint32_t psp = g_circuitBreakerCurrent.psp;
    uint32_t bytes = k_stackSnapshotSize;
    if (psp + bytes > stackTop) {
      bytes = stackTop - psp;
    }
    c.context = g_circuitBreakerCurrent;
    memcpy(c.stack, reinterpret_cast<const void*>(psp), bytes);
    c.stackBytes = bytes;
    c.valid = true;
    s_status = Status::Set;
    return &g_circuitBreakerCurrent;
  }

  if (action == Pending::Load && c.valid) {
    memcpy(reinterpret_cast<void*>(c.context.psp), c.stack, c.stackBytes);
    s_status = Status::Interrupted;
    return &c.context;
  }

  // Spurious PendSV, or the checkpoint vanished: resume where we were.
  s_status = Status::Interrupted;
  return &g_circuitBreakerCurrent;
}
