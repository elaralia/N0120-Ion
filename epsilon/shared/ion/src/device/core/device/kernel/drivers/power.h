#pragma once

namespace Ion {
namespace Device {
namespace Power {

// SVC entry points (same signatures as the userland stubs)
void selectStandbyMode(bool standbyMode);
void suspend(bool checkIfOnOffKeyReleased);
void standby();

}  // namespace Power
}  // namespace Device
}  // namespace Ion
