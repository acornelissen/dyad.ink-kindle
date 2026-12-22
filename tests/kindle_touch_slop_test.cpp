// Host test for the port's nearest-target patch in FreeInkUI's findTouch
// (tools/build.py, touchGapSlop): a tap in a gap goes to the nearest target
// within the slop, but a release with no position (a swipe or drag: the
// firmware sends touchX/Y = -1) activates nothing, so the screen sees the
// swipe instead. Uses the patched header in the build mirror:
//   tools/build.py ... (once)
//   g++ -std=c++17 -Ibuild/fw/freeink-sdk/libs/ui/FreeInkUI/include \
//       tests/kindle_touch_slop_test.cpp -o /tmp/kts && /tmp/kts
#include "FreeInkUICore.h"

#include <cstdio>

namespace fui = freeink::ui;

static int failures = 0;
static void expect(bool ok, const char* what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) ++failures;
}

static fui::InputSnapshot release(int16_t x, int16_t y) {
  fui::InputSnapshot s{};
  s.touchReleased = true;
  s.touchX = x;
  s.touchY = y;
  return s;
}

int main() {
  constexpr fui::ActionId kDismiss = 1, kRow = 2;
  fui::touchGapSlop = 18;  // about 1.5 mm at the PW3's 125%

  fui::InteractionBuffer<8> hits;
  hits.clear();
  // The reader's sheet: a dismiss strip over the page at the top left, and a
  // list row lower down, both from x = 0.
  fui::Interaction dismiss{};
  dismiss.rect = fui::Rect{0, 0, 853, 400};
  dismiss.action = kDismiss;
  dismiss.inputMask = fui::InputTouch;
  hits.addInteraction(dismiss);
  fui::Interaction row{};
  row.rect = fui::Rect{0, 500, 853, 60};
  row.action = kRow;
  row.value = 3;
  row.inputMask = fui::InputTouch;
  hits.addInteraction(row);

  expect(hits.route(release(400, 520)).action == kRow, "a tap on the row hits it");
  expect(hits.route(release(400, 570)).action == kRow, "a tap 10 px under the row: nearest, the row");
  expect(!hits.route(release(400, 600)), "a tap 40 px away: nothing");
  expect(!hits.route(release(-1, -1)), "a release with no position (swipe): nothing");
  expect(!hits.route(release(-1, 520)), "no x: nothing");
  expect(!hits.route(release(400, -1)), "no y: nothing");

  std::printf(failures ? "%d FAILED\n" : "ALL PASS\n", failures);
  return failures ? 1 : 0;
}
