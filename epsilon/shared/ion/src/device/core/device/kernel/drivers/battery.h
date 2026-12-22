#pragma once

#include <ion/battery.h>

namespace Ion {
namespace Device {
namespace Battery {

void init();

// SVC entry points (same signatures as the userland stubs)
bool isCharging();
Ion::Battery::Charge level(bool forceLevelUpdate);
float voltage();

}  // namespace Battery
}  // namespace Device
}  // namespace Ion
