#pragma once
// Once-a-minute power log for the Kindle (see KindlePowerLog.cpp).

void kindlePowerLogFrame();               // once per main-loop pass
void kindlePowerLogTick();                // from HalGPIO::update(); logs when due
void kindlePowerLogNote(const char* what);  // one line now (e.g. before sleep)

#include <glob.h>

#include <cstdio>
#include <string>

namespace kindle_power_log {

// The light field. One backlight folder under `root` (which ends in '/'):
// its level, as before. Several (Oasis 3: white max77796-bl, amber
// lm3697-bl1, unused lm3697-bl0): every folder that is lit, by name, so the
// line no longer reads the first folder only; "0" when none is lit. "-1"
// when nothing can be read.
inline std::string lightText(const std::string& root) {
  glob_t g{};
  std::string lit;
  size_t read = 0;
  long only = 0;
  if (glob((root + "*/brightness").c_str(), 0, nullptr, &g) == 0) {
    for (size_t i = 0; i < g.gl_pathc; ++i) {
      FILE* f = std::fopen(g.gl_pathv[i], "r");
      if (!f) continue;
      long v = 0;
      const bool ok = std::fscanf(f, "%ld", &v) == 1;
      std::fclose(f);
      if (!ok) continue;
      ++read;
      only = v;
      if (v == 0) continue;
      std::string name(g.gl_pathv[i] + root.size());
      name.erase(name.find('/'));
      if (!lit.empty()) lit += ", ";
      lit += name + " " + std::to_string(v);
    }
  }
  globfree(&g);
  if (read == 0) return "-1";
  if (read == 1) return std::to_string(only);
  return lit.empty() ? "0" : lit;
}

// The wifi field. On a bare system CrossPoint does not manage the radio
// (its state always reads "on"); there the driver's interface tells: no
// wlan0, no radio.
inline const char* wifiText(bool bare, bool radioOn, bool wlanPresent, bool hasAddress) {
  if (bare ? !wlanPresent : !radioOn) return "off";
  return hasAddress ? "on" : "on, no address";
}

}  // namespace kindle_power_log
