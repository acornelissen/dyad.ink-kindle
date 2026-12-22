#pragma once
// Runtime size of the firmware's drawing buffer on the Kindle.
//
// The panel size comes from FBInk at startup (KindleScreen panelSize): 1448x1072
// on the Paperwhite 3, 2480x1860 on the Scribe (landscape buffer terms), both
// 300 ppi. CrossPoint's UI is laid out for ~220 ppi screens, so at 1:1
// everything is small. CPK_ZOOM (percent, 100-200; default 125 on the PW3, scaled
// up with the panel width, so 200 on the Scribe) makes the
// firmware draw into a smaller buffer that KindleScreen scales up to the full
// panel. Touch input is normalized, so it follows automatically.
// EInkDisplay::DISPLAY_* are only the largest supported panel, for storage.

#include <cstdint>
#include <cstdlib>

#include "EInkDisplay.h"
#include "KindleScreen.h"

namespace kindle_geometry {

struct Geometry {
  uint16_t width;       // firmware buffer, landscape, multiple of 8
  uint16_t height;
  uint16_t widthBytes;  // 1-bit framebuffer stride
  uint32_t bufferSize;  // 1-bit framebuffer bytes
  uint16_t zoomPercent;
};

inline const Geometry& get() {
  static const Geometry g = [] {
    // Landscape panel size. If the panel cannot be opened, HalDisplay::begin
    // exits (code 3); the PW3 size only keeps the numbers sane until then.
    uint16_t portraitW = 1072, portraitH = 1448;
    kindle_screen::panelSize(portraitW, portraitH);
    const long kPanelW = portraitH;
    const long kPanelH = portraitW;
    // Default: 125% on the PW3's 6" panel, scaled with the panel width so a
    // larger Kindle shows the same layout, just bigger (Scribe: 200%, capped).
    // Bigger screens are held further away, and their UI would otherwise be
    // as small as on the 6" panel.
    long zoom = (125L * portraitW / 1072 + 2) / 5 * 5;
    if (const char* z = std::getenv("CPK_ZOOM"); z && *z) zoom = std::strtol(z, nullptr, 10);
    if (zoom < 100) zoom = 100;
    if (zoom > 200) zoom = 200;
    Geometry out{};
    out.zoomPercent = static_cast<uint16_t>(zoom);
    out.width = static_cast<uint16_t>((kPanelW * 100 / zoom) & ~7L);
    out.height = static_cast<uint16_t>((kPanelH * out.width + kPanelW / 2) / kPanelW);
    if (zoom == 100) {
      out.width = static_cast<uint16_t>(kPanelW & ~7L);
      out.height = static_cast<uint16_t>(kPanelH);
    }
    out.widthBytes = out.width / 8;
    out.bufferSize = static_cast<uint32_t>(out.widthBytes) * out.height;
    return out;
  }();
  return g;
}

// Logical pixels for a length on the panel (300 ppi, scaled by the zoom):
// sizes in millimetres look the same on every model (Dyadell theme).
inline int mmToLogical(const float mm) {
  return static_cast<int>(mm * 30000.0f / (25.4f * static_cast<float>(get().zoomPercent)) + 0.5f);
}

// The smallest width >= minPx that lands on whole panel pixels at this zoom
// (a multiple of 4 at 125%), so a rule or bar is not smeared grey by the
// upscale. Falls back to minPx when that would more than double it.
inline int crispPx(const int minPx) {
  const int zoom = get().zoomPercent;
  for (int n = minPx; n <= minPx * 4; ++n) {
    if (n * zoom % 100 == 0) return n;
  }
  return minPx;
}

// A logical y or x moved down to where a crispPx(1) step starts on a whole
// panel pixel, so a rule's edges are not smeared either.
inline int crispFloor(const int v) {
  const int unit = crispPx(1);
  return v - ((v % unit) + unit) % unit;
}

}  // namespace kindle_geometry
