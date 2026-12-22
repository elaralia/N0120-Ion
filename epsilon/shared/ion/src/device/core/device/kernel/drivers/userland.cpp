#include "userland.h"

#include <config/board.h>
#include <shared/drivers/kernel_header.h>
#include <shared/drivers/trampoline.h>
#include <shared/drivers/userland_header.h>
#include <string.h>

#include "cortex.h"
#include "debug.h"
#include "mpu.h"

namespace Ion {
namespace Device {

extern const KernelHeader k_kernelHeader;

namespace Userland {

using namespace Board::Config;

/* Why the userland was not started, for the debugger:
 *   (gdb) p Ion::Device::Userland::g_launchStatus */
enum class LaunchStatus : uint32_t {
  NotTried = 0,
  Launched,
  InvalidHeader,
  VersionMismatch,
  InvalidVector,
};
volatile LaunchStatus g_launchStatus = LaunchStatus::NotTried;

/* The userland's memcpy/memset/str* are not linked into it: they jump
 * through a table of function pointers the bootloader keeps at
 * TrampolineOrigin in internal flash (shared/drivers/trampoline.cpp). An
 * unlocked bootloader without that table crashes the userland on its first
 * memcpy. Number of table entries pointing to Thumb code in internal flash:
 *   (gdb) p 'Ion::Device::Userland::g_validTrampolineEntries'  (expect 15) */
volatile uint32_t g_validTrampolineEntries = 0;

static uint32_t countValidTrampolineEntries() {
  const uint32_t* table = reinterpret_cast<const uint32_t*>(TrampolineOrigin);
  uint32_t valid = 0;
  for (int i = 0; i < NUMBER_OF_TRAMPOLINE_FUNCTIONS; i++) {
    uint32_t f = table[i];
    if ((f & 1) && f >= InternalFlashOrigin && f < InternalFlashOrigin + InternalFlashLength) {
      valid++;
    }
  }
  return valid;
}

bool kernelRunsFromSlotA() {
  return reinterpret_cast<uint32_t>(&k_kernelHeader) < SlotBOrigin;
}

uint32_t headerAddress() {
  uint32_t slotOffset = kernelRunsFromSlotA() ? SlotAOffset : SlotBOffset;
  return UserlandVirtualOrigin + slotOffset;
}

static bool versionMatches(uint32_t header) {
  char expected[KernelHeader::k_softwareVersionSize];
  UserlandHeader::ExtractExpectedSoftwareVersion(header, expected);
  return strncmp(expected, k_kernelHeader.softwareVersion(),
                 KernelHeader::k_softwareVersionSize) == 0;
}

void launch() {
  uint32_t header = headerAddress();
  if (!UserlandHeader::ValidAddress(header)) {
    g_launchStatus = LaunchStatus::InvalidHeader;
    Debug::panic();
  }
  if (!versionMatches(header)) {
    /* Upstream shows "OFFICIAL UPGRADE REQUIRED" here. Rebuild kernel and
     * userland from the same tree (same APP_VERSION). */
    g_launchStatus = LaunchStatus::VersionMismatch;
    Debug::panic();
  }

  /* The userland initialisation vector follows its header:
   *   [0] initial process stack pointer, [1] entry point, [2] drawString
   * (shared/ion/src/device/userland/boot/isr.cpp). */
  const uint32_t* vector =
      reinterpret_cast<const uint32_t*>(header + sizeof(UserlandHeader));
  uint32_t processStack = vector[0];
  uint32_t entryPoint = vector[1];
  if (processStack < UserlandSRAMOrigin ||
      processStack > UserlandSRAMOrigin + UserlandSRAMLength ||
      (entryPoint & 1) == 0) {
    g_launchStatus = LaunchStatus::InvalidVector;
    Debug::panic();
  }
  g_validTrampolineEntries = countValidTrampolineEntries();
  g_launchStatus = LaunchStatus::Launched;

  // Privilege separation: see mpu.h for the region map.
  MPU::configureForUserland();

  asm volatile(
      "msr psp, %[psp]\n"
      // CONTROL: nPRIV = 1 (unprivileged), SPSEL = 1 (use PSP), FPCA = 0
      "movs r0, #3\n"
      "msr control, r0\n"
      "isb\n"
      "bx %[entry]\n"
      :
      : [psp] "r"(processStack), [entry] "r"(entryPoint)
      : "r0", "memory");
  __builtin_unreachable();
}

}  // namespace Userland
}  // namespace Device
}  // namespace Ion
