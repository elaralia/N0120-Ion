/* MIPI DCS panel driver, bus-independent (see display_link.cpp).
 *
 * Commands used (MIPI DCS 1.03; ST7789/ILI9341/GC9xxx-class controllers):
 *   0x10 SLPIN, 0x11 SLPOUT, 0x28 DISPOFF, 0x29 DISPON, 0x2A CASET,
 *   0x2B RASET, 0x2C RAMWR, 0x2E RAMRD, 0x35 TEON */

#include <config/port_board.h>

#include "display_link.h"
#include "display_panel.h"
#include "gpio.h"
#include "timing.h"

namespace Ion {
namespace Device {
namespace Display {
namespace Panel {

namespace Config = Port::Board::Display;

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

bool configured() { return Link::configured(); }

bool hasTearingEffect() { return Port::Board::isValid(Config::TearingEffectPin); }

static void runInitSequence() {
  if (Port::Board::isValid(Config::ResetPin)) {
    GPIO::configureOutput(Config::ResetPin, true);
    Ion::Timing::msleep(5);
    GPIO::write(Config::ResetPin, false);
    Ion::Timing::usleep(20);
    GPIO::write(Config::ResetPin, true);
    Ion::Timing::msleep(120);
  }
  const uint8_t* p = Config::InitSequence;
  const uint8_t* end = p + sizeof(Config::InitSequence);
  while (p + 2 <= end) {
    uint8_t cmd = p[0];
    uint8_t n = p[1];
    if (p + 2 + n + 1 > end) {
      break;  // malformed table: stop rather than read past it
    }
    Link::command(cmd);
    for (int i = 0; i < n; i++) {
      Link::data(p[2 + i]);
    }
    Link::endWrite();
    uint8_t delay = p[2 + n];
    if (delay) {
      Ion::Timing::msleep(delay);
    }
    p += 3 + n;
  }
}

void init() {
  if (!configured()) {
    return;
  }
  Link::init();
  if (Config::RunInitSequence) {
    runInitSequence();
  }
  if (hasTearingEffect()) {
    GPIO::configureInput(Config::TearingEffectPin, GPIO::Pull::None);
    Link::command(TearingEffectLineOn);
    Link::data(0x00);  // V-blank only
    Link::endWrite();
  }
}

static void sendRange(uint8_t command, int a, int b) {
  Link::command(command);
  Link::data(a >> 8);
  Link::data(a & 0xFF);
  Link::data(b >> 8);
  Link::data(b & 0xFF);
}

void setWindow(int x0, int y0, int x1, int y1) {
  sendRange(ColumnAddressSet, x0, x1);
  sendRange(PageAddressSet, y0, y1);
  Link::endWrite();
}

void beginWrite() { Link::command(MemoryWrite); }
void writePixels(const uint16_t* pixels, size_t count) { Link::pixels(pixels, count); }
void writeRepeated(uint16_t pixel, size_t count) { Link::repeated(pixel, count); }
void endWrite() { Link::endWrite(); }

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  // 6-bit components left-aligned in bytes (RGB666 read-back)
  return uint16_t((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
}

bool readPixels(uint16_t* pixels, size_t count) {
  if (!configured() || !Link::canRead() || count == 0) {
    return false;
  }
  constexpr bool rgb666 = Config::PixelReadFormat == Config::ReadFormat::RGB666Packed;
  size_t units;
  if constexpr (Link::wordBus()) {
    units = rgb666 ? (count * 3 + 1) / 2 : count;
  } else {
    units = count * (rgb666 ? 3 : 2);
  }
  units += Config::DummyReadsBeforePixels;
  Link::command(MemoryRead);
  if (!Link::beginRead(units)) {
    Link::endWrite();
    return false;
  }
  for (int i = 0; i < Config::DummyReadsBeforePixels; i++) {
    (void)Link::readUnit();
  }
  if constexpr (Link::wordBus()) {
    if constexpr (!rgb666) {
      while (count--) {
        *pixels++ = Link::readUnit();
      }
    } else {
      // 2 pixels in 3 words: [R1 G1] [B1 R2] [G2 B2] (high byte first)
      while (count >= 2) {
        uint16_t a = Link::readUnit(), b = Link::readUnit(), c = Link::readUnit();
        *pixels++ = rgb565(a >> 8, a & 0xFF, b >> 8);
        *pixels++ = rgb565(b & 0xFF, c >> 8, c & 0xFF);
        count -= 2;
      }
      if (count) {
        uint16_t a = Link::readUnit(), b = Link::readUnit();
        *pixels = rgb565(a >> 8, a & 0xFF, b >> 8);
      }
    }
  } else {
    while (count--) {
      if constexpr (rgb666) {
        uint8_t r = Link::readUnit(), g = Link::readUnit(), b = Link::readUnit();
        *pixels++ = rgb565(r, g, b);
      } else {
        uint8_t hi = Link::readUnit(), lo = Link::readUnit();
        *pixels++ = uint16_t(hi << 8 | lo);
      }
    }
  }
  Link::endRead();
  return true;
}

void setSleep(bool asleep) {
  if (!configured()) {
    return;
  }
  if (asleep) {
    Link::command(DisplayOff);
    Link::command(SleepIn);
    Link::endWrite();
    Ion::Timing::msleep(5);
  } else {
    Link::command(SleepOut);
    Link::endWrite();
    Ion::Timing::msleep(120);  // DCS: wait 120 ms after SLPOUT
    Link::command(DisplayOn);
    Link::endWrite();
  }
}

bool tearingEffectHigh() {
  return hasTearingEffect() && GPIO::read(Config::TearingEffectPin);
}

}  // namespace Panel
}  // namespace Display
}  // namespace Device
}  // namespace Ion
