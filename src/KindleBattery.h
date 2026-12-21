#pragma once
// Kindle, bare system: what to do about the battery when no Amazon power
// daemon is running. Pure logic, no I/O (KindleBatteryWatch.cpp reads the
// files and acts; tests/kindle_battery_test.cpp checks this header).
//
// Critical: the same rule as Amazon's own boot check on the Oasis 3. The
// battery is too low when capacity < 4 % or voltage <= 3460 mV, unless a
// charger is connected and charging. An unreadable or implausible value
// never makes it critical. One critical reading is not enough: power-off
// needs two in a row at least kConfirmGapMs apart (Debounce).
//
// Low: capacity known and <= kLowCapacity with no charger. The warning is
// shown once (LowLatch) and comes back only after the charger was connected
// or the level reached kRearmCapacity.

#include <cstddef>

namespace kindle_battery {

constexpr int kCriticalCapacity = 4;     // critical below this (%)
constexpr int kCriticalMv = 3460;        // critical at or below this (mV)
constexpr int kLowCapacity = 10;         // low at or below this (%)
constexpr int kRearmCapacity = 13;       // the low warning re-arms at or above this (%)
constexpr int kMinPlausibleMv = 2000;    // outside 2000..5000 mV = unreadable
constexpr int kMaxPlausibleMv = 5000;
constexpr long kConfirmGapMs = 5000;     // second critical reading at least this much later
constexpr long kPollMs = 30000;          // normal reading interval
constexpr size_t kMaxValueBytes = 15;    // a sysfs number with its newline; longer = unreadable
constexpr size_t kMaxDirPath = 4095;     // longer test folder path = refused

// One sysfs number: 1 to 7 digits, then at most one newline. Anything else
// (a sign, spaces, "85%", text) is unreadable.
inline bool parseNumber(const char* text, size_t n, int& out) {
  if (!text) return false;
  if (n > 0 && text[n - 1] == '\n') --n;
  if (n == 0 || n > 7) return false;
  int value = 0;
  for (size_t i = 0; i < n; ++i) {
    if (text[i] < '0' || text[i] > '9') return false;
    value = value * 10 + (text[i] - '0');
  }
  out = value;
  return true;
}

// "0" or "1" (one optional newline): 0 or 1; anything else -1.
inline int parseFlag(const char* text, size_t n) {
  int value = -1;
  if (!parseNumber(text, n, value) || value > 1) return -1;
  return value;
}

inline bool plausibleCapacity(int capacity) { return capacity >= 0 && capacity <= 100; }
inline bool plausibleMv(int mv) { return mv >= kMinPlausibleMv && mv <= kMaxPlausibleMv; }

// Too low to keep running (see the top of this file).
inline bool critical(bool capacityKnown, int capacity, bool mvKnown, int mv, bool online,
                     bool charging) {
  if (online && charging) return false;
  const bool lowCapacity = capacityKnown && plausibleCapacity(capacity) && capacity < kCriticalCapacity;
  const bool lowVoltage = mvKnown && plausibleMv(mv) && mv <= kCriticalMv;
  return lowCapacity || lowVoltage;
}

// Worth a warning: capacity known and at or below kLowCapacity, no charger.
inline bool low(bool capacityKnown, int capacity, bool online) {
  return !online && capacityKnown && plausibleCapacity(capacity) && capacity <= kLowCapacity;
}

// Two critical readings in a row, at least kConfirmGapMs apart, before acting.
// A critical reading taken sooner than that after the first neither confirms
// nor resets; any non-critical reading starts over.
class Debounce {
 public:
  // True when this reading confirms: power off now.
  bool sample(bool isCritical, long nowMs) {
    if (!isCritical) {
      pending_ = false;
      return false;
    }
    if (!pending_) {
      pending_ = true;
      firstMs_ = nowMs;
      return false;
    }
    return nowMs - firstMs_ >= kConfirmGapMs;
  }
  // One critical reading is waiting for its confirmation.
  bool pending() const { return pending_; }

 private:
  bool pending_ = false;
  long firstMs_ = 0;
};

// The low warning, once per drop: sample() is true when it should show now.
class LowLatch {
 public:
  explicit LowLatch(bool armed = true) : armed_(armed) {}
  bool sample(bool capacityKnown, int capacity, bool online) {
    if (online || (capacityKnown && plausibleCapacity(capacity) && capacity >= kRearmCapacity)) {
      armed_ = true;
      return false;
    }
    if (armed_ && low(capacityKnown, capacity, online)) {
      armed_ = false;
      return true;
    }
    return false;
  }
  bool armed() const { return armed_; }

 private:
  bool armed_;
};

// A test folder (CPK_TEST_BATTERY_DIR, CPK_TEST_CHARGER_DIR) or the test
// power-off file (CPK_TEST_POWEROFF): absolute, not too long, no control
// characters.
inline bool testPathOk(const char* path) {
  if (!path || path[0] != '/') return false;
  size_t n = 0;
  for (; path[n]; ++n) {
    const unsigned char c = static_cast<unsigned char>(path[n]);
    if (c < 0x20 || c == 0x7f) return false;
    if (n >= kMaxDirPath) return false;
  }
  return true;
}

}  // namespace kindle_battery
