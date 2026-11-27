#pragma once

/* LCD panel backend interface. The SVC layer (display.cpp) clips and
 * validates; a backend only talks to the controller.
 *
 * Window semantics follow MIPI DCS: setWindow() selects the inclusive
 * rectangle [x0, x1] x [y0, y1]; pixels are then streamed row by row.
 *
 * Implemented backend: display_panel_dcs_fmc.cpp (DCS commands over an
 * 8080 parallel bus on the FMC, which is what the N0110 used). The N0120
 * panel may differ: add a backend and select it in port_board.h. */

#include <stddef.h>
#include <stdint.h>

namespace Ion {
namespace Device {
namespace Display {
namespace Panel {

bool configured();
void init();  // assumes the bootloader already initialised the panel
void setWindow(int x0, int y0, int x1, int y1);
void beginWrite();
void writePixels(const uint16_t* pixels, size_t count);
void writeRepeated(uint16_t pixel, size_t count);
void beginRead();
void readPixels(uint16_t* pixels, size_t count);
void setSleep(bool asleep);   // panel sleep in/out (suspend)
bool tearingEffectHigh();     // TE pin level, false if not wired
bool hasTearingEffect();

}  // namespace Panel
}  // namespace Display
}  // namespace Device
}  // namespace Ion
