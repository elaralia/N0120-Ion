#include <ion/authentication.h>
#include <ion/crc.h>
#include <shared/drivers/svcall.h>

#include "svcall_count.h"

/* SVC dispatch table, indexed by the SVC_* numbers of
 * shared/ion/src/device/shared/drivers/svcall.h (the userland/kernel ABI of
 * Epsilon 26).
 *
 * To implement an SVC:
 *   1. write the kernel function with *exactly* the C++ signature of the
 *      userland stub in shared/ion/src/device/userland/drivers/<x>.cpp
 *      (same arguments, same return type);
 *   2. replace UNIMPLEMENTED by that function in the row below;
 *   3. add the source file to port.kernel.mak.
 *
 * The rows must stay in SVC number order; a static_assert enforces it. */

extern "C" uint64_t svc_unimplemented();

namespace Ion {
namespace Device {
namespace Port {

/* Who signed the running software, as reported to the userland. Upstream's
 * kernel answers NumWorks only for officially signed userlands; ThirdParty
 * turns off features such as exam mode. Pick what your bootloader/userland
 * combination should report. */
Ion::Authentication::ClearanceLevel clearanceLevel() {
  return Ion::Authentication::ClearanceLevel::ThirdParty;
}

}  // namespace Port
}  // namespace Device
}  // namespace Ion

#define UNIMPLEMENTED svc_unimplemented

// clang-format off
#define SVC_TABLE(X)                                                           \
  X(SVC_AUTHENTICATION_CLEARANCE_LEVEL,                    Ion::Device::Port::clearanceLevel) \
  X(SVC_BACKLIGHT_BRIGHTNESS,                              UNIMPLEMENTED)      \
  X(SVC_BACKLIGHT_SET_BRIGHTNESS,                          UNIMPLEMENTED)      \
  X(SVC_BATTERY_IS_CHARGING,                               UNIMPLEMENTED)      \
  X(SVC_BATTERY_LEVEL,                                     UNIMPLEMENTED)      \
  X(SVC_BATTERY_VOLTAGE,                                   UNIMPLEMENTED)      \
  X(SVC_BOARD_UPDATE_CLEARANCE_LEVEL_FOR_EXTERNAL_APPS,    UNIMPLEMENTED)      \
  X(SVC_BOARD_UPDATE_CLEARANCE_LEVEL_FOR_UNAUTHENTICATED_USERLAND, UNIMPLEMENTED) \
  X(SVC_CIRCUIT_BREAKER_HAS_CHECKPOINT,                    UNIMPLEMENTED)      \
  X(SVC_CIRCUIT_BREAKER_LOAD_CHECKPOINT,                   UNIMPLEMENTED)      \
  X(SVC_CIRCUIT_BREAKER_LOCK,                              UNIMPLEMENTED)      \
  X(SVC_CIRCUIT_BREAKER_SET_CHECKPOINT,                    UNIMPLEMENTED)      \
  X(SVC_CIRCUIT_BREAKER_STATUS,                            UNIMPLEMENTED)      \
  X(SVC_CIRCUIT_BREAKER_UNLOCK,                            UNIMPLEMENTED)      \
  X(SVC_CIRCUIT_BREAKER_UNSET_CHECKPOINT,                  UNIMPLEMENTED)      \
  X(SVC_CRC32_BYTE,                                        Ion::crc32Byte)     \
  X(SVC_CRC32_WORD,                                        Ion::crc32DoubleWord) \
  X(SVC_DISPLAY_POST_PUSH_MULTICOLOR,                      UNIMPLEMENTED)      \
  X(SVC_DISPLAY_PULL_RECT,                                 UNIMPLEMENTED)      \
  X(SVC_DISPLAY_PUSH_RECT,                                 UNIMPLEMENTED)      \
  X(SVC_DISPLAY_PUSH_RECT_UNIFORM,                         UNIMPLEMENTED)      \
  X(SVC_DISPLAY_WAIT_FOR_V_BLANK,                          UNIMPLEMENTED)      \
  X(SVC_EVENTS_COPY_TEXT,                                  UNIMPLEMENTED)      \
  X(SVC_EVENTS_GET_EVENT,                                  UNIMPLEMENTED)      \
  X(SVC_EVENTS_IS_DEFINED,                                 UNIMPLEMENTED)      \
  X(25 /* unused */,                                       UNIMPLEMENTED)      \
  X(SVC_EVENTS_SET_SHIFT_ALPHA_STATUS,                     UNIMPLEMENTED)      \
  X(SVC_EVENTS_SET_SPINNER,                                UNIMPLEMENTED)      \
  X(SVC_EVENTS_SHIFT_ALPHA_STATUS,                         UNIMPLEMENTED)      \
  X(SVC_FCC_ID,                                            UNIMPLEMENTED)      \
  X(SVC_FLASH_ERASE_SECTOR_WITH_INTERRUPTIONS,             UNIMPLEMENTED)      \
  X(SVC_FLASH_MASS_ERASE_WITH_INTERRUPTIONS,               UNIMPLEMENTED)      \
  X(SVC_FLASH_WRITE_MEMORY_WITH_INTERRUPTIONS,             UNIMPLEMENTED)      \
  X(SVC_KEYBOARD_POP_STATE,                                UNIMPLEMENTED)      \
  X(SVC_KEYBOARD_SCAN,                                     UNIMPLEMENTED)      \
  X(SVC_LED_GET_COLOR,                                     UNIMPLEMENTED)      \
  X(SVC_LED_SET_BLINKING,                                  UNIMPLEMENTED)      \
  X(SVC_LED_SET_COLOR,                                     UNIMPLEMENTED)      \
  X(SVC_LED_UPDATE_COLOR_WITH_PLUG_AND_CHARGE,             UNIMPLEMENTED)      \
  X(SVC_PCB_VERSION,                                       UNIMPLEMENTED)      \
  X(40 /* unused */,                                       UNIMPLEMENTED)      \
  X(41 /* unused */,                                       UNIMPLEMENTED)      \
  X(SVC_POWER_SELECT_STANDBY_MODE,                         UNIMPLEMENTED)      \
  X(SVC_POWER_STANDBY,                                     UNIMPLEMENTED)      \
  X(SVC_POWER_SUSPEND,                                     UNIMPLEMENTED)      \
  X(SVC_RANDOM,                                            UNIMPLEMENTED)      \
  X(SVC_RESET_CORE,                                        UNIMPLEMENTED)      \
  X(SVC_SERIAL_NUMBER_COPY,                                UNIMPLEMENTED)      \
  X(SVC_TIMING_MILLIS,                                     UNIMPLEMENTED)      \
  X(SVC_TIMING_MSLEEP,                                     UNIMPLEMENTED)      \
  X(SVC_TIMING_USLEEP,                                     UNIMPLEMENTED)      \
  X(SVC_USB_DID_EXECUTE_DFU,                               UNIMPLEMENTED)      \
  X(SVC_USB_IS_PLUGGED,                                    UNIMPLEMENTED)      \
  X(SVC_USB_SHOULD_INTERRUPT,                              UNIMPLEMENTED)      \
  X(SVC_USB_WILL_EXECUTE_DFU,                              UNIMPLEMENTED)      \
  X(SVC_EVENTS_LONG_PRESS_COUNTER,                         UNIMPLEMENTED)      \
  X(SVC_COMPILATION_FLAGS,                                 UNIMPLEMENTED)      \
  X(SVC_BOOTLOADER_CRC32,                                  UNIMPLEMENTED)      \
  X(SVC_LED_SET_LOCK,                                      UNIMPLEMENTED)      \
  X(SVC_RESET_LAST_RESET_TYPE,                             UNIMPLEMENTED)
// clang-format on

static_assert(PORT_SVC_NUMBER_OF_CALLS == SVC_NUMBER_OF_CALLS,
              "Update svcall_count.h to match shared/drivers/svcall.h");

namespace {

#define SVC_NUMBER(number, handler) number,
constexpr int k_svcNumbers[] = {SVC_TABLE(SVC_NUMBER)};
#undef SVC_NUMBER

constexpr bool rowsMatchSVCNumbers() {
  for (int i = 0; i < static_cast<int>(sizeof(k_svcNumbers) / sizeof(int));
       i++) {
    if (k_svcNumbers[i] != i) {
      return false;
    }
  }
  return true;
}

static_assert(sizeof(k_svcNumbers) / sizeof(int) == SVC_NUMBER_OF_CALLS,
              "The SVC table needs one row per SVC number");
static_assert(rowsMatchSVCNumbers(),
              "SVC table rows must be in SVC number order");

}  // namespace

/* Read by svcall_handler_as.S. GCC emits this as a constant table of
 * addresses (no static initializer), which kernel_shared.ld enforces by
 * refusing a non-empty .init_array. */
extern "C" void* const k_svcallTable[SVC_NUMBER_OF_CALLS]
    __attribute__((used)) = {
#define SVC_ENTRY(number, handler) reinterpret_cast<void*>(&handler),
        SVC_TABLE(SVC_ENTRY)
#undef SVC_ENTRY
};
