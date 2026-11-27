#pragma once

#include <ion/authentication.h>
#include <stdint.h>

namespace Ion {
namespace Device {
namespace Authentication {

/* What the userland is told about who signed the software. Upstream's
 * kernel verifies signatures and answers NumWorks only for official
 * userlands. This port has no signature check, so the starting level is a
 * policy choice (k_initialLevel in authentication.cpp):
 *   - ThirdParty (default): like any unofficial software, exam mode and the
 *     exam LED are refused;
 *   - NumWorks: every feature behaves as on official software. Only for a
 *     calculator you never take to an exam: the exam-mode LED would then
 *     not prove anything. */
Ion::Authentication::ClearanceLevel clearanceLevel();

// SVC entry points
void updateClearanceLevelForExternalApps();
void updateClearanceLevelForUnauthenticatedUserland(uint32_t address);

}  // namespace Authentication
}  // namespace Device
}  // namespace Ion
