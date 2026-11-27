/* MIPI DCS panel on an 8080-style parallel bus driven by the FMC.
 *
 * The FMC turns writes to two addresses into bus cycles with the D/CX line
 * low (command) or high (data). Both addresses, the bus width and the read
 * format come from Port::Board::Display. The bootloader has already set up
 * the FMC bank, its pins and the panel itself (the logo is on screen), so
 * init() only enables the tearing-effect output.
 *
 * Commands used (MIPI DCS 1.03, supported by ST7789/ILI9341-class parts):
 *   0x10 SLPIN, 0x11 SLPOUT, 0x28 DISPOFF, 0x29 DISPON, 0x2A CASET,
 *   0x2B RASET, 0x2C RAMWR, 0x2E RAMRD, 0x35 TEON */

#include <config/port_board.h>

#include "display_panel.h"
#include "gpio.h"
#include "timing.h"

namespace Ion {
namespace Device {
namespace Display {
namespace Panel {

namespace Config = Port::Board::Display;

static_assert(Config::PanelBus == Config::Bus::FMC8080,
              "Only the FMC 8080 backend is implemented");
static_assert(Config::BusIs16Bit, "8-bit FMC bus not implemented yet");

enum Command : uint8_t {
  SleepIn = 0x10,
  SleepOut = 0x11,
  DisplayOff = 0x28,
  DisplayOn = 0x29,
  ColumnAddressSet = 0x2A,
  PageAddressSet = 0x2B,
  MemoryWrite = 0x2C,
  MemoryRead = 0x2E,
  TearingEffectLineOn = 0x35,
};

static inline volatile uint16_t* commandPort() {
  return reinterpret_cast<volatile uint16_t*>(Config::CommandAddress);
}
static inline volatile uint16_t* dataPort() {
  return reinterpret_cast<volatile uint16_t*>(Config::DataAddress);
}

static inline void command(uint8_t c) { *commandPort() = c; }
static inline void data(uint16_t d) { *dataPort() = d; }

bool configured() {
  return Config::Configured && Config::CommandAddress != 0 && Config::DataAddress != 0;
}

bool hasTearingEffect() { return Port::Board::isValid(Config::TearingEffectPin); }

void init() {
  if (!configured()) {
    return;
  }
  if (hasTearingEffect()) {
    GPIO::configureInput(Config::TearingEffectPin, GPIO::Pull::None);
    command(TearingEffectLineOn);
    data(0x00);  // V-blank only
  }
}

void setWindow(int x0, int y0, int x1, int y1) {
  command(ColumnAddressSet);
  data(x0 >> 8);
  data(x0 & 0xFF);
  data(x1 >> 8);
  data(x1 & 0xFF);
  command(PageAddressSet);
  data(y0 >> 8);
  data(y0 & 0xFF);
  data(y1 >> 8);
  data(y1 & 0xFF);
}

void beginWrite() { command(MemoryWrite); }

void writePixels(const uint16_t* pixels, size_t count) {
  volatile uint16_t* port = dataPort();
  while (count--) {
    *port = *pixels++;
  }
}

void writeRepeated(uint16_t pixel, size_t count) {
  volatile uint16_t* port = dataPort();
  while (count--) {
    *port = pixel;
  }
}

void beginRead() {
  command(MemoryRead);
  for (int i = 0; i < Config::DummyReadsBeforePixels; i++) {
    (void)*dataPort();
  }
}

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  // 6-bit components left-aligned in bytes (RGB666 read-back)
  return uint16_t((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
}

void readPixels(uint16_t* pixels, size_t count) {
  volatile uint16_t* port = dataPort();
  if constexpr (Config::PixelReadFormat == Config::ReadFormat::RGB565) {
    while (count--) {
      *pixels++ = *port;
    }
    return;
  }
  /* RGB666 on a 16-bit bus: 2 pixels in 3 words
   *   [R1 G1] [B1 R2] [G2 B2]  (high byte first) */
  while (count >= 2) {
    uint16_t a = *port, b = *port, c = *port;
    *pixels++ = rgb565(a >> 8, a & 0xFF, b >> 8);
    *pixels++ = rgb565(b & 0xFF, c >> 8, c & 0xFF);
    count -= 2;
  }
  if (count) {
    uint16_t a = *port, b = *port;
    *pixels = rgb565(a >> 8, a & 0xFF, b >> 8);
  }
}

void setSleep(bool asleep) {
  if (!configured()) {
    return;
  }
  if (asleep) {
    command(DisplayOff);
    command(SleepIn);
    Ion::Timing::msleep(5);
  } else {
    command(SleepOut);
    Ion::Timing::msleep(120);  // DCS: wait 120 ms after SLPOUT
    command(DisplayOn);
  }
}

bool tearingEffectHigh() {
  return hasTearingEffect() && GPIO::read(Config::TearingEffectPin);
}

}  // namespace Panel
}  // namespace Display
}  // namespace Device
}  // namespace Ion
