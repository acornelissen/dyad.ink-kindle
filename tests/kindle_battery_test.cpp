// Host test for the bare system's battery rules (KindleBattery.h): the
// critical rule (Amazon's numbers: capacity < 4 or voltage <= 3460 mV, unless
// a charger is connected and charging; unreadable and implausible values
// never count), the two-reading debounce (5 s apart; one bad reading never
// acts), the low warning latch (once below 10 %, re-armed by the charger or
// 13 %), strict parsing of the sysfs numbers and the test path check.
//   g++ -std=c++17 -Isrc tests/kindle_battery_test.cpp -o /tmp/kba && /tmp/kba
#include "KindleBattery.h"

#include <cstdio>
#include <string>

using namespace kindle_battery;

static int failures = 0;
static void expect(bool ok, const std::string& what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok) ++failures;
}

static bool num(const std::string& s, int* out = nullptr) {
  int v = -1;
  const bool ok = parseNumber(s.data(), s.size(), v);
  if (ok && out) *out = v;
  return ok;
}

int main() {
  // --- parsing ---
  int v = 0;
  expect(num("3785\n", &v) && v == 3785, "voltage with newline");
  expect(num("85", &v) && v == 85, "capacity without newline");
  expect(num("0\n", &v) && v == 0, "zero");
  expect(!num(""), "empty: unreadable");
  expect(!num("\n"), "newline only: unreadable");
  expect(!num("85%\n"), "percent sign: unreadable");
  expect(!num("-5\n"), "negative: unreadable");
  expect(!num(" 85\n"), "leading space: unreadable");
  expect(!num("85\n\n"), "two newlines: unreadable");
  expect(!num("12345678"), "eight digits: unreadable");
  expect(num("9999999", &v) && v == 9999999, "seven digits read");
  expect(!num("3a\n"), "letters: unreadable");
  expect(parseFlag("1\n", 2) == 1 && parseFlag("0", 1) == 0, "flags 0 and 1");
  expect(parseFlag("2\n", 2) == -1 && parseFlag("on", 2) == -1 && parseFlag("", 0) == -1,
         "other flags unknown");
  expect(!parseNumber(nullptr, 3, v), "null text");

  // --- critical ---
  expect(!critical(true, 50, true, 3800, false, false), "50 %, 3800 mV: fine");
  expect(critical(true, 3, true, 3800, false, false), "3 %: critical");
  expect(!critical(true, 4, true, 3800, false, false), "4 %: not critical (below 4 only)");
  expect(critical(true, 0, false, 0, false, false), "0 %, voltage unknown: critical");
  expect(critical(true, 30, true, 3460, false, false), "3460 mV: critical (at or below)");
  expect(!critical(true, 30, true, 3461, false, false), "3461 mV: fine");
  expect(critical(true, 30, true, 3400, false, false), "3400 mV with 30 %: critical");
  expect(!critical(true, 2, true, 3300, true, true), "charger online and charging: never");
  expect(critical(true, 2, true, 3800, true, false), "online but not charging: critical");
  expect(critical(true, 2, true, 3800, false, true), "charging flag without online: critical");
  expect(!critical(false, 0, false, 0, false, false), "nothing readable: never");
  expect(!critical(false, 2, true, 3800, false, false), "unknown capacity is not used");
  expect(!critical(true, 50, false, 3000, false, false), "unknown voltage is not used");
  expect(!critical(true, 101, true, 3800, false, false), "capacity 101: implausible");
  expect(!critical(true, -1, true, 3800, false, false), "capacity -1: implausible");
  expect(!critical(true, 50, true, 1999, false, false), "1999 mV: implausible, not critical");
  expect(critical(true, 50, true, 2000, false, false), "2000 mV: plausible and critical");
  expect(!critical(true, 50, true, 5001, false, false), "5001 mV: implausible");
  expect(!critical(true, 50, true, 3785000, false, false), "microvolts: implausible");
  expect(critical(true, 101, true, 3400, false, false),
         "implausible capacity, low voltage: critical by voltage");

  // --- debounce ---
  {
    Debounce d;
    expect(!d.sample(true, 1000), "first critical reading: no action");
    expect(d.pending(), "first critical reading: pending");
    expect(!d.sample(true, 4999), "second after 3.999 s: too soon");
    expect(d.sample(true, 6000), "second after 5 s: act");
  }
  {
    Debounce d;
    d.sample(true, 0);
    expect(!d.sample(false, 5000), "critical then normal: no action");
    expect(!d.pending(), "normal reading resets");
    expect(!d.sample(true, 10000), "critical again starts over");
    expect(!d.sample(false, 15000), "and normal again resets");
    expect(!d.sample(true, 40000), "one more lone critical: no action");
    expect(d.sample(true, 70000), "two in a row 30 s apart: act");
  }
  {
    Debounce d;
    expect(!d.sample(false, 0) && !d.sample(false, 99999), "never critical: never acts");
    d.sample(true, 100);
    expect(!d.sample(true, 200), "soon re-read does not act");
    expect(d.sample(true, 5100), "measured from the first reading");
  }

  // --- low and the warning latch ---
  expect(low(true, 10, false) && !low(true, 11, false), "low at or below 10 %");
  expect(!low(true, 5, true), "online: not low");
  expect(!low(false, 5, false), "unknown: not low");
  {
    LowLatch l;
    expect(!l.sample(true, 50, false), "50 %: no warning");
    expect(l.sample(true, 10, false), "10 %: warn");
    expect(!l.sample(true, 9, false), "9 %: warned already");
    expect(!l.sample(true, 12, false) && !l.sample(true, 8, false), "12 % does not re-arm");
    expect(!l.sample(true, 13, false), "13 %: re-armed, no warning");
    expect(l.sample(true, 10, false), "down to 10 % again: warn again");
    expect(!l.sample(true, 9, true), "charger connected: no warning, re-armed");
    expect(l.armed(), "armed after the charger");
    expect(l.sample(true, 9, false), "charger gone at 9 %: warn");
    expect(!l.sample(false, 0, false), "unreadable: no warning");
    expect(!l.armed(), "unreadable does not re-arm");
  }
  {
    LowLatch l(false);
    expect(!l.sample(true, 5, false), "start disarmed (warned before the wake): quiet");
  }

  // --- test paths ---
  expect(testPathOk("/tmp/bat"), "absolute path accepted");
  expect(!testPathOk("tmp/bat") && !testPathOk("") && !testPathOk(nullptr), "relative/empty refused");
  expect(!testPathOk("/tmp/a\nb"), "control character refused");
  expect(!testPathOk(std::string("/" + std::string(5000, 'a')).c_str()), "too long refused");

  std::printf("%s\n", failures ? "FAILED" : "all passed");
  return failures ? 1 : 0;
}
