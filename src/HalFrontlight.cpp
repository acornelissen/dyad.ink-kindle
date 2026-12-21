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

#include "KindleLight.h"
#include "KindleScreen.h"
#include "KindleSystem.h"

namespace {
// Kindle, bare system (no powerd): the light's sysfs folders, white for
// brightness and amber for warmth (KindleLight.h). Off-device (CPK_FAKE_FB)
// nothing is written unless CPK_TEST_BACKLIGHT_ROOT names a folder to use in
// place of /sys/class/backlight/ (tests; CPK_FAKE_DEVICE="Oasis 3" picks the
// Oasis 3 layout there).
std::string backlightRoot() {
  if (const char* r = std::getenv("CPK_TEST_BACKLIGHT_ROOT"); r && *r) {
    std::string root = r;
    if (root.back() != '/') root += '/';
    return root;
  }
  return kindle_light::kRoot;
}

bool sysfsWritable() {
  return !std::getenv("CPK_FAKE_FB") || std::getenv("CPK_TEST_BACKLIGHT_ROOT");
}

const kindle_light::Layout& sysfsLayout() {
  static const kindle_light::Layout layout = [] {
    const std::string root = backlightRoot();
    kindle_light::Layout l = kindle_light::chooseLayout(
        std::getenv("CPK_LIGHT_SYSFS"), std::getenv("CPK_LIGHT_WARM_SYSFS"),
        kindle_screen::deviceName(), root);
    for (const auto& c : l.white)
      std::cerr << "[kindle] front light: white " << c.dir << " (max " << c.max << ")" << std::endl;
    for (const auto& c : l.warm)
      std::cerr << "[kindle] front light: amber " << c.dir << " (max " << c.max << ")" << std::endl;
    if (l.white.empty())
      std::cerr << "[kindle] front light: no usable folder in " << root << std::endl;
    for (const auto& c : l.zero) {
      const bool ok = kindle_light::writeLevel(c, 0);
      std::cerr << "[kindle] front light: " << c.dir << (ok ? " set to 0 (not used)" : ": cannot write")
                << std::endl;
    }
    return l;
  }();
  return layout;
}

bool sysfsHasWarm() { return kindle_system::bare() && sysfsWritable() && !sysfsLayout().warm.empty(); }

void writeChannels(const std::vector<kindle_light::Channel>& channels, long (*level)(int, int, long),
                   int brightness, int warmth) {
  for (const auto& c : channels)
    if (!kindle_light::writeLevel(c, level(brightness, warmth, c.max)))
      std::cerr << "[kindle] cannot write " << c.dir << "/brightness" << std::endl;
}

// Brightness and warmth together decide both channels (a cross-fade), so
// both are written when either changes. No amber channel: warmth is ignored.
void applySysfsFrontlight(bool on, uint8_t percent, uint8_t warmPercent) {
  if (!sysfsWritable())
    return;
  static int lastBright = -1, lastWarm = -1;
  const kindle_light::Layout& layout = sysfsLayout();
  const int bright = on ? percent : 0;
  const int warm = on && !layout.warm.empty() ? warmPercent : 0;
  if (bright == lastBright && warm == lastWarm)
    return;
  writeChannels(layout.white, kindle_light::whiteMixLevel, bright, warm);
  writeChannels(layout.warm, kindle_light::amberMixLevel, bright, warm);
  if (std::getenv("CPK_DEBUG_TOUCH"))
    std::cerr << "[kindle] front light: brightness " << bright << "%, warmth " << warm << "%" << std::endl;
  lastBright = bright;
  lastWarm = warm;
}

// Kindle: powerd owns the frontlight. Its flIntensity range is
// 0..flMaxIntensity (24 on the PW3 and Scribe), passed by the launcher as
// CPK_KINDLE_LIGHT_MAX. Runs lipc-set-prop in the background so a slider drag never
// stalls the UI; skipped under CPK_FAKE_FB (PC test runs).
void applyKindleFrontlight(bool on, uint8_t percent, uint8_t warmPercent) {
  if (kindle_system::bare()) {
    applySysfsFrontlight(on, percent, warmPercent);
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
  applyKindleFrontlight(lit, lastBrightness, lastWarmth);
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
    const bool found = glob((backlightRoot() + "*").c_str(), 0, nullptr, &g) == 0 && g.gl_pathc > 0;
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
  // The Paperwhite 3 light has no colour temperature control. Kindle, bare
  // system: an amber channel (Oasis 3) gives the warmth slider.
  if (sysfsHasWarm())
    return present();
  return BoardConfig::isX4Pro() ||
         ((BoardConfig::isEegoA4() || BoardConfig::isPicco()) && present());
}

void HalFrontlight::setBrightness(uint8_t percent) {
  lastBrightness = std::min<uint8_t>(percent, 100);
  if (lit)
    applyKindleFrontlight(lit, lastBrightness, lastWarmth);
}

void HalFrontlight::setWarmth(uint8_t warmPercent) {
  if (!hasColorTemperature())
    return;
  lastWarmth = std::min<uint8_t>(warmPercent, 100);
  if (lit)
    applyKindleFrontlight(lit, lastBrightness, lastWarmth);
}

void HalFrontlight::setOn(bool on) {
  lit = present() && on;
  applyKindleFrontlight(lit, lastBrightness, lastWarmth);
}

uint8_t HalFrontlight::brightness() const { return lastBrightness; }

uint8_t HalFrontlight::warmth() const { return lastWarmth; }

bool HalFrontlight::isOn() const { return lit; }
