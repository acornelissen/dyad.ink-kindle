#pragma once

// Touch target sizes in millimetres (docs/dyadell-touch-audit.md). The
// firmware sizes its controls in pixels for the 220 ppi Xteink; on a Kindle
// they shrink with the zoom (a 44 px button is 4.7 mm on the PW3). Every
// theme gets at least kTargetMm: FreeInkUI's minTouchSize (theme and device
// context), list rows, the theme metrics below (KindleTouch.cpp), and the
// screens' own constants through Px.

#include <algorithm>
#include <cstdint>

#include "KindleGeometry.h"

namespace kindle_touch {

constexpr float kTargetMm = 9.0f;

// The smallest tap target, in logical px: 9 mm, never under the SDK's 44.
inline int16_t minTouchSize() {
  static const int16_t px = static_cast<int16_t>(std::max(44, kindle_geometry::mmToLogical(kTargetMm)));
  return px;
}

inline int16_t atLeastTarget(const int px) { return static_cast<int16_t>(std::max<int>(px, minTouchSize())); }

// A firmware size constant raised to the touch target where it is used. The
// panel geometry is read on first use, not during static construction (it
// opens the framebuffer), so the constants stay `constexpr Px name{56};`.
struct Px {
  int16_t px;
  operator int16_t() const { return atLeastTarget(px); }
};

// A drawn length in millimetres, converted on use (e.g. a slider knob).
struct Mm {
  float mm;
  operator int16_t() const { return static_cast<int16_t>(kindle_geometry::mmToLogical(mm)); }
};

}  // namespace kindle_touch

// For firmware patches that only need the number (they declare these
// rather than include this header; defined in KindleTouch.cpp).
int16_t kindleMinTouchSize();
int kindleMmToLogical(float mm);
