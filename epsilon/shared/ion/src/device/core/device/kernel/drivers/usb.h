#pragma once

#include <ion/keyboard.h>

namespace Ion {
namespace Device {
namespace USB {

/* OTG_HS core with its embedded full-speed PHY (PA11/PA12), device mode,
 * soft-disconnected. The DFU stack itself (shared/ion/src/device/shared/usb)
 * runs in the userland and drives the OTG registers directly; the kernel
 * only powers, clocks and resets the core, and reports plug/enumeration. */
void init();
void shutdown();

// SVC entry points
void willExecuteDFU();
void didExecuteDFU();
bool shouldInterruptDFU(Ion::Keyboard::State exitKeys, bool bubbleUpEvents);

}  // namespace USB
}  // namespace Device
}  // namespace Ion

namespace Ion {
namespace USB {
bool isPlugged();     // SVC_USB_IS_PLUGGED
bool isEnumerated();  // kernel only (platform events)
}  // namespace USB
}  // namespace Ion
