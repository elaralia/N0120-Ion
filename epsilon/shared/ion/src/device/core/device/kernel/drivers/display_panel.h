#pragma once

/* LCD panel interface. The SVC layer (display.cpp) clips and validates; the
 * panel layer (display_panel_dcs.cpp) speaks MIPI DCS to the controller
 * through a bus link (display_link.cpp: FMC 16/8-bit or 4-wire SPI).
 *
 * Window semantics follow MIPI DCS: setWindow() selects the inclusive
 * rectangle [x0, x1] x [y0, y1]; pixels are then streamed row by row.
 * Every write sequence is beginWrite(), pixels..., endWrite(). */

#include <stddef.h>
#include <stdint.h>

namespace Ion {
namespace Device {
namespace Display {
namespace Panel {

bool configured();
/* Link setup, TE pin, and the optional init sequence (port_board.h). */
void init();
void setWindow(int x0, int y0, int x1, int y1);
void beginWrite();
void writePixels(const uint16_t* pixels, size_t count);
void writeRepeated(uint16_t pixel, size_t count);
void endWrite();
/* Read `count` RGB565 pixels from the current window. False (buffer left
 * untouched) if the link cannot read back. */
bool readPixels(uint16_t* pixels, size_t count);
void setSleep(bool asleep);   // panel sleep in/out (suspend)
bool tearingEffectHigh();     // TE pin level, false if not wired
bool hasTearingEffect();

}  // namespace Panel
}  // namespace Display
}  // namespace Device
}  // namespace Ion
