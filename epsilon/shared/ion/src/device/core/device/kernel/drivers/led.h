#pragma once

#include <kandinsky/color.h>
#include <stdint.h>

namespace Ion {
namespace Device {
namespace LED {

void init();
void shutdown();
void tick(uint32_t nowMs);  // SysTick: software PWM + blinking
void freezeForStop();       // steady state the hardware holds without SysTick

// SVC entry points (same signatures as the userland stubs)
KDColor getColor();
void setColor(KDColor c);
void setBlinking(uint16_t periodInMilliseconds, float dutyCycle);
void setLock(bool locked);
KDColor updateColorWithPlugAndCharge();

}  // namespace LED
}  // namespace Device
}  // namespace Ion
