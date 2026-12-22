// Touch sizes for every theme's metrics: see KindleTouch.h.
#include "KindleTouch.h"

#include "components/themes/BaseTheme.h"

// UITheme.cpp patch, each time the metrics are copied: rows and keys the
// themes size in pixels become at least the touch target. Tabs (Library,
// OPDS pagination), keyboard keys and some lists read these metrics directly.
void kindleTouchMetrics(ThemeMetrics& m) {
  m.menuRowHeight = kindle_touch::atLeastTarget(m.menuRowHeight);
  m.listRowHeight = kindle_touch::atLeastTarget(m.listRowHeight);
  m.listWithSubtitleRowHeight = kindle_touch::atLeastTarget(m.listWithSubtitleRowHeight);
  m.tabBarHeight = kindle_touch::atLeastTarget(m.tabBarHeight);
  m.keyboardKeyHeight = kindle_touch::atLeastTarget(m.keyboardKeyHeight);
}

int16_t kindleMinTouchSize() { return kindle_touch::minTouchSize(); }
int kindleMmToLogical(const float mm) { return kindle_geometry::mmToLogical(mm); }
