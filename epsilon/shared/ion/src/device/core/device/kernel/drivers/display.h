#pragma once

#include <kandinsky/color.h>
#include <kandinsky/rect.h>

namespace Ion {
namespace Device {
namespace Display {

void init();
bool configured();

// SVC entry points (same signatures as the userland stubs)
void pushRect(KDRect r, const KDColor* pixels);
void pushRectUniform(KDRect r, KDColor c);
void pullRect(KDRect r, KDColor* pixels);
bool waitForVBlank();
void POSTPushMulticolor(int rootNumberTiles, int tileSize);

/* Busy indicator drawn by the kernel while the userland is stalling
 * (Ion::Events::setSpinner). spin() runs in the deferred interrupt. */
void spin();
void hideSpinner();

void setSleep(bool asleep);

/* Full-screen crash report (white on dark red, small font). Draws directly
 * to the panel: safe from fault handlers. No-op if the display is not
 * configured. */
void showPanicScreen(const char* const* lines, int numberOfLines);

}  // namespace Display
}  // namespace Device
}  // namespace Ion
