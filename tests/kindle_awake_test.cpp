// Host test for the keep-awake rule (KindleAwakeHold.h).
//   g++ -std=c++17 -Isrc tests/kindle_awake_test.cpp -o /tmp/kaw && /tmp/kaw
#include "KindleAwakeHold.h"

#include <cstdio>

static int failures = 0;
static void expect(bool ok, const char* what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) ++failures;
}

int main() {
  using kindle_awake::holdCounts;
  using kindle_awake::kHoldWindowMs;
  const long t0 = 1000000;
  expect(!holdCounts(false, t0, t0, t0), "no hold: never counts");
  expect(holdCounts(true, t0 + 1000, t0, 0), "hold, a touch a second ago: counts");
  expect(holdCounts(true, t0 + kHoldWindowMs - 1, t0, 0), "hold, a touch just inside the window: counts");
  expect(!holdCounts(true, t0 + kHoldWindowMs, t0, 0), "hold, no touch for the window, no request: lapses");
  expect(holdCounts(true, t0 + kHoldWindowMs + 5000, t0, t0 + kHoldWindowMs),
         "hold, a server request 5 s ago (upload chunk): counts");
  expect(!holdCounts(true, t0 + 3 * kHoldWindowMs, t0, t0 + kHoldWindowMs),
         "hold, the last request a window ago: lapses");
  expect(holdCounts(true, t0 + 3 * kHoldWindowMs, t0 + 3 * kHoldWindowMs - 10, t0),
         "hold, a fresh touch after a lapse: counts again");
  std::printf(failures ? "%d FAILED\n" : "ALL PASS\n", failures);
  return failures ? 1 : 0;
}
