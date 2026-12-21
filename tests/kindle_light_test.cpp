// Host test for the bare system's front light (KindleLight.h): the white and
// amber curves, which folders are chosen and refused, and what is written,
// against fake backlight folders (the Oasis 3's, as measured) in a temporary
// folder ($TMPDIR, else /tmp). Linux or macOS.
//   g++ -std=c++17 -Isrc tests/kindle_light_test.cpp -o /tmp/klt && /tmp/klt
#include "KindleLight.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace kindle_light;

static int failures = 0;
static void expect(bool ok, const std::string& what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok) ++failures;
}

static void writeText(const std::string& path, const std::string& text) {
  FILE* f = std::fopen(path.c_str(), "w");
  if (f) {
    std::fputs(text.c_str(), f);
    std::fclose(f);
  }
}

static std::string readText(const std::string& path) {
  char buf[64] = "";
  if (FILE* f = std::fopen(path.c_str(), "r")) {
    if (!std::fgets(buf, sizeof(buf), f)) buf[0] = 0;
    std::fclose(f);
  }
  return buf;
}

// A backlight folder: brightness (starting at `start`) and max_brightness.
static void makeLight(const std::string& dir, long max, const char* start = "77") {
  mkdir(dir.c_str(), 0755);
  writeText(dir + "/max_brightness", std::to_string(max) + "\n");
  writeText(dir + "/brightness", start);
}

// What a light setting writes: the same steps as HalFrontlight.cpp.
static void apply(const Layout& l, bool on, int brightness, int warmth) {
  const int b = on ? brightness : 0, w = on && !l.warm.empty() ? warmth : 0;
  for (const Channel& c : l.white) writeLevel(c, whiteMixLevel(b, w, c.max));
  for (const Channel& c : l.warm) writeLevel(c, amberMixLevel(b, w, c.max));
}

int main() {
  // Curves.
  expect(whiteLevel(0, 4095) == 0, "white 0% = off");
  expect(whiteLevel(1, 4095) == 1, "white 1% = 1, the lowest step");
  expect(whiteLevel(100, 4095) == 4095, "white 100% = max");
  expect(whiteLevel(-5, 4095) == 0 && whiteLevel(250, 4095) == 4095, "white clamps out-of-range input");
  bool rising = true;
  for (int p = 2; p <= 100; ++p) rising = rising && whiteLevel(p, 4095) >= whiteLevel(p - 1, 4095);
  expect(rising, "white never falls as brightness rises");
  // Exponential: every 1/3 of the range is the same ratio (16x on 4095).
  const long w34 = whiteLevel(34, 4095), w67 = whiteLevel(67, 4095);
  std::printf("white levels: 10%%=%ld 25%%=%ld 34%%=%ld 50%%=%ld 67%%=%ld 75%%=%ld 90%%=%ld\n",
              whiteLevel(10, 4095), whiteLevel(25, 4095), w34, whiteLevel(50, 4095), w67,
              whiteLevel(75, 4095), whiteLevel(90, 4095));
  expect(w34 == 16 && w67 == 256, "white is exponential (34% = 16, 67% = 256)");
  // Warmth is a cross-fade: it moves a share of the light from white to amber.
  expect(whiteMixLevel(100, 0, 4095) == 4095 && amberMixLevel(100, 0, 2047) == 0,
         "warmth 0: all white, amber off");
  expect(whiteMixLevel(100, 100, 4095) == 0 && amberMixLevel(100, 100, 2047) == 2047,
         "warmth 100: white off, amber at max");
  expect(whiteMixLevel(100, 50, 4095) == 2048, "warmth 50: white at half its level");
  expect(amberMixLevel(100, 50, 2047) == 1861, "warmth 50: amber one halving (max/11 levels) below max");
  expect(whiteMixLevel(0, 50, 4095) == 0 && amberMixLevel(0, 50, 2047) == 0, "brightness 0: both off");
  expect(whiteMixLevel(1, 50, 4095) == 1, "white stays on at the lowest brightness while warmth < 100");
  expect(amberMixLevel(1, 1, 2047) == kAmberFloor && kAmberFloor == 512, "amber never below its floor, 512");
  expect(whiteMixLevel(100, -3, 4095) == 4095 && whiteMixLevel(100, 250, 4095) == 0 &&
             amberMixLevel(250, 250, 2047) == 2047 && amberMixLevel(100, -3, 2047) == 0,
         "mix clamps out-of-range input");
  bool whiteFalls = true, amberRises = true, amberWithBright = true, inRange = true;
  for (int b2 = 1; b2 <= 100; ++b2)
    for (int w = 1; w <= 100; ++w) {
      whiteFalls = whiteFalls && whiteMixLevel(b2, w, 4095) <= whiteMixLevel(b2, w - 1, 4095);
      if (w > 1) amberRises = amberRises && amberMixLevel(b2, w, 2047) >= amberMixLevel(b2, w - 1, 2047);
      if (b2 > 1) amberWithBright = amberWithBright && amberMixLevel(b2, w, 2047) >= amberMixLevel(b2 - 1, w, 2047);
      const long a = amberMixLevel(b2, w, 2047);
      inRange = inRange && a >= kAmberFloor && a <= 2047;
    }
  expect(whiteFalls, "white never rises as warmth rises");
  expect(amberRises, "amber never falls as warmth rises");
  expect(amberWithBright, "amber never falls as brightness rises");
  expect(inRange, "every lit amber level is between the floor and max");
  std::printf("amber at brightness 100: warmth 10%%=%ld 25%%=%ld 50%%=%ld 75%%=%ld; at brightness 50, warmth 50%%=%ld\n",
              amberMixLevel(100, 10, 2047), amberMixLevel(100, 25, 2047), amberMixLevel(100, 50, 2047),
              amberMixLevel(100, 75, 2047), amberMixLevel(50, 50, 2047));
  expect(amberMixLevel(50, 50, 100) == 100 && amberMixLevel(1, 1, 100) == 100,
         "amber on a channel whose max is below the floor: max");
  expect(whiteMixLevel(50, 50, 0) == 0 && amberMixLevel(50, 50, 0) == 0, "no max: 0");

  // Fake /sys/class/backlight with the Oasis 3's folders.
  const char* tmp = std::getenv("TMPDIR");
  std::string tmpl = std::string(tmp && *tmp ? tmp : "/tmp") + "/klt-XXXXXX";
  const char* made = mkdtemp(&tmpl[0]);
  if (!made) {
    std::puts("FAIL: no temporary folder");
    return 2;
  }
  const std::string root = std::string(made) + "/";
  makeLight(root + "lm3697-bl0", 2047);
  makeLight(root + "lm3697-bl1", 2047);
  makeLight(root + "max77796-bl", 4095);
  mkdir((root + "no-max").c_str(), 0755);
  writeText(root + "no-max/brightness", "0");
  writeText(root + "plain-file", "0");
  makeLight(root + "zero-max", 0);
  mkdir((root + "no-brightness").c_str(), 0755);
  writeText(root + "no-brightness/max_brightness", "100");
  // A folder outside the root, reachable with "..".
  const std::string outside = std::string(made) + "-outside";
  makeLight(outside, 100);

  // Refused folders.
  Channel c;
  auto why = [&](const std::string& dir) {
    const char* w = openChannel(dir, root, c);
    return std::string(w ? w : "");
  };
  expect(why(root + "max77796-bl").empty(), "a real backlight folder: accepted");
  expect(c.max == 4095, "its max_brightness is read");
  expect(!why(outside).empty(), "folder outside the backlight root: refused");
  expect(!why(root + "../" + outside.substr(outside.rfind('/') + 1)).empty(), "'..' path: refused");
  expect(!why(root + "..").empty(), "'..' itself: refused");
  expect(!why(root + ".").empty(), "'.': refused");
  expect(!why(root).empty(), "the root itself: refused");
  expect(!why(root + "max77796-bl/").empty(), "trailing '/': refused");
  expect(!why(root + "lm3697-bl0/../lm3697-bl1").empty(), "nested path: refused");
  expect(!why("max77796-bl").empty(), "relative path: refused");
  expect(!why(root + "missing").empty(), "missing folder: refused");
  expect(!why(root + "plain-file").empty(), "a file, not a folder: refused");
  expect(!why(root + "no-max").empty(), "no max_brightness: refused");
  expect(!why(root + "no-brightness").empty(), "no brightness file: refused");
  expect(!why(root + "zero-max").empty(), "max_brightness 0: refused");
  expect(!why(root + "a b").empty() && !why(root + "x;y").empty(), "odd characters: refused");
  // writeLevel never creates a file and clamps to max.
  Channel ghost{root + "no-brightness", 100};
  expect(!writeLevel(ghost, 5) && access((root + "no-brightness/brightness").c_str(), F_OK) != 0,
         "writeLevel does not create a missing brightness file");
  Channel bl0{root + "lm3697-bl0", 2047};
  expect(writeLevel(bl0, 99999) && readText(root + "lm3697-bl0/brightness") == "2047",
         "writeLevel clamps to max");
  writeText(root + "lm3697-bl0/brightness", "77");

  // Oasis 3 defaults: white max77796-bl, amber lm3697-bl1, bl0 set to 0.
  Layout l = chooseLayout(nullptr, nullptr, "Oasis 3", root);
  expect(l.white.size() == 1 && l.white[0].dir == root + "max77796-bl", "Oasis 3: white = max77796-bl");
  expect(l.warm.size() == 1 && l.warm[0].dir == root + "lm3697-bl1", "Oasis 3: amber = lm3697-bl1");
  expect(l.zero.size() == 1 && l.zero[0].dir == root + "lm3697-bl0", "Oasis 3: lm3697-bl0 zeroed");
  auto levels = [&] {
    return readText(root + "max77796-bl/brightness") + "/" + readText(root + "lm3697-bl1/brightness");
  };
  apply(l, false, 60, 40);
  expect(levels() == "0/0", "light off: both 0");
  apply(l, true, 100, 0);
  expect(levels() == "4095/0", "white only (warmth 0)");
  apply(l, true, 0, 100);
  expect(levels() == "0/0", "brightness 0: both 0 whatever the warmth");
  apply(l, true, 100, 100);
  expect(levels() == "0/2047", "amber only (warmth 100)");
  apply(l, true, 100, 50);
  expect(levels() == "2048/1861", "mix: brightness 100, warmth 50");
  apply(l, false, 1, 100);
  expect(levels() == "0/0", "light off again: both 0");
  expect(readText(root + "lm3697-bl0/brightness") == "77", "bl0 untouched by settings");

  // Overrides: CPK_LIGHT_SYSFS for white, CPK_LIGHT_WARM_SYSFS for amber.
  l = chooseLayout((root + "lm3697-bl0:" + root + "max77796-bl").c_str(),
                   (root + "lm3697-bl1").c_str(), "Oasis 3", root);
  expect(l.white.size() == 2 && l.zero.empty(), "override: two white folders, bl0 not zeroed when used");
  l = chooseLayout((root + "../x:" + outside).c_str(), "/etc", "Oasis 3", root);
  expect(l.white.size() == 1 && l.white[0].dir == root + "max77796-bl" && l.warm.size() == 1 &&
             l.warm[0].dir == root + "lm3697-bl1",
         "override with only refused folders: the defaults");
  // Another model: the first folder, white only, nothing zeroed.
  l = chooseLayout(nullptr, nullptr, "PaperWhite 3", root);
  expect(l.white.size() == 1 && l.white[0].dir == root + "lm3697-bl0" && l.warm.empty() &&
             l.zero.empty(),
         "other model: first folder, no amber");
  l = chooseLayout(nullptr, (root + "lm3697-bl1").c_str(), "PaperWhite 3", root);
  expect(l.warm.size() == 1, "other model: CPK_LIGHT_WARM_SYSFS adds amber");

  std::system(("rm -rf '" + std::string(made) + "' '" + outside + "'").c_str());
  if (failures) {
    std::puts("FAILED");
    return 1;
  }
  std::puts("ALL PASS");
}
