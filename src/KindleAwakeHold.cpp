// Kindle: glue for the keep-awake rule (KindleAwakeHold.h), called from the
// patched main loop (tools/build.py, src/main.cpp).
#include "KindleAwakeHold.h"

#include <cstdio>
#include <cstdlib>

#include "KindleMaint.h"
#include "KindleServe.h"

namespace {

// CPK_TEST_HOLD_WINDOW_MS: a shorter window for test runs (environment
// only: both launchers refuse CPK_TEST_* from crosspoint.conf).
long window() {
  static const long ms = [] {
    const char* v = std::getenv("CPK_TEST_HOLD_WINDOW_MS");
    if (!v || !*v) return kindle_awake::kHoldWindowMs;
    char* end = nullptr;
    const long n = std::strtol(v, &end, 10);
    if (*end || n < 1000 || n > kindle_awake::kHoldWindowMs) return kindle_awake::kHoldWindowMs;
    std::fprintf(stderr, "[kindle] keep-awake window %ld ms (test)\n", n);
    return n;
  }();
  return ms;
}

}  // namespace

void kindlePowerdHoldAwake();  // HalGPIO.cpp

// True when the firmware's hold (activityManager.preventAutoSleep()) still
// counts. `userInput`: the main loop saw a touch or key this frame.
bool kindleHoldAwake(bool userInput, bool hold) {
  static long lastInput = 0;
  static bool lapsed = false;
  const long now = kindle_maint::nowMs();
  if (userInput || lastInput == 0) lastInput = now;
  const bool counts = kindle_awake::holdCounts(hold, now, lastInput, kindle_serve::lastRequestAt(), window());
  if (hold && !counts && !lapsed)
    std::fprintf(stderr, "[kindle] keep-awake hold lapsed: no touch or request within the window\n");
  lapsed = hold && !counts;
  if (counts) kindlePowerdHoldAwake();
  return counts;
}
