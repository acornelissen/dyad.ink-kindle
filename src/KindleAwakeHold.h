// Kindle: when a screen's "keep awake" hold still counts.
//
// The firmware keeps the reader awake for as long as some screens are open
// (Activity::preventAutoSleep): File transfer and Calibre while their server
// runs, Wi-Fi selection and the keyboard always. Left open, they held the
// Kindle awake until the battery ran out. Here a hold counts only while a
// touch, a key or a server request (each upload chunk and WebSocket frame
// is one, so a long upload counts for its whole length) came within
// kHoldWindowMs; after that the normal auto-sleep timer runs.
// main.cpp patch in tools/build.py; glue in KindleAwakeHold.cpp.
//   g++ -std=c++17 -Isrc tests/kindle_awake_test.cpp -o /tmp/kaw && /tmp/kaw
#pragma once

namespace kindle_awake {

constexpr long kHoldWindowMs = 10L * 60L * 1000L;

// `lastRequest` 0 = no server request yet.
inline bool holdCounts(bool hold, long now, long lastInput, long lastRequest, long window = kHoldWindowMs) {
  if (!hold) return false;
  if (now - lastInput < window) return true;
  return lastRequest != 0 && now - lastRequest < window;
}

}  // namespace kindle_awake
