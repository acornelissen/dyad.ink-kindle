#pragma once
// Kindle, bare system (no powerd): the front light through sysfs backlight
// folders. Brightness sets how much light, warmth how it is shared between
// the white and the amber LEDs (a cross-fade: 0 = all white, 100 = all
// amber). Light off writes 0 to both.
//
// Oasis 3 (FBInk "Oasis 3"), measured on one unit: max77796-bl (0..4095) is
// the white light, even at every level from 1 up; lm3697-bl1 (0..2047) is the
// amber light, whose chip maps its level to light exponentially (256 shows
// only in the dark, 1024 is faint in daylight); lm3697-bl0 lights nothing,
// alone or with bl1, and is set to 0 once.
// Other models: the first backlight folder, white only.
//
// CPK_LIGHT_SYSFS (white) and CPK_LIGHT_WARM_SYSFS (amber) override the
// folders: ':'-separated lists, each folder set to the same level. A folder
// is used only if it is /sys/class/backlight/<name> (one plain name, no
// "..") and has `brightness` and `max_brightness`; only `brightness` is ever
// written, never created.

#include <fcntl.h>
#include <glob.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace kindle_light {

constexpr const char* kRoot = "/sys/class/backlight/";
// The lowest amber level used. Measured on one Oasis 3 unit (lm3697-bl1, max
// 2047): 64 and below show nothing, 256 shows in the dark but was reported
// uneven, 1024 and up are even.
constexpr long kAmberFloor = 512;
// Brightness spans this many doublings of light from 1% to 100% (4095:1).
constexpr double kOctaves = 12.0;
// The amber chip's level range covers about this many doublings.
constexpr double kAmberOctaves = 11.0;

// Level for brightness `percent` alone: 0 = off; 1..100% on an exponential
// curve from 1 to max (each 1% step the same ratio, about 8.8% on 4095), as
// the eye sees a ratio, not a difference. Out-of-range input is clamped.
inline long whiteLevel(int percent, long max) {
  if (percent <= 0 || max <= 0) return 0;
  if (percent >= 100) return max;
  const long level = std::lround(std::pow(static_cast<double>(max), (percent - 1) / 99.0));
  return std::clamp(level, 1L, max);
}

// White level for `brightness` with `warmth` percent of the light moved to
// amber: the brightness level times the white share. Warmth 100 = white off.
// The white driver is linear, so the share is applied to the level.
inline long whiteMixLevel(int brightness, int warmth, long max) {
  const long base = whiteLevel(brightness, max);
  if (base == 0 || warmth >= 100) return 0;
  if (warmth <= 0) return base;
  return std::clamp(std::lround(base * (100 - warmth) / 100.0), 1L, max);
}

// Amber level for the same mix: 0 at warmth 0 or light off. The amber share
// of the light is (brightness as a fraction of full) x warmth; the chip is
// exponential, so each halving of that share is max / kAmberOctaves levels
// down from max. Never below kAmberFloor (or max, if lower).
inline long amberMixLevel(int brightness, int warmth, long max) {
  if (brightness <= 0 || warmth <= 0 || max <= 0) return 0;
  const int b = std::min(brightness, 100), w = std::min(warmth, 100);
  const double halvings = kOctaves * (100 - b) / 99.0 - std::log2(w / 100.0);
  const long level = std::lround(max - halvings * max / kAmberOctaves);
  return std::clamp(level, std::min(kAmberFloor, max), max);
}

struct Channel {
  std::string dir;
  long max = 0;
};

// Why `dir` may not be used, or nullptr. `root` ends in '/' (tests use their
// own). On success `out` has the folder and its max_brightness.
inline const char* openChannel(const std::string& dir, const std::string& root, Channel& out) {
  if (dir.size() <= root.size() || dir.compare(0, root.size(), root) != 0)
    return "not a folder in /sys/class/backlight";
  const std::string name = dir.substr(root.size());
  if (name.find('/') != std::string::npos || name.find("..") != std::string::npos ||
      name == ".")
    return "not a plain folder name";
  for (char c : name)
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.')
      return "not a plain folder name";
  struct stat st{};
  if (stat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) return "not a folder";
  if (stat((dir + "/brightness").c_str(), &st) != 0 || !S_ISREG(st.st_mode))
    return "no brightness file";
  long max = 0;
  FILE* f = std::fopen((dir + "/max_brightness").c_str(), "r");
  if (!f) return "no max_brightness file";
  if (std::fscanf(f, "%ld", &max) != 1) max = 0;
  std::fclose(f);
  if (max <= 0 || max > 1000000) return "max_brightness not a positive number";
  out.dir = dir;
  out.max = max;
  return nullptr;
}

// Writes `level` to the channel's brightness file (never created, no symlink).
inline bool writeLevel(const Channel& c, long level) {
  const int f = open((c.dir + "/brightness").c_str(), O_WRONLY | O_TRUNC | O_NOFOLLOW | O_CLOEXEC);
  if (f < 0) return false;
  char text[24];
  const int n = std::snprintf(text, sizeof(text), "%ld", std::clamp(level, 0L, c.max));
  const bool ok = write(f, text, n) == n;
  return close(f) == 0 && ok;
}

// Which folders get which level.
struct Layout {
  std::vector<Channel> white;
  std::vector<Channel> warm;
  std::vector<Channel> zero;  // set to 0 once (Oasis 3: lm3697-bl0)
};

// Channels from a ':'-separated list; refused folders are logged and left
// out. If none is left, chooseLayout falls back to the default.
inline std::vector<Channel> channelsFrom(const char* list, const std::string& root,
                                         const char* what) {
  std::vector<Channel> out;
  const std::string s(list);
  size_t start = 0;
  while (start < s.size()) {
    const size_t end = std::min(s.find(':', start), s.size());
    if (end > start) {
      Channel c;
      const std::string dir = s.substr(start, end - start);
      if (const char* why = openChannel(dir, root, c))
        std::fprintf(stderr, "[kindle] front light: %s folder refused (%s)\n", what, why);
      else
        out.push_back(c);
    }
    start = end + 1;
  }
  return out;
}

// The layout for this Kindle. `whiteList`/`warmList`: CPK_LIGHT_SYSFS and
// CPK_LIGHT_WARM_SYSFS (nullptr or empty = default). `device`: FBInk's name.
inline Layout chooseLayout(const char* whiteList, const char* warmList, const std::string& device,
                           const std::string& root) {
  Layout l;
  const bool oasis3 = device == "Oasis 3";
  Channel c;
  if (whiteList && *whiteList) l.white = channelsFrom(whiteList, root, "CPK_LIGHT_SYSFS");
  if (warmList && *warmList) l.warm = channelsFrom(warmList, root, "CPK_LIGHT_WARM_SYSFS");
  if (l.white.empty()) {
    if (oasis3 && !openChannel(root + "max77796-bl", root, c)) {
      l.white.push_back(c);
    } else {
      glob_t g{};
      if (glob((root + "*").c_str(), 0, nullptr, &g) == 0 && g.gl_pathc > 0 &&
          !openChannel(g.gl_pathv[0], root, c))
        l.white.push_back(c);
      globfree(&g);
    }
  }
  if (l.warm.empty() && oasis3 &&
      !openChannel(root + "lm3697-bl1", root, c))
    l.warm.push_back(c);
  if (oasis3 && !openChannel(root + "lm3697-bl0", root, c)) {
    bool used = false;
    for (const auto* list : {&l.white, &l.warm})
      for (const Channel& u : *list) used = used || u.dir == c.dir;
    if (!used) l.zero.push_back(c);
  }
  return l;
}

}  // namespace kindle_light
