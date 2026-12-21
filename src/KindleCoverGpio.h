#pragma once
// Kindle, bare Oasis 3: the cover read from the hall sensor's GPIO line.
//
// The cover's input device (hall_sensor_disp, SW_LID) only reports changes
// and misses an open that happens during suspend, so its state goes stale
// and every second close is lost. The sensor's line itself (GPIO 54: bank 2
// line 22, device tree `int-gpios = <&gpio2 22 0>`) always tracks the cover:
// /sys/class/gpio/gpio54/value reads 0 open, 1 closed. The driver does not
// request the line, so it can be exported; this code writes the line number
// to /sys/class/gpio/export if gpio<n> is missing, never writes `direction`
// and never unexports.
//
// Environment only (the bare launcher keeps both out of crosspoint.conf):
//   CPK_COVER_GPIO=<n>|off   line number (decimal, 0..1023; default 54), or
//                            off = use the input device instead
//   CPK_COVER_GPIO_CLOSED=0|1  the level that means closed (default 1)
// Tests: CPK_TEST_COVER_GPIO_PATH replaces the value file's path (and skips
// the export). Otherwise the path is always built from the checked number.

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstring>
#include <string>

namespace kindle_cover_gpio {

constexpr int kOasis3Line = 54;
constexpr int kMaxLine = 1023;
constexpr const char* kGpioRoot = "/sys/class/gpio";

// A line number: decimal digits only (no sign, spaces or leading zeros
// beyond "0" itself), 0..kMaxLine. False for anything else.
inline bool parseLine(const char* s, int& out) {
  if (!s || !*s) return false;
  const size_t n = std::strlen(s);
  if (n > 4 || (n > 1 && s[0] == '0')) return false;
  int value = 0;
  for (size_t i = 0; i < n; ++i) {
    if (s[i] < '0' || s[i] > '9') return false;
    value = value * 10 + (s[i] - '0');
  }
  if (value > kMaxLine) return false;
  out = value;
  return true;
}

struct Config {
  bool enabled = true;
  int line = kOasis3Line;
  int closedLevel = 1;
};

// The settings from CPK_COVER_GPIO and CPK_COVER_GPIO_CLOSED (either may be
// null or empty = default). Returns why they cannot be used, or nullptr.
inline const char* readConfig(const char* gpio, const char* closed, Config& out) {
  out = Config{};
  if (gpio && *gpio) {
    if (std::strcmp(gpio, "off") == 0) {
      out.enabled = false;
    } else if (!parseLine(gpio, out.line)) {
      return "CPK_COVER_GPIO is not a line number 0..1023 or off";
    }
  }
  if (closed && *closed) {
    if (std::strcmp(closed, "0") == 0)
      out.closedLevel = 0;
    else if (std::strcmp(closed, "1") == 0)
      out.closedLevel = 1;
    else
      return "CPK_COVER_GPIO_CLOSED is not 0 or 1";
  }
  return nullptr;
}

// <root>/gpio<line>/value. `line` must have passed parseLine.
inline std::string valuePath(int line, const std::string& root = kGpioRoot) {
  return root + "/gpio" + std::to_string(line) + "/value";
}

// Makes <root>/gpio<line> appear by writing the number to <root>/export,
// unless it is already there. Never creates a file. Returns why the line
// is not available, or nullptr.
inline const char* ensureExported(int line, const std::string& root = kGpioRoot) {
  if (line < 0 || line > kMaxLine) return "line number out of range";
  const std::string dir = root + "/gpio" + std::to_string(line);
  struct stat st{};
  if (stat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return nullptr;
  const int f = open((root + "/export").c_str(), O_WRONLY | O_NOFOLLOW | O_CLOEXEC);
  if (f < 0) return "cannot open the gpio export file";
  const std::string number = std::to_string(line);
  // EBUSY (exported meanwhile) or EINVAL: the folder check below decides.
  const ssize_t written = write(f, number.data(), number.size());
  (void)written;
  close(f);
  if (stat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return nullptr;
  return "the line could not be exported";
}

// The line's level from its value file: 0, 1, or -1 if it cannot be read or
// holds anything but "0" or "1" (one optional newline). Reads at most 7
// bytes; a regular file only (no FIFO, device or symlink at the end).
inline int readLevel(const char* path) {
  if (!path || !*path) return -1;
  const int f = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
  if (f < 0) return -1;
  struct stat st{};
  if (fstat(f, &st) != 0 || !S_ISREG(st.st_mode)) {
    close(f);
    return -1;
  }
  char buf[8] = {};
  const ssize_t n = read(f, buf, sizeof(buf) - 1);
  close(f);
  if (n == 1 || (n == 2 && buf[1] == '\n')) {
    if (buf[0] == '0') return 0;
    if (buf[0] == '1') return 1;
  }
  return -1;
}

// 1 = closed, 0 = open, -1 = unknown, from a level and the closed level.
inline int coverFromLevel(int level, int closedLevel) {
  if (level < 0) return -1;
  return level == closedLevel ? 1 : 0;
}

// While awake: when the cover's state means "sleep". Only a change from
// open to closed counts, once the cover has stayed closed for debounceMs; a
// cover that is closed at start() (or after a sleep it asked for) must be
// seen open first. Unknown (-1) never sleeps: it cancels a close in
// progress and does not count as an open.
class Tracker {
 public:
  explicit Tracker(unsigned long debounceMs) : debounceMs_(debounceMs) {}

  // A fresh baseline: start-up, including the restart after a wake.
  void start(int closed) {
    armed_ = closed == 0;
    closing_ = false;
  }

  // One reading at nowMs. True (once) when the Kindle should sleep.
  bool sample(int closed, unsigned long nowMs) {
    if (closed == 0) {
      armed_ = true;
      closing_ = false;
      return false;
    }
    if (closed != 1 || !armed_) {
      closing_ = false;
      return false;
    }
    if (!closing_) {
      closing_ = true;
      closedAtMs_ = nowMs;
      return false;
    }
    if (nowMs - closedAtMs_ < debounceMs_) return false;
    armed_ = false;
    closing_ = false;
    return true;
  }

 private:
  unsigned long debounceMs_;
  bool armed_ = false;    // seen open since start() or the last sleep
  bool closing_ = false;  // closed since closedAtMs_, after an open
  unsigned long closedAtMs_ = 0;
};

// After a suspend through CPK_SUSPEND_CMD with this cover source: true when
// the Kindle should suspend again. On the Oasis 3 both the power button and
// the cover opening wake it through the power-key circuit, so every wake the
// user caused comes with a power-key press. A resume without one is
// unexplained (e.g. a timer), whatever the cover reads and whatever started
// the sleep. One exception keeps a missed key event on a cover opening from
// putting the Kindle back to sleep: the cover started this sleep and now
// reads open (or unreadable, which counts as open everywhere else).
inline bool resuspendAfterResume(bool key, int closed, bool sleepFromCover) {
  if (key) return false;
  if (sleepFromCover && closed != 1) return false;
  return true;
}

}  // namespace kindle_cover_gpio
