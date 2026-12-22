// Kindle: battery watch and charger state (see KindleBatteryWatch.h; the
// rules are in KindleBattery.h).
//
// Everything that acts runs on the main thread, outside any activity code
// (the frame loop, the sleep-screen wait, the resume path). The last frame
// is drawn under the render lock, which is then kept: the render task cannot
// start another frame, or a write, before the power goes.

#include "KindleBatteryWatch.h"

#include <GfxRenderer.h>
#include <fcntl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>

#include "Arduino.h"
#include "HalDisplay.h"
#include "KindleBattery.h"
#include "KindleFlip.h"  // readSmallFile
#include "KindleInput.h"
#include "KindleLink.h"
#include "KindleServe.h"
#include "KindleMaintAccess.h"
#include "KindleScreen.h"
#include "KindleSystem.h"
#include "activities/RenderLock.h"
#include "components/UITheme.h"
#include "fontIds.h"

extern GfxRenderer renderer;
void kindleFreezeScreen();  // HalDisplay.cpp

namespace kindle_battery {
namespace {

constexpr const char* kBatteryDir = "/sys/class/power_supply/max77796-battery";
constexpr const char* kChargerDir = "/sys/class/power_supply/max77796-charger";
constexpr unsigned long kChargerCacheMs = 3000;
constexpr unsigned long kSettledMs = 2000;  // the low warning waits for a still screen
constexpr long kLockWaitMs = 10000;  // the last frame waits this long for a render to end
// Set by CrossPoint itself once the low warning was shown, so the wake
// restart does not show it again; cleared when the warning re-arms.
constexpr const char* kWarnedVar = "CPK_BATTERY_WARNED";

struct Reading {
  bool capacityKnown = false;
  int capacity = 0;
  bool mvKnown = false;
  int mv = 0;
  int online = -1;    // -1 unknown
  int charging = -1;  // -1 unknown
};

// A test folder from the environment: "" when unset, nullptr when refused.
const char* testDir(const char* var) {
  const char* v = std::getenv(var);
  if (!v || !*v) return "";
  return testPathOk(v) ? v : nullptr;
}

// The battery folder: the test folder, the Oasis 3's, or "" (refused test
// folder: no readings, never critical).
const std::string& batteryDir() {
  static const std::string dir = [] {
    const char* t = testDir("CPK_TEST_BATTERY_DIR");
    if (!t) {
      std::fprintf(stderr, "[kindle] battery: CPK_TEST_BATTERY_DIR is not an absolute path; not read\n");
      return std::string();
    }
    return std::string(*t ? t : kBatteryDir);
  }();
  return dir;
}

// The charger folder: Oasis 3 only (the test folder too), "" elsewhere.
const std::string& chargerDir() {
  static const std::string dir = [] {
    if (std::strcmp(kindle_screen::deviceName(), "Oasis 3") != 0) return std::string();
    const char* t = testDir("CPK_TEST_CHARGER_DIR");
    if (!t) {
      std::fprintf(stderr, "[kindle] charger: CPK_TEST_CHARGER_DIR is not an absolute path; not read\n");
      return std::string();
    }
    return std::string(*t ? t : kChargerDir);
  }();
  return dir;
}

bool readNumber(const std::string& dir, const char* name, int& out) {
  if (dir.empty()) return false;
  char buf[kMaxValueBytes + 1];
  const ssize_t n = kindle_flip::readSmallFile((dir + "/" + name).c_str(), buf, kMaxValueBytes);
  if (n <= 0) return false;
  return parseNumber(buf, static_cast<size_t>(n), out);
}

int readFlag(const std::string& dir, const char* name) {
  if (dir.empty()) return -1;
  char buf[kMaxValueBytes + 1];
  const ssize_t n = kindle_flip::readSmallFile((dir + "/" + name).c_str(), buf, kMaxValueBytes);
  if (n <= 0) return -1;
  return parseFlag(buf, static_cast<size_t>(n));
}

Reading read() {
  Reading r;
  int v = 0;
  if (readNumber(batteryDir(), "capacity", v) && plausibleCapacity(v)) {
    r.capacityKnown = true;
    r.capacity = v;
  }
  if (readNumber(batteryDir(), "voltage_now", v) && plausibleMv(v)) {
    r.mvKnown = true;
    r.mv = v;
  }
  r.online = readFlag(chargerDir(), "online");
  r.charging = readFlag(chargerDir(), "charging");
  return r;
}

bool isCritical(const Reading& r) {
  return critical(r.capacityKnown, r.capacity, r.mvKnown, r.mv, r.online == 1, r.charging == 1);
}

// "3%, 3400 mV" with "?" for what could not be read. Numbers only.
std::string describe(const Reading& r) {
  char text[48];
  char cap[12] = "?";
  char mv[12] = "?";
  if (r.capacityKnown) std::snprintf(cap, sizeof(cap), "%d", r.capacity);
  if (r.mvKnown) std::snprintf(mv, sizeof(mv), "%d", r.mv);
  std::snprintf(text, sizeof(text), "%s%%, %s mV", cap, mv);
  return text;
}

// The last frame, under the render lock, which is never released. If a
// frame is still being drawn after kLockWaitMs, power off without it.
void drawEmptyFrame() {
  static std::optional<RenderLock> held;  // never unlocked: the process ends
  const unsigned long start = millis();
  for (;;) {
    held.emplace(RenderLock::Mode::Try);
    if (held->ownsLock()) break;
    held.reset();
    if (millis() - start >= static_cast<unsigned long>(kLockWaitMs)) {
      std::fprintf(stderr, "[kindle] battery empty: screen busy, no last frame\n");
      return;
    }
    usleep(100 * 1000);
  }
  if (!renderer.hasFrameBuffer()) {
    std::fprintf(stderr, "[kindle] battery empty: no frame buffer, no last frame\n");
    return;
  }
  const int titleH = renderer.getLineHeight(UI_12_FONT_ID);
  const int bodyH = renderer.getLineHeight(UI_10_FONT_ID);
  const int top = (renderer.getScreenHeight() - titleH - bodyH * 2) / 2;
  renderer.clearScreen();
  renderer.drawCenteredText(UI_12_FONT_ID, top, "Battery empty", true, EpdFontFamily::BOLD);
  renderer.drawCenteredText(UI_10_FONT_ID, top + titleH + bodyH,
                            "Connect the charger, then press the power button.");
  renderer.displayBuffer(HalDisplay::FULL_REFRESH);
  kindleFreezeScreen();
}

void writeSysrq(char c) {
  const int f = open("/proc/sysrq-trigger", O_WRONLY | O_CLOEXEC);
  if (f < 0) return;
  ssize_t ignored = write(f, &c, 1);
  (void)ignored;
  close(f);
}

// Draws the last frame, takes the reader's Wi-Fi link down and turns
// Maintenance access off, closes the input devices (what Exit does), then
// powers off. Never returns.
[[noreturn]] void powerOff(const Reading& r) {
  std::fprintf(stderr, "[kindle] battery empty (%s): powering off\n", describe(r).c_str());
  drawEmptyFrame();
  kindle_serve::closeBeforeLeaving("power off");
  kindle_link::downBeforeLeaving("power off");
  kindle_maint::offBeforeLeaving("power off");
  kindle_input::end();
  sync();
  const char* test = std::getenv("CPK_TEST_POWEROFF");
  // A refused test path is ignored like the other test hooks: the real
  // power-off follows (an empty battery must not be left running).
  if (test && *test && !testPathOk(test))
    std::fprintf(stderr, "[kindle] test: CPK_TEST_POWEROFF is not an absolute path; ignored\n");
  else if (test && *test) {
    const int f = open(test, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0644);
    const bool ok = f >= 0 && write(f, "poweroff\n", 9) == 9;
    if (f >= 0) close(f);
    std::fprintf(stderr, "[kindle] test: power-off %s CPK_TEST_POWEROFF; exiting\n",
                 ok ? "written to" : "could not be written to");
    _exit(ok ? 0 : 1);
  }
  // Our own root first (bare: the image CrossPoint runs from), while what
  // lies under it can still take the journal's last writes. Seen on the
  // device without this: the emergency remount below left the image to be
  // recovered at the next mount. Refused (EBUSY) while a deleted file is
  // still open, as after an update; the journal then covers it as before.
  if (mount(nullptr, "/", nullptr, MS_REMOUNT | MS_RDONLY, nullptr) != 0)
    std::fprintf(stderr, "[kindle] root not remounted read-only (errno %d); relying on the journal\n", errno);
  else
    std::fprintf(stderr, "[kindle] root remounted read-only\n");
  sync();
  // Emergency sync and read-only remount of every filesystem (both run in
  // the kernel's background; give them time), then power off.
  writeSysrq('s');
  writeSysrq('u');
  sleep(2);
  reboot(RB_POWER_OFF);
  // Still here: let the caller start Amazon's software, which has its own
  // empty-battery handling (the filesystems may be read-only by now).
  std::fprintf(stderr,
               "[kindle] power-off failed (errno %d): exiting with status %d for the stock Kindle\n",
               errno, kindle_system::kBootStockExitStatus);
  _exit(kindle_system::kBootStockExitStatus);
}

// Shared by tick() and tickAsleep(): main thread only.
Debounce debounce;
LowLatch latch(!kindle_system::envOn(kWarnedVar, false));
unsigned long nextPollMs = 0;
bool started = false;
int warningPercent = -1;  // a warning waiting to be drawn

// False under the framework (logged once).
bool watching() {
  if (!started) {
    started = true;
    if (!kindle_system::bare()) {
      std::fprintf(stderr, "[kindle] battery watch: off (Kindle framework)\n");
    } else {
      const bool tb = std::getenv("CPK_TEST_BATTERY_DIR") && *std::getenv("CPK_TEST_BATTERY_DIR");
      const bool tc = std::getenv("CPK_TEST_CHARGER_DIR") && *std::getenv("CPK_TEST_CHARGER_DIR");
      std::fprintf(stderr, "[kindle] battery watch: on (%s; charger %s)\n",
                   tb ? "test folder" : "max77796-battery",
                   chargerDir().empty() ? "not read" : tc ? "test folder" : "max77796-charger");
    }
  }
  return kindle_system::bare();
}

// One reading on the cadence. Awake: may queue the low warning.
void poll(bool awake) {
  if (!watching()) return;
  const unsigned long now = millis();
  if (nextPollMs != 0 && now < nextPollMs) return;
  const Reading r = read();
  const bool crit = isCritical(r);
  const bool wasPending = debounce.pending();
  if (debounce.sample(crit, static_cast<long>(now))) powerOff(r);
  if (crit && !wasPending)
    std::fprintf(stderr, "[kindle] battery critical (%s): checking again in %ld s\n",
                 describe(r).c_str(), kConfirmGapMs / 1000);
  else if (!crit && wasPending)
    std::fprintf(stderr, "[kindle] battery not critical on the second reading (%s)\n",
                 describe(r).c_str());
  nextPollMs = std::max<unsigned long>(1, now + (debounce.pending() ? kConfirmGapMs : kPollMs));
  if (!awake) return;
  const bool wasArmed = latch.armed();
  if (latch.sample(r.capacityKnown, r.capacity, r.online == 1)) {
    warningPercent = r.capacity;
    setenv(kWarnedVar, "1", 1);
    std::fprintf(stderr, "[kindle] battery low (%s): warning\n", describe(r).c_str());
  } else if (!wasArmed && latch.armed()) {
    unsetenv(kWarnedVar);
  }
}

// The firmware's standard popup over the current screen, until its next
// redraw. Waits until the screen has been still for kSettledMs (a frame drawn
// just after would hide it) and no frame is being drawn.
void showWarning() {
  if (warningPercent < 0) return;
  const unsigned long shown = kindle_screen::lastPresentMs();
  if (shown == 0 || millis() - shown < kSettledMs) return;
  RenderLock lock(RenderLock::Mode::Try);
  if (!lock.ownsLock()) return;
  if (renderer.hasFrameBuffer()) {
    char text[64];
    std::snprintf(text, sizeof(text), "Battery low: %d%%. Connect the charger.", warningPercent);
    GUI.drawPopup(renderer, text);
  }
  warningPercent = -1;
}

}  // namespace

bool usbConnected() {
  static std::mutex mutex;
  static bool online = true;  // until known: as before (always "connected")
  static unsigned long readAt = 0;
  static bool haveRead = false;
  std::lock_guard<std::mutex> lock(mutex);
  if (haveRead && millis() - readAt < kChargerCacheMs) return online;
  haveRead = true;
  readAt = millis();
  const int v = readFlag(chargerDir(), "online");
  if (v >= 0) online = v == 1;  // unreadable: keep the last value
  return online;
}

void tick() {
  poll(true);
  showWarning();
}

void tickAsleep() { poll(false); }

void checkAfterResume() {
  if (!watching()) return;
  const Reading first = read();
  if (!isCritical(first)) {
    debounce.sample(false, static_cast<long>(millis()));
    return;
  }
  std::fprintf(stderr, "[kindle] battery critical after the resume (%s): checking again in %ld s\n",
               describe(first).c_str(), kConfirmGapMs / 1000);
  Debounce now;  // both readings taken here, kConfirmGapMs apart
  now.sample(true, static_cast<long>(millis()));
  const unsigned long start = millis();
  while (millis() - start < static_cast<unsigned long>(kConfirmGapMs)) usleep(100 * 1000);
  const Reading second = read();
  if (now.sample(isCritical(second), static_cast<long>(millis()))) powerOff(second);
  std::fprintf(stderr, "[kindle] battery not critical on the second reading (%s)\n",
               describe(second).c_str());
  debounce.sample(false, static_cast<long>(millis()));
}

}  // namespace kindle_battery
