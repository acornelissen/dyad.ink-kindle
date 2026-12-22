// Host test for the bare Oasis 3's cover from the hall sensor's GPIO line
// (KindleCoverGpio.h): strict parsing of CPK_COVER_GPIO and
// CPK_COVER_GPIO_CLOSED, reading the value file (bounded, regular files
// only, anything but 0/1 = unknown), the export, and when the level means
// "sleep" (open -> closed held for the debounce; never from a closed start,
// a wake baseline or an unknown value), and when a resume after a suspend
// goes back to sleep (no power-key press). Works in a fresh folder under
// KCG_DIR (default: $TMPDIR, else /tmp), removed at the end unless a check
// failed.
//   g++ -std=c++17 -Isrc tests/kindle_cover_gpio_test.cpp -o /tmp/kcg && /tmp/kcg
#include "KindleCoverGpio.h"
#include "test_dir.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace kindle_cover_gpio;

static int failures = 0;
static void expect(bool ok, const std::string& what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok) ++failures;
}

static void writeText(const std::string& path, const std::string& text) {
  FILE* f = std::fopen(path.c_str(), "w");
  if (!f) {
    std::perror(path.c_str());
    std::exit(2);
  }
  std::fputs(text.c_str(), f);
  std::fclose(f);
}

static std::string readText(const std::string& path) {
  std::string out;
  if (FILE* f = std::fopen(path.c_str(), "r")) {
    char buf[64];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
  }
  return out;
}

static bool exists(const std::string& path) {
  struct stat st{};
  return lstat(path.c_str(), &st) == 0;
}

int main() {
  TestDir testDir("kcg", "KCG_DIR");
  if (testDir.path.empty()) return 2;
  const std::string& dir = testDir.path;

  // Line numbers: decimal 0..1023 only.
  for (const char* good : {"0", "7", "54", "1023"}) {
    int n = -1;
    expect(parseLine(good, n) && n == std::atoi(good), std::string("line \"") + good + "\" accepted");
  }
  for (const char* bad : {"", "-1", "+54", " 54", "54 ", "054", "00", "1024", "99999",
                          "4294967350", "5a", "0x36", "54\n", "5 4", "off1"}) {
    int n = 77;
    expect(!parseLine(bad, n) && n == 77, std::string("line \"") + bad + "\" rejected");
  }
  {
    int n = 77;
    expect(!parseLine(nullptr, n) && n == 77, "no line rejected");
  }

  // CPK_COVER_GPIO and CPK_COVER_GPIO_CLOSED.
  {
    Config c;
    expect(readConfig(nullptr, nullptr, c) == nullptr && c.enabled && c.line == 54 &&
               c.closedLevel == 1,
           "defaults: on, line 54, 1 = closed");
    expect(readConfig("", "", c) == nullptr && c.enabled && c.line == 54 && c.closedLevel == 1,
           "empty values: defaults");
    expect(readConfig("off", nullptr, c) == nullptr && !c.enabled, "off: disabled");
    expect(readConfig("12", "0", c) == nullptr && c.enabled && c.line == 12 && c.closedLevel == 0,
           "line 12, 0 = closed");
    for (const char* bad : {"OFF", "of", "off ", "-5", "1024", "54x"})
      expect(readConfig(bad, nullptr, c) != nullptr,
             std::string("CPK_COVER_GPIO=\"") + bad + "\" refused");
    for (const char* bad : {"2", "01", "yes", "1 ", "-1"})
      expect(readConfig(nullptr, bad, c) != nullptr,
             std::string("CPK_COVER_GPIO_CLOSED=\"") + bad + "\" refused");
  }

  expect(valuePath(54) == "/sys/class/gpio/gpio54/value", "value path built from the number");

  // The value file.
  const std::string value = dir + "/value";
  writeText(value, "0\n");
  expect(readLevel(value.c_str()) == 0, "value 0 (with newline) reads 0");
  writeText(value, "1");
  expect(readLevel(value.c_str()) == 1, "value 1 (no newline) reads 1");
  for (const char* bad : {"", "\n", "2\n", "01\n", "1\n\n", "1 \n", "x", "-1", " 1"}) {
    writeText(value, bad);
    expect(readLevel(value.c_str()) == -1, std::string("value \"") + bad + "\" is unknown");
  }
  writeText(value, std::string(100000, '1'));
  expect(readLevel(value.c_str()) == -1, "a long file is unknown");
  expect(readLevel((dir + "/missing").c_str()) == -1, "a missing file is unknown");
  expect(readLevel(dir.c_str()) == -1, "a folder is unknown");
  expect(readLevel("") == -1 && readLevel(nullptr) == -1, "no path is unknown");
  writeText(value, "1\n");
  const std::string link = dir + "/link";
  if (symlink(value.c_str(), link.c_str()) == 0)
    expect(readLevel(link.c_str()) == -1, "a symlink is not followed");
  const std::string fifo = dir + "/fifo";
  if (mkfifo(fifo.c_str(), 0600) == 0)
    expect(readLevel(fifo.c_str()) == -1, "a FIFO is unknown (and does not block)");

  expect(coverFromLevel(1, 1) == 1 && coverFromLevel(0, 1) == 0, "1 = closed by default");
  expect(coverFromLevel(0, 0) == 1 && coverFromLevel(1, 0) == 0, "0 = closed when set");
  expect(coverFromLevel(-1, 1) == -1 && coverFromLevel(-1, 0) == -1, "unknown stays unknown");

  // Export: only when gpio<n> is missing, only into an existing export file.
  {
    const std::string root = dir + "/gpio";
    mkdir(root.c_str(), 0700);
    expect(ensureExported(54, root) != nullptr && !exists(root + "/export"),
           "no export file: refused, nothing created");
    writeText(root + "/export", "");
    expect(ensureExported(54, root) != nullptr && readText(root + "/export") == "54",
           "missing line: \"54\" written to export (no folder appeared: refused)");
    writeText(root + "/export", "");
    mkdir((root + "/gpio54").c_str(), 0700);
    expect(ensureExported(54, root) == nullptr && readText(root + "/export").empty(),
           "line already there: used, export not written");
    expect(ensureExported(1024, root) != nullptr && ensureExported(-1, root) != nullptr,
           "out-of-range line refused");
    const std::string other = dir + "/other";
    writeText(other, "");
    unlink((root + "/export").c_str());
    if (symlink(other.c_str(), (root + "/export").c_str()) == 0)
      expect(ensureExported(55, root) != nullptr && readText(other).empty(),
             "export as a symlink: not followed, nothing written");
  }

  // When the level means sleep (debounce 1000 ms, samples as the app takes them).
  {
    Tracker t(1000);
    t.start(0);
    bool any = t.sample(0, 0) || t.sample(1, 500) || t.sample(1, 1000);
    expect(!any, "open -> closed: no sleep before the debounce");
    expect(t.sample(1, 1500), "open -> closed: sleep once closed for 1000 ms");
    any = false;
    for (unsigned long ms = 2000; ms < 20000; ms += 500) any = any || t.sample(1, ms);
    expect(!any, "only once per close");
  }
  {
    Tracker t(1000);
    t.start(0);
    bool any = false;
    for (unsigned long ms = 0; ms < 6500; ms += 500)
      any = any || t.sample((ms / 500) % 2 ? 1 : 0, ms);  // closed 500 ms, open 500 ms, ...
    expect(!any, "bounce shorter than the debounce: no sleep");
    expect(!t.sample(1, 6500) && t.sample(1, 7500), "then a close that stays: sleep");
  }
  {
    Tracker t(1000);
    t.start(1);
    bool any = false;
    for (unsigned long ms = 0; ms < 30000; ms += 500) any = any || t.sample(1, ms);
    expect(!any, "closed at start-up (or the restart after a wake): no sleep");
  }
  {
    Tracker t(1000);
    t.start(0);  // woken with the cover open
    bool any = false;
    for (unsigned long ms = 0; ms < 30000; ms += 500) any = any || t.sample(0, ms);
    expect(!any, "wake with the cover open: stays awake");
  }
  {
    Tracker t(1000);
    t.start(1);  // woken by the power key with the cover still closed
    bool any = false;
    for (unsigned long ms = 0; ms < 10000; ms += 500) any = any || t.sample(1, ms);
    expect(!any, "key wake, cover closed: stays awake");
    any = t.sample(0, 10000) || t.sample(0, 10500) || t.sample(1, 11000);
    expect(!any && t.sample(1, 12000), "key wake, then open and close: sleep");
  }
  {
    Tracker t(1000);
    t.start(-1);  // unreadable at start
    bool any = false;
    for (unsigned long ms = 0; ms < 10000; ms += 500) any = any || t.sample(-1, ms);
    for (unsigned long ms = 10000; ms < 20000; ms += 500)
      any = any || t.sample(ms % 1000 ? -1 : 1, ms);  // unknown and closed in turn
    expect(!any, "unknown values (alone or between closed ones) never sleep");
  }
  {
    Tracker t(1000);
    t.start(0);
    bool any = t.sample(1, 0) || t.sample(-1, 500) || t.sample(1, 1000) || t.sample(1, 1500);
    expect(!any, "unknown in a close restarts the debounce");
    expect(t.sample(1, 2000), "the close still sleeps once held 1000 ms");
  }
  {
    // End to end: garbage in the value file never sleeps.
    Tracker t(1000);
    t.start(0);
    bool any = false;
    unsigned long ms = 0;
    for (const char* text : {"", "garbage", "2", "11", "1 ", "\n", "-1"}) {
      writeText(value, text);
      for (int i = 0; i < 4; ++i, ms += 500)
        any = any || t.sample(coverFromLevel(readLevel(value.c_str()), 1), ms);
    }
    expect(!any, "garbage in the value file never sleeps");
  }

  {
    // After a suspend (CPK_SUSPEND_CMD): the button and the cover opening
    // both wake through the power key, so no key = unexplained.
    expect(!resuspendAfterResume(true, 1, false), "key, cover closed, button sleep: awake");
    expect(!resuspendAfterResume(true, 0, false), "key, cover open, button sleep: awake");
    expect(!resuspendAfterResume(true, 1, true), "key, cover closed, cover sleep: awake");
    expect(!resuspendAfterResume(true, 0, true), "key, cover open, cover sleep: awake");
    expect(resuspendAfterResume(false, 1, false), "no key, cover closed, button sleep: suspend again");
    expect(resuspendAfterResume(false, 0, false), "no key, cover open, button sleep: suspend again");
    expect(resuspendAfterResume(false, -1, false), "no key, cover unknown, button sleep: suspend again");
    expect(resuspendAfterResume(false, 1, true), "no key, cover closed, cover sleep: suspend again");
    expect(!resuspendAfterResume(false, 0, true), "no key, cover open, cover sleep: awake (missed key)");
    expect(!resuspendAfterResume(false, -1, true), "no key, cover unknown, cover sleep: awake (as open)");
  }

  std::printf(failures ? "%d FAILED\n" : "ALL PASS\n", failures);
  testDir.keep = failures != 0;
  return failures ? 1 : 0;
}
