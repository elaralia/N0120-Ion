#include "authentication.h"

namespace Ion {
namespace Device {
namespace Authentication {

using Ion::Authentication::ClearanceLevel;

constexpr ClearanceLevel k_initialLevel = ClearanceLevel::ThirdParty;

static ClearanceLevel s_level = k_initialLevel;

ClearanceLevel clearanceLevel() { return s_level; }

/* The userland is about to run external apps: an official userland drops
 * to "NumWorks + third-party apps". */
void updateClearanceLevelForExternalApps() {
  if (s_level == ClearanceLevel::NumWorks) {
    s_level = ClearanceLevel::NumWorksAndThirdPartyApps;
  }
}

/* The userland is about to jump to an unauthenticated userland at
 * `address` (DFU-flashed custom firmware in the other slot). */
void updateClearanceLevelForUnauthenticatedUserland(uint32_t address) {
  (void)address;
  s_level = ClearanceLevel::ThirdParty;
}

}  // namespace Authentication
}  // namespace Device
}  // namespace Ion
