#pragma once

/* Physical link to the LCD controller, selected by
 * Port::Board::Display::PanelBus (drivers/display_link.cpp). The DCS layer
 * (display_panel_dcs.cpp) only uses these primitives. */

#include <stddef.h>
#include <stdint.h>

namespace Ion {
namespace Device {
namespace Display {
namespace Link {

bool configured();
void init();

void command(uint8_t c);               // D/CX low
void data(uint8_t d);                  // D/CX high, one byte
void pixels(const uint16_t* p, size_t n);  // RGB565, big-endian on byte buses
void repeated(uint16_t pixel, size_t n);
void endWrite();                       // flush (SPI: wait for the last bit)

/* Read-back after command(): `units` bus reads (bytes, or words on a 16-bit
 * FMC bus). Returns false if the link cannot read (SPI without MISO). */
bool canRead();
bool beginRead(size_t units);
uint16_t readUnit();
void endRead();

constexpr bool wordBus();  // 16-bit FMC: one read gives 2 bytes

}  // namespace Link
}  // namespace Display
}  // namespace Device
}  // namespace Ion

#include <config/port_board.h>

constexpr bool Ion::Device::Display::Link::wordBus() {
  return Port::Board::Display::PanelBus == Port::Board::Display::Bus::FMC8080 &&
         Port::Board::Display::BusIs16Bit;
}
