#include "HalFrontlight.h"

#include <BoardConfig.h>

#include <glob.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "KindleSystem.h"

namespace {
// Kindle, bare system (no powerd): write the light's sysfs brightness
// directly. CPK_LIGHT_SYSFS lists backlight folders, separated by ':', that
// all get the same share of their max_brightness (e.g. both channels of the
// Oasis 3's lm3697); unset, the first /sys/class/backlight entry.
struct SysfsLight {
  std::string brightness;
  long max = 0;
};

std::vector<SysfsLight> sysfsLights() {
  std::vector<std::string> dirs;
  if (const char* list = std::getenv("CPK_LIGHT_SYSFS"); list && *list) {
    std::string s(list);
    size_t start = 0;
    while (start < s.size()) {
      const size_t end = std::min(s.find(':', start), s.size());
      if (end > start) dirs.push_back(s.substr(start, end - start));
      start = end + 1;
    }
  } else {
    glob_t g{};
    if (glob("/sys/class/backlight/*", 0, nullptr, &g) == 0 && g.gl_pathc > 0)
      dirs.push_back(g.gl_pathv[0]);
    globfree(&g);
  }
  std::vector<SysfsLight> out;
  for (const std::string& dir : dirs) {
    SysfsLight light{dir + "/brightness", 0};
    if (FILE* f = std::fopen((dir + "/max_brightness").c_str(), "r")) {
      if (std::fscanf(f, "%ld", &light.max) != 1) light.max = 0;
      std::fclose(f);
    }
    std::cerr << "[kindle] front light: " << dir << " (max " << light.max << ")" << std::endl;
    if (light.max > 0) out.push_back(light);
  }
  return out;
}

void applySysfsFrontlight(bool on, uint8_t percent) {
  if (std::getenv("CPK_FAKE_FB"))
    return;
  static const std::vector<SysfsLight> lights = sysfsLights();
  static int lastPercent = -1;
  const int wanted = on ? percent : 0;
  if (wanted == lastPercent)
    return;
  lastPercent = wanted;
  for (const SysfsLight& light : lights) {
    const long level = on ? std::max(1L, (percent * light.max + 50) / 100) : 0;
    bool ok = false;
    if (FILE* f = std::fopen(light.brightness.c_str(), "w")) {
      ok = std::fprintf(f, "%ld", level) > 0;
      ok = std::fclose(f) == 0 && ok;
    }
    if (!ok)
      std::cerr << "[kindle] cannot write " << light.brightness << std::endl;
  }
}

// Kindle: powerd owns the frontlight. Its flIntensity range is
// 0..flMaxIntensity (24 on the PW3 and Scribe), passed by the launcher as
// CPK_KINDLE_LIGHT_MAX. Runs lipc-set-prop in the background so a slider drag never
// stalls the UI; skipped under CPK_FAKE_FB (PC test runs).
void applyKindleFrontlight(bool on, uint8_t percent) {
  if (kindle_system::bare()) {
    applySysfsFrontlight(on, percent);
    return;
  }
  static int lastLevel = -1;
  static const int maxLevel = [] {
    const char* m = std::getenv("CPK_KINDLE_LIGHT_MAX");
    const long v = m ? std::strtol(m, nullptr, 10) : 0;
    return v > 0 && v <= 1000 ? static_cast<int>(v) : 24;
  }();
  const int level = on ? std::max(1, (percent * maxLevel + 50) / 100) : 0;
  if (level == lastLevel || std::getenv("CPK_FAKE_FB"))
    return;
  lastLevel = level;
  char cmd[96];
  std::snprintf(cmd, sizeof(cmd),
                "lipc-set-prop com.lab126.powerd flIntensity %d >/dev/null 2>&1 &",
                level);
  if (std::system(cmd) != 0)
    std::cerr << "[kindle] frontlight command failed" << std::endl;
}
}  // namespace

HalFrontlight &HalFrontlight::getInstance() {
  static HalFrontlight instance;
  return instance;
}

void HalFrontlight::begin(uint8_t brightness, uint8_t warmth, bool on) {
  if (!present())
    return;
  lastBrightness = std::min<uint8_t>(brightness, 100);
  lastWarmth = hasColorTemperature() ? std::min<uint8_t>(warmth, 100) : 0;
  lit = on;
  applyKindleFrontlight(lit, lastBrightness);
  std::cerr << "[kindle] Frontlight: " << (lit ? "on" : "off")
            << ", brightness=" << static_cast<unsigned>(lastBrightness)
            << "%, warmth=" << static_cast<unsigned>(lastWarmth) << "%"
            << std::endl;
}

bool HalFrontlight::present() const {
  // Kindle: some models have no front light (Kindle 8th gen); powerd then has
  // no flIntensity and there is no /sys/class/backlight entry. Off-device
  // (CPK_FAKE_FB) keep the light so its UI stays testable.
  static const bool kindleHasLight = [] {
    // The launcher sets this when powerd reports no light (issue #9): a
    // /sys/class/backlight entry alone is not proof of one.
    if (const char* v = std::getenv("CPK_KINDLE_NO_LIGHT"); v && std::strcmp(v, "1") == 0) {
      std::cerr << "[kindle] no front light on this Kindle (powerd)" << std::endl;
      return false;
    }
    if (std::getenv("CPK_FAKE_FB")) return true;
    glob_t g{};
    const bool found = glob("/sys/class/backlight/*", 0, nullptr, &g) == 0 && g.gl_pathc > 0;
    globfree(&g);
    if (!found) std::cerr << "[kindle] no front light on this Kindle" << std::endl;
    return found;
  }();
  if (!kindleHasLight)
    return false;
#if !defined(SIMULATOR_EEGO_NO_FRONTLIGHT)
  if (BoardConfig::hasI2cFrontlight())
    return true;
#endif
  return BoardConfig::hasPwmFrontlight();
}

bool HalFrontlight::hasColorTemperature() const {
  // The Paperwhite 3 light has no colour temperature control.
  return BoardConfig::isX4Pro() ||
         ((BoardConfig::isEegoA4() || BoardConfig::isPicco()) && present());
}

void HalFrontlight::setBrightness(uint8_t percent) {
  lastBrightness = std::min<uint8_t>(percent, 100);
  if (lit)
    applyKindleFrontlight(lit, lastBrightness);
}

void HalFrontlight::setWarmth(uint8_t warmPercent) {
  if (hasColorTemperature())
    lastWarmth = std::min<uint8_t>(warmPercent, 100);
}

void HalFrontlight::setOn(bool on) {
  lit = present() && on;
  applyKindleFrontlight(lit, lastBrightness);
}

uint8_t HalFrontlight::brightness() const { return lastBrightness; }

uint8_t HalFrontlight::warmth() const { return lastWarmth; }

bool HalFrontlight::isOn() const { return lit; }
