#include "display.h"

#include <ion/display_constants.h>
#include <kandinsky/font.h>

#include "display_panel.h"
#include "placement.h"
#include "timing.h"
#include "userland_memory.h"

namespace Ion {
namespace Device {
namespace Display {

static_assert(sizeof(KDColor) == sizeof(uint16_t), "KDColor must be RGB565");

constexpr int k_width = Ion::Display::Width;
constexpr int k_height = Ion::Display::Height;

void init() { Panel::init(); }
bool configured() { return Panel::configured(); }

/* Intersect r with the screen. Returns false if nothing is left. */
static bool clip(KDRect r, int* x0, int* y0, int* x1, int* y1) {
  int left = r.x() < 0 ? 0 : r.x();
  int top = r.y() < 0 ? 0 : r.y();
  int right = r.x() + r.width() - 1;
  int bottom = r.y() + r.height() - 1;
  if (right >= k_width) {
    right = k_width - 1;
  }
  if (bottom >= k_height) {
    bottom = k_height - 1;
  }
  if (r.width() <= 0 || r.height() <= 0 || left > right || top > bottom) {
    return false;
  }
  *x0 = left;
  *y0 = top;
  *x1 = right;
  *y1 = bottom;
  return true;
}

static size_t area(KDRect r) { return size_t(r.width()) * size_t(r.height()); }

/* Unchecked kernel-internal primitives (kernel buffers, crash screen). */
static void fill(int x0, int y0, int x1, int y1, uint16_t color) {
  Panel::setWindow(x0, y0, x1, y1);
  Panel::beginWrite();
  Panel::writeRepeated(color, size_t(x1 - x0 + 1) * (y1 - y0 + 1));
  Panel::endWrite();
}

static void blit(int x, int y, int w, int h, const uint16_t* pixels) {
  Panel::setWindow(x, y, x + w - 1, y + h - 1);
  Panel::beginWrite();
  Panel::writePixels(pixels, size_t(w) * h);
  Panel::endWrite();
}

void pushRect(KDRect r, const KDColor* pixels) {
  int x0, y0, x1, y1;
  if (!configured() || !clip(r, &x0, &y0, &x1, &y1) ||
      !UserlandMemory::isReadable(pixels, area(r) * sizeof(KDColor))) {
    return;
  }
  const uint16_t* src = reinterpret_cast<const uint16_t*>(pixels);
  Panel::setWindow(x0, y0, x1, y1);
  Panel::beginWrite();
  int w = x1 - x0 + 1;
  if (w == r.width()) {
    // Not clipped horizontally: one contiguous run.
    Panel::writePixels(src + size_t(y0 - r.y()) * r.width(), size_t(w) * (y1 - y0 + 1));
  } else {
    for (int y = y0; y <= y1; y++) {
      Panel::writePixels(src + size_t(y - r.y()) * r.width() + (x0 - r.x()), w);
    }
  }
  Panel::endWrite();
}

void pushRectUniform(KDRect r, KDColor c) {
  int x0, y0, x1, y1;
  if (!configured() || !clip(r, &x0, &y0, &x1, &y1)) {
    return;
  }
  fill(x0, y0, x1, y1, static_cast<uint16_t>(c));
}

void pullRect(KDRect r, KDColor* pixels) {
  int x0, y0, x1, y1;
  if (!configured() || !clip(r, &x0, &y0, &x1, &y1) ||
      !UserlandMemory::isWritable(pixels, area(r) * sizeof(KDColor))) {
    return;
  }
  uint16_t* dst = reinterpret_cast<uint16_t*>(pixels);
  int w = x1 - x0 + 1;
  // One window per row keeps the read-back format simple when clipped.
  for (int y = y0; y <= y1; y++) {
    Panel::setWindow(x0, y, x1, y);
    if (!Panel::readPixels(dst + size_t(y - r.y()) * r.width() + (x0 - r.x()), w)) {
      return;  // link cannot read back (e.g. SPI without MISO)
    }
  }
}

bool waitForVBlank() {
  if (!configured() || !Panel::hasTearingEffect()) {
    /* No TE line: pretend, like upstream's dummy display. Pacing is then
     * the userland's own (escher redraws on events). */
    return true;
  }
  // TE goes high during vertical blanking: wait for a rising edge.
  constexpr uint32_t k_timeoutMs = 50;  // ~3 frames at 60 Hz
  uint64_t start = Ion::Timing::millis();
  while (Panel::tearingEffectHigh()) {
    if (Ion::Timing::millis() - start > k_timeoutMs) {
      return false;
    }
  }
  while (!Panel::tearingEffectHigh()) {
    if (Ion::Timing::millis() - start > k_timeoutMs) {
      return false;
    }
  }
  return true;
}

/* Pattern checked by POSTAndHardwareTests::LCDTimingGlyphFailures: tile
 * (i, j) starts with 1 << ((i + j) % 16) and every pixel XORs 0xFFFF. */
void POSTPushMulticolor(int rootNumberTiles, int tileSize) {
  if (!configured() || rootNumberTiles <= 0 || tileSize <= 0 ||
      rootNumberTiles * tileSize > k_height) {
    return;
  }
  for (int i = 0; i < rootNumberTiles; i++) {
    for (int j = 0; j < rootNumberTiles; j++) {
      int x = i * tileSize, y = j * tileSize;
      Panel::setWindow(x, y, x + tileSize - 1, y + tileSize - 1);
      Panel::beginWrite();
      uint16_t color = uint16_t(1 << ((i + j) % 16));
      for (int k = 0; k < tileSize * tileSize; k++) {
        Panel::writeRepeated(color, 1);
        color ^= 0xFFFF;
      }
      Panel::endWrite();
    }
  }
}

// Spinner ----------------------------------------------------------------------

/* Small 4-quadrant spinner in the top-right corner (title bar). The pixels
 * under it are saved on first draw and put back by hideSpinner(); without
 * read-back the title bar colour is used instead. */
constexpr int k_spinnerSize = 12;
constexpr int k_spinnerX = k_width - k_spinnerSize - 4;
constexpr int k_spinnerY = 3;
KERNEL_DTCM static uint16_t s_spinnerBackground[k_spinnerSize * k_spinnerSize];
static bool s_spinnerVisible = false;
static bool s_spinnerBackgroundSaved = false;
static uint8_t s_spinnerStep = 0;

void spin() {
  if (!configured()) {
    return;
  }
  const uint16_t k_lit = static_cast<uint16_t>(KDSpecialColors::k_lightThemeMain);
  if (!s_spinnerVisible) {
    s_spinnerBackgroundSaved = true;
    for (int y = 0; y < k_spinnerSize && s_spinnerBackgroundSaved; y++) {
      Panel::setWindow(k_spinnerX, k_spinnerY + y, k_spinnerX + k_spinnerSize - 1,
                       k_spinnerY + y);
      s_spinnerBackgroundSaved =
          Panel::readPixels(s_spinnerBackground + y * k_spinnerSize, k_spinnerSize);
    }
    s_spinnerVisible = true;
  }
  constexpr uint16_t k_dim = 0xFFDB;  // pale tint of the theme colour
  constexpr int h = k_spinnerSize / 2;
  // Quadrants clockwise: top-left, top-right, bottom-right, bottom-left
  constexpr int qx[4] = {0, h, h, 0};
  constexpr int qy[4] = {0, 0, h, h};
  for (int q = 0; q < 4; q++) {
    int x = k_spinnerX + qx[q] + 1, y = k_spinnerY + qy[q] + 1;
    fill(x, y, x + h - 3, y + h - 3, q == s_spinnerStep ? k_lit : k_dim);
  }
  s_spinnerStep = (s_spinnerStep + 1) & 3;
}

void hideSpinner() {
  if (!s_spinnerVisible) {
    return;
  }
  s_spinnerVisible = false;
  if (s_spinnerBackgroundSaved) {
    blit(k_spinnerX, k_spinnerY, k_spinnerSize, k_spinnerSize, s_spinnerBackground);
  } else {
    fill(k_spinnerX, k_spinnerY, k_spinnerX + k_spinnerSize - 1,
         k_spinnerY + k_spinnerSize - 1,
         static_cast<uint16_t>(KDSpecialColors::k_lightThemeMain));
  }
}

void setSleep(bool asleep) { Panel::setSleep(asleep); }

// Crash screen -----------------------------------------------------------------

/* Text with upstream's small font (7x14, compressed glyphs decoded by
 * kandinsky), drawn straight to the panel: usable from a fault handler. */
alignas(KDColor) KERNEL_DTCM static uint8_t s_glyphStorage[sizeof(KDFont::GlyphBuffer)];

static void drawText(const char* text, int x, int y, KDColor fg, KDColor bg) {
  const KDFont* font = KDFont::Font(KDFont::Size::Small);
  constexpr int w = KDFont::GlyphMaxWidth(KDFont::Size::Small);
  constexpr int h = KDFont::GlyphHeight(KDFont::Size::Small);
  auto* glyph = reinterpret_cast<KDFont::GlyphBuffer*>(s_glyphStorage);
  KDFont::RenderPalette palette = font->renderPalette(fg, bg);
  for (; *text && x + w <= k_width; text++, x += w) {
    font->setGlyphGrayscalesForCharacter(*text, glyph);
    font->colorizeGlyphBuffer(&palette, glyph);
    blit(x, y, w, h, reinterpret_cast<const uint16_t*>(glyph->colorBuffer()));
  }
}

void showPanicScreen(const char* const* lines, int numberOfLines) {
  if (!configured()) {
    return;
  }
  const KDColor bg = KDColor::RGB24(0x8B0000);
  const KDColor fg = KDColor::RGB24(0xFFFFFF);
  fill(0, 0, k_width - 1, k_height - 1, static_cast<uint16_t>(bg));
  constexpr int lineHeight = KDFont::GlyphHeight(KDFont::Size::Small) + 4;
  int y = 20;
  for (int i = 0; i < numberOfLines && y + lineHeight <= k_height; i++, y += lineHeight) {
    drawText(lines[i], 12, y, fg, bg);
  }
}

}  // namespace Display
}  // namespace Device
}  // namespace Ion
