#include <ion/authentication.h>
#include <ion/battery.h>
#include <ion/circuit_breaker.h>
#include <ion/crc.h>
#include <ion/events.h>
#include <ion/keyboard.h>
#include <ion/reset.h>
#include <kandinsky/color.h>
#include <kandinsky/rect.h>
#include <shared/drivers/svcall.h>

#include <type_traits>

#include "authentication.h"
#include "backlight.h"
#include "battery.h"
#include "circuit_breaker.h"
#include "display.h"
#include "events.h"
#include "external_flash.h"
#include "keyboard.h"
#include "led.h"
#include "power.h"
#include "svcall_count.h"
#include "system.h"
#include "timing.h"
#include "usb.h"
#include "userland_memory.h"

/* SVC dispatch table, indexed by the SVC_* numbers of
 * shared/ion/src/device/shared/drivers/svcall.h (the userland/kernel ABI of
 * Epsilon 26).
 *
 * Each row gives the kernel function and the C++ type of the userland stub
 * (shared/ion/src/device/userland/drivers/<x>.cpp). svcall_handler_as.S
 * forwards r0-r3 / s0-s15 unchanged, so both must have *exactly* the same
 * signature: a static_assert checks every row. Rows must stay in SVC
 * number order (also checked). */

extern "C" uint64_t svc_unimplemented();

namespace Ion {
namespace Device {
namespace SVC {

/* Wrappers adding pointer validation where the shared implementation reads
 * userland memory. */
static uint32_t crc32ByteSecure(const uint8_t* data, size_t length) {
  if (!UserlandMemory::isReadable(data, length)) {
    return 0;
  }
  return Ion::crc32Byte(data, length);
}

static uint32_t crc32DoubleWordSecure(const uint32_t* data, size_t length) {
  if (length > (SIZE_MAX / sizeof(uint32_t)) ||
      !UserlandMemory::isReadable(data, length * sizeof(uint32_t))) {
    return 0;
  }
  return Ion::crc32DoubleWord(data, length);
}

}  // namespace SVC
}  // namespace Device
}  // namespace Ion

namespace {
using namespace Ion::Device;
using Ion::Authentication::ClearanceLevel;
using Ion::Battery::Charge;
using Ion::CircuitBreaker::CheckpointType;
using CBStatus = Ion::CircuitBreaker::Status;
using Ion::Events::Event;
using Ion::Events::ShiftAlphaStatus;
using KState = Ion::Keyboard::State;
using Unimplemented = uint64_t();
}  // namespace

// clang-format off
#define SVC_TABLE(X) \
  X(SVC_AUTHENTICATION_CLEARANCE_LEVEL, Authentication::clearanceLevel, ClearanceLevel()) \
  X(SVC_BACKLIGHT_BRIGHTNESS, Backlight::brightness, uint8_t()) \
  X(SVC_BACKLIGHT_SET_BRIGHTNESS, Backlight::setBrightness, void(uint8_t)) \
  X(SVC_BATTERY_IS_CHARGING, Battery::isCharging, bool()) \
  X(SVC_BATTERY_LEVEL, Battery::level, Charge(bool)) \
  X(SVC_BATTERY_VOLTAGE, Battery::voltage, float()) \
  X(SVC_BOARD_UPDATE_CLEARANCE_LEVEL_FOR_EXTERNAL_APPS, Authentication::updateClearanceLevelForExternalApps, void()) \
  X(SVC_BOARD_UPDATE_CLEARANCE_LEVEL_FOR_UNAUTHENTICATED_USERLAND, Authentication::updateClearanceLevelForUnauthenticatedUserland, void(uint32_t)) \
  X(SVC_CIRCUIT_BREAKER_HAS_CHECKPOINT, CircuitBreaker::hasCheckpoint, bool(CheckpointType)) \
  X(SVC_CIRCUIT_BREAKER_LOAD_CHECKPOINT, CircuitBreaker::loadCheckpoint, void(CheckpointType)) \
  X(SVC_CIRCUIT_BREAKER_LOCK, CircuitBreaker::lock, void()) \
  X(SVC_CIRCUIT_BREAKER_SET_CHECKPOINT, CircuitBreaker::setCheckpoint, bool(CheckpointType)) \
  X(SVC_CIRCUIT_BREAKER_STATUS, CircuitBreaker::status, CBStatus()) \
  X(SVC_CIRCUIT_BREAKER_UNLOCK, CircuitBreaker::unlock, void()) \
  X(SVC_CIRCUIT_BREAKER_UNSET_CHECKPOINT, CircuitBreaker::unsetCheckpoint, void(CheckpointType)) \
  X(SVC_CRC32_BYTE, SVC::crc32ByteSecure, uint32_t(const uint8_t*, size_t)) \
  X(SVC_CRC32_WORD, SVC::crc32DoubleWordSecure, uint32_t(const uint32_t*, size_t)) \
  X(SVC_DISPLAY_POST_PUSH_MULTICOLOR, Display::POSTPushMulticolor, void(int, int)) \
  X(SVC_DISPLAY_PULL_RECT, Display::pullRect, void(KDRect, KDColor*)) \
  X(SVC_DISPLAY_PUSH_RECT, Display::pushRect, void(KDRect, const KDColor*)) \
  X(SVC_DISPLAY_PUSH_RECT_UNIFORM, Display::pushRectUniform, void(KDRect, KDColor)) \
  X(SVC_DISPLAY_WAIT_FOR_V_BLANK, Display::waitForVBlank, bool()) \
  X(SVC_EVENTS_COPY_TEXT, Events::copyTextSecure, size_t(uint8_t, char*, size_t)) \
  X(SVC_EVENTS_GET_EVENT, Events::getEvent, Event(int*)) \
  X(SVC_EVENTS_IS_DEFINED, Events::isDefinedSecure, bool(uint8_t)) \
  X(25 /* unused */, svc_unimplemented, Unimplemented) \
  X(SVC_EVENTS_SET_SHIFT_ALPHA_STATUS, Ion::Events::setShiftAlphaStatus, void(ShiftAlphaStatus)) \
  X(SVC_EVENTS_SET_SPINNER, Events::setSpinner, void(bool)) \
  X(SVC_EVENTS_SHIFT_ALPHA_STATUS, Ion::Events::shiftAlphaStatus, ShiftAlphaStatus()) \
  X(SVC_FCC_ID, System::fccId, const char*()) \
  X(SVC_FLASH_ERASE_SECTOR_WITH_INTERRUPTIONS, Flash::EraseSectorWithInterruptions, bool(int, bool)) \
  X(SVC_FLASH_MASS_ERASE_WITH_INTERRUPTIONS, Flash::MassEraseWithInterruptions, void(bool)) \
  X(SVC_FLASH_WRITE_MEMORY_WITH_INTERRUPTIONS, Flash::WriteMemoryWithInterruptions, bool(uint8_t*, const uint8_t*, size_t, bool)) \
  X(SVC_KEYBOARD_POP_STATE, Keyboard::popStateSVC, uint64_t()) \
  X(SVC_KEYBOARD_SCAN, Keyboard::scanSVC, uint64_t()) \
  X(SVC_LED_GET_COLOR, LED::getColor, KDColor()) \
  X(SVC_LED_SET_BLINKING, LED::setBlinking, void(uint16_t, float)) \
  X(SVC_LED_SET_COLOR, LED::setColor, void(KDColor)) \
  X(SVC_LED_UPDATE_COLOR_WITH_PLUG_AND_CHARGE, LED::updateColorWithPlugAndCharge, KDColor()) \
  X(SVC_PCB_VERSION, System::pcbVersion, uint32_t()) \
  X(40 /* unused */, svc_unimplemented, Unimplemented) \
  X(41 /* unused */, svc_unimplemented, Unimplemented) \
  X(SVC_POWER_SELECT_STANDBY_MODE, Power::selectStandbyMode, void(bool)) \
  X(SVC_POWER_STANDBY, Power::standby, void()) \
  X(SVC_POWER_SUSPEND, Power::suspend, void(bool)) \
  X(SVC_RANDOM, System::random, uint32_t()) \
  X(SVC_RESET_CORE, System::resetCore, void()) \
  X(SVC_SERIAL_NUMBER_COPY, System::serialNumberCopy, void(char*)) \
  X(SVC_TIMING_MILLIS, Ion::Timing::millis, uint64_t()) \
  X(SVC_TIMING_MSLEEP, Ion::Timing::msleep, void(uint32_t)) \
  X(SVC_TIMING_USLEEP, Ion::Timing::usleep, void(uint32_t)) \
  X(SVC_USB_DID_EXECUTE_DFU, USB::didExecuteDFU, void()) \
  X(SVC_USB_IS_PLUGGED, Ion::USB::isPlugged, bool()) \
  X(SVC_USB_SHOULD_INTERRUPT, USB::shouldInterruptDFU, bool(KState, bool)) \
  X(SVC_USB_WILL_EXECUTE_DFU, USB::willExecuteDFU, void()) \
  X(SVC_EVENTS_LONG_PRESS_COUNTER, Ion::Events::longPressCounter, int()) \
  X(SVC_COMPILATION_FLAGS, System::kernelCompilationFlags, uint16_t()) \
  X(SVC_BOOTLOADER_CRC32, System::bootloaderCRC32, uint32_t()) \
  X(SVC_LED_SET_LOCK, LED::setLock, void(bool)) \
  X(SVC_RESET_LAST_RESET_TYPE, System::lastResetType, Ion::Reset::ResetType())
// clang-format on

static_assert(PORT_SVC_NUMBER_OF_CALLS == SVC_NUMBER_OF_CALLS,
              "Update svcall_count.h to match shared/drivers/svcall.h");

namespace {

// Every kernel function has exactly the userland stub's signature.
#define SVC_CHECK_SIGNATURE(number, handler, ...)                       \
  static_assert(std::is_same_v<decltype(handler), __VA_ARGS__>,         \
                "SVC " #number ": " #handler " does not match the userland stub");
SVC_TABLE(SVC_CHECK_SIGNATURE)
#undef SVC_CHECK_SIGNATURE

#define SVC_NUMBER(number, ...) number,
constexpr int k_svcNumbers[] = {SVC_TABLE(SVC_NUMBER)};
#undef SVC_NUMBER

constexpr bool rowsMatchSVCNumbers() {
  for (int i = 0; i < static_cast<int>(sizeof(k_svcNumbers) / sizeof(int)); i++) {
    if (k_svcNumbers[i] != i) {
      return false;
    }
  }
  return true;
}

static_assert(sizeof(k_svcNumbers) / sizeof(int) == SVC_NUMBER_OF_CALLS,
              "The SVC table needs one row per SVC number");
static_assert(rowsMatchSVCNumbers(), "SVC table rows must be in SVC number order");

}  // namespace

/* Read by svcall_handler_as.S. GCC emits this as a constant table of
 * addresses (no static initializer); kernel_shared.ld refuses a non-empty
 * .init_array, which would reveal one. */
extern "C" void* const k_svcallTable[SVC_NUMBER_OF_CALLS] __attribute__((used)) = {
#define SVC_ENTRY(number, handler, ...) reinterpret_cast<void*>(&handler),
    SVC_TABLE(SVC_ENTRY)
#undef SVC_ENTRY
};
