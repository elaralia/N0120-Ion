#pragma once

#include <stdint.h>

namespace Ion {
namespace Device {
namespace Backlight {

void init();
void shutdown();  // off, pin to analog (suspend)

// SVC entry points
void setBrightness(uint8_t b);  // 0 .. Ion::Backlight::MaxBrightness (240)
uint8_t brightness();

}  // namespace Backlight
}  // namespace Device
}  // namespace Ion
