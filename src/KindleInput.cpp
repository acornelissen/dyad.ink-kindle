#include "KindleInput.h"

#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "KindleSystem.h"

namespace kindle_input {
namespace {

constexpr int kMaxSlots = 10;
constexpr unsigned long kHomeTapMaxMs = 600;
constexpr float kMultiTapSlop = 0.04f;  // fraction of the panel

struct Slot {
  bool active = false;
  int x = 0, y = 0;
  int tool = 0;  // ABS_MT_TOOL_TYPE: 0 finger, 1 pen, 2 palm
  float startU = 0, startV = 0;
};

// CPK_DEBUG_TOUCH=1 (crosspoint.conf, or KUAL "verbose log"): log raw contacts
// too, to diagnose taps that go missing on a new panel.
bool debugTouch() {
  static const bool on = std::getenv("CPK_DEBUG_TOUCH") != nullptr;
  return on;
}

int fd = -1;
// Key devices: the power button (not grabbed: powerd shares it) and the
// page-turn buttons (Oasis; grabbed). One device may have both.
struct KeyDevice {
  int fd;
  bool power;
  bool held;  // grabbed (page keys)
};
std::vector<KeyDevice> keyDevices;
bool pageKeysSwapped = false;  // CPK_PAGE_KEYS_SWAP=1: PAGEUP is next
input_absinfo absX{}, absY{};
bool multiTouch = false;
Orientation orient;

Slot slots[kMaxSlots];
int currentSlot = 0;
bool stPressed = false;  // single-touch BTN_TOUCH state

// Gesture state, evaluated on each SYN_REPORT.
int prevCount = 0;
int primarySlot = -1;
bool multi = false;          // a second finger joined this contact
int multiMaxCount = 0;
bool multiMoved = false;
unsigned long multiStartMs = 0;

unsigned long nowMs() {
  using namespace std::chrono;
  return static_cast<unsigned long>(
      duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

bool testBit(const unsigned long* bits, int bit) {
  constexpr int kBitsPerLong = sizeof(unsigned long) * 8;
  return (bits[bit / kBitsPerLong] >> (bit % kBitsPerLong)) & 1UL;
}

bool envFlag(const char* name, bool fallback) {
  const char* v = std::getenv(name);
  if (!v || !*v) return fallback;
  return v[0] == '1' || v[0] == 'y' || v[0] == 'Y' || v[0] == 't' || v[0] == 'T';
}

void normalize(int rawX, int rawY, float& u, float& v) {
  auto norm = [](int value, const input_absinfo& a) {
    const int span = std::max(1, a.maximum - a.minimum);
    return std::clamp(static_cast<float>(value - a.minimum) / span, 0.0f, 1.0f);
  };
  float nx = norm(rawX, absX);
  float ny = norm(rawY, absY);
  if (orient.swapAxes) std::swap(nx, ny);
  if (orient.mirrorX) nx = 1.0f - nx;
  if (orient.mirrorY) ny = 1.0f - ny;
  u = nx;
  v = ny;
}

int activeCount() {
  int n = 0;
  for (const Slot& s : slots) n += s.active ? 1 : 0;
  return n;
}

int firstActive() {
  for (int i = 0; i < kMaxSlots; ++i)
    if (slots[i].active) return i;
  return -1;
}

void onFrame(std::vector<Event>& out) {
  const int count = activeCount();

  // Remember where each new finger started (for the multi-finger tap test).
  for (Slot& s : slots) {
    if (s.active && s.startU < 0) normalize(s.x, s.y, s.startU, s.startV);
  }

  if (debugTouch() && count != prevCount) {
    std::fprintf(stderr, "[kindle] contacts %d -> %d:", prevCount, count);
    for (int i = 0; i < kMaxSlots; ++i)
      if (slots[i].active)
        std::fprintf(stderr, " [%d] x=%d y=%d tool=%d", i, slots[i].x, slots[i].y, slots[i].tool);
    std::fprintf(stderr, "\n");
  }
  if (prevCount == 0 && count > 0) {
    primarySlot = firstActive();
    multi = count > 1;
    multiMaxCount = count;
    multiMoved = false;
    multiStartMs = nowMs();
    if (!multi) {
      Event e{Event::Type::Down};
      normalize(slots[primarySlot].x, slots[primarySlot].y, e.u, e.v);
      out.push_back(e);
    }
  } else if (count > 0) {
    if (count > 1 && !multi) {
      // A second finger arrived: this is a gesture, not a page tap.
      multi = true;
      multiStartMs = nowMs();
      out.push_back({Event::Type::Cancel});
    }
    multiMaxCount = std::max(multiMaxCount, count);
    if (!multi) {
      if (primarySlot < 0 || !slots[primarySlot].active) primarySlot = firstActive();
      Event e{Event::Type::Move};
      normalize(slots[primarySlot].x, slots[primarySlot].y, e.u, e.v);
      out.push_back(e);
    } else {
      for (const Slot& s : slots) {
        if (!s.active) continue;
        float u, v;
        normalize(s.x, s.y, u, v);
        if (std::fabs(u - s.startU) > kMultiTapSlop || std::fabs(v - s.startV) > kMultiTapSlop)
          multiMoved = true;
      }
    }
  } else if (prevCount > 0 && count == 0) {
    if (multi) {
      // A quick two-finger tap; longer holds do nothing.
      if (!multiMoved && multiMaxCount == 2 && nowMs() - multiStartMs <= kHomeTapMaxMs)
        out.push_back({Event::Type::HomeTap});
    } else {
      Event e{Event::Type::Up};
      if (primarySlot >= 0) normalize(slots[primarySlot].x, slots[primarySlot].y, e.u, e.v);
      out.push_back(e);
    }
    primarySlot = -1;
  }
  prevCount = count;
}

void handle(const input_event& ev, std::vector<Event>& out) {
  if (ev.type == EV_ABS) {
    switch (ev.code) {
      case ABS_MT_SLOT:
        currentSlot = std::clamp(ev.value, 0, kMaxSlots - 1);
        break;
      case ABS_MT_TRACKING_ID:
        if (ev.value < 0) {
          slots[currentSlot].active = false;
        } else if (!slots[currentSlot].active) {
          slots[currentSlot].active = true;
          slots[currentSlot].startU = -1;  // filled on the next frame
        }
        break;
      case ABS_MT_POSITION_X:
        slots[currentSlot].x = ev.value;
        break;
      case ABS_MT_POSITION_Y:
        slots[currentSlot].y = ev.value;
        break;
      case ABS_MT_TOOL_TYPE:
        slots[currentSlot].tool = ev.value;
        break;
      case ABS_X:
        if (!multiTouch) slots[0].x = ev.value;
        break;
      case ABS_Y:
        if (!multiTouch) slots[0].y = ev.value;
        break;
      default:
        break;
    }
  } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
    stPressed = ev.value != 0;
    if (!multiTouch) {
      slots[0].active = stPressed;
      if (stPressed) slots[0].startU = -1;
    } else if (!stPressed) {
      // Some kernels only report the final lift through BTN_TOUCH.
      for (Slot& s : slots) s.active = false;
    }
  } else if (ev.type == EV_SYN) {
    if (ev.code == SYN_REPORT) {
      onFrame(out);
    } else if (ev.code == SYN_DROPPED) {
      for (Slot& s : slots) s.active = false;
      if (prevCount > 0) out.push_back({Event::Type::Cancel});
      prevCount = 0;
      primarySlot = -1;
    }
  }
}

// Kindle: the touchscreen is the first multitouch device; failing that, the
// first single-touch device with BTN_TOUCH. Other devices with ABS_X/ABS_Y
// are skipped: the Scribe's accelerometer (kx132-accel, no keys) and its pen
// digitizers (BTN_TOOL_PEN) come before the touchscreen. CPK_TOUCH_DEVICE
// forces a path.
enum class DeviceKind { Other, MultiTouch, SingleTouch };

DeviceKind classifyDevice(const unsigned long* absBits, const unsigned long* keyBits) {
  if (testBit(absBits, ABS_MT_POSITION_X) && testBit(absBits, ABS_MT_POSITION_Y))
    return DeviceKind::MultiTouch;
  if (testBit(absBits, ABS_X) && testBit(absBits, ABS_Y) && testBit(keyBits, BTN_TOUCH) &&
      !testBit(keyBits, BTN_TOOL_PEN))
    return DeviceKind::SingleTouch;
  return DeviceKind::Other;
}

int openTouchDevice() {
  const char* forced = std::getenv("CPK_TOUCH_DEVICE");
  const bool isForced = forced && *forced;
  // The wake restart re-runs this; log the devices on the first start only.
  const bool logDevices = !std::getenv("CPK_INPUT_LOGGED");
  setenv("CPK_INPUT_LOGGED", "1", 1);
  for (int pass = 0; pass < 2; ++pass) {
    for (int i = 0; i < 16; ++i) {
      const std::string path = isForced ? std::string(forced) : "/dev/input/event" + std::to_string(i);
      // Logged before the open: if a driver's open() blocks, the log shows
      // which device (issue #10). First pass only, to keep the log short.
      if (logDevices && pass == 0 && access(path.c_str(), F_OK) == 0)
        std::fprintf(stderr, "[kindle] checking %s\n", path.c_str());
      const int f = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
      if (f < 0) {
        if (isForced) break;
        continue;
      }
      unsigned long absBits[(ABS_MAX + 1) / (sizeof(unsigned long) * 8) + 1] = {};
      unsigned long keyBits[(KEY_MAX + 1) / (sizeof(unsigned long) * 8) + 1] = {};
      const bool haveAbs = ioctl(f, EVIOCGBIT(EV_ABS, sizeof(absBits)), absBits) >= 0;
      ioctl(f, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits);
      const DeviceKind kind = haveAbs ? classifyDevice(absBits, keyBits) : DeviceKind::Other;
      const bool mt = kind == DeviceKind::MultiTouch;
      const bool anyXY = haveAbs && testBit(absBits, ABS_X) && testBit(absBits, ABS_Y);
      if (isForced ? (mt || anyXY)
                   : kind == (pass == 0 ? DeviceKind::MultiTouch : DeviceKind::SingleTouch)) {
        multiTouch = mt;
        ioctl(f, EVIOCGABS(mt ? ABS_MT_POSITION_X : ABS_X), &absX);
        ioctl(f, EVIOCGABS(mt ? ABS_MT_POSITION_Y : ABS_Y), &absY);
        char name[128] = "?";
        ioctl(f, EVIOCGNAME(sizeof(name)), name);
        std::fprintf(stderr, "[kindle] touch: %s (%s) %s x=%d..%d y=%d..%d\n", path.c_str(),
                     name, mt ? "multitouch" : "single-touch", absX.minimum, absX.maximum,
                     absY.minimum, absY.maximum);
        return f;
      }
      close(f);
      if (isForced) break;
    }
    if (isForced) break;
  }
  return -1;
}

// Kindle: pen digitizers (Scribe). The Kindle's ink handler (WetInkHandler)
// reads the pen and draws strokes straight into the framebuffer, over
// CrossPoint. Grabbing the pen devices keeps their events from it (and from
// Xorg) while CrossPoint runs; the pen is not used as input yet.
std::vector<int> penFds;

void grabPens() {
  for (int i = 0; i < 16; ++i) {
    const std::string path = "/dev/input/event" + std::to_string(i);
    const int f = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (f < 0) continue;
    struct stat a{}, b{};
    if (fd >= 0 && fstat(f, &a) == 0 && fstat(fd, &b) == 0 && a.st_rdev == b.st_rdev) {
      close(f);  // never the touchscreen
      continue;
    }
    unsigned long absBits[(ABS_MAX + 1) / (sizeof(unsigned long) * 8) + 1] = {};
    unsigned long keyBits[(KEY_MAX + 1) / (sizeof(unsigned long) * 8) + 1] = {};
    ioctl(f, EVIOCGBIT(EV_ABS, sizeof(absBits)), absBits);
    if (ioctl(f, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits) >= 0 &&
        testBit(keyBits, BTN_TOOL_PEN) && !testBit(absBits, ABS_MT_POSITION_X)) {
      char name[128] = "?";
      ioctl(f, EVIOCGNAME(sizeof(name)), name);
      if (ioctl(f, EVIOCGRAB, 1) == 0) {
        std::fprintf(stderr, "[kindle] pen: %s (%s) held while CrossPoint runs\n", path.c_str(), name);
        penFds.push_back(f);
        continue;
      }
      std::fprintf(stderr, "[kindle] pen: %s (%s) could not be held: %s\n", path.c_str(), name,
                   std::strerror(errno));
    }
    close(f);
  }
}

void releasePens() {
  for (int f : penFds) {
    ioctl(f, EVIOCGRAB, 0);
    close(f);
  }
  penFds.clear();
}

// Which keys a device has that CrossPoint reads.
struct KeyRoles {
  bool power = false;     // KEY_POWER
  bool pageKeys = false;  // KEY_PAGEUP / KEY_PAGEDOWN (Oasis page-turn buttons)
};

KeyRoles classifyKeys(const unsigned long* keyBits) {
  KeyRoles roles;
  roles.power = testBit(keyBits, KEY_POWER);
  roles.pageKeys = testBit(keyBits, KEY_PAGEUP) || testBit(keyBits, KEY_PAGEDOWN);
  return roles;
}

// Kindle: every input device with a power key or page-turn buttons, found by
// capability (Oasis 3: gpio-keys has the page keys; snvs-powerkey and
// max77796-key both report KEY_POWER, so both are read). CPK_POWER_DEVICE
// forces the power key to one path.
void openKeyDevices() {
  const char* forced = std::getenv("CPK_POWER_DEVICE");
  const bool isForced = forced && *forced;
  for (int i = -1; i < 16; ++i) {
    if (i < 0 && !isForced) continue;
    const std::string path = i < 0 ? std::string(forced) : "/dev/input/event" + std::to_string(i);
    if (i >= 0 && isForced && path == forced) continue;  // opened first
    const int f = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (f < 0) continue;
    unsigned long keyBits[(KEY_MAX + 1) / (sizeof(unsigned long) * 8) + 1] = {};
    KeyRoles roles;
    if (ioctl(f, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits) >= 0) roles = classifyKeys(keyBits);
    if (isForced && i >= 0) roles.power = false;
    if (!roles.power && !roles.pageKeys) {
      close(f);
      continue;
    }
    char name[128] = "?";
    ioctl(f, EVIOCGNAME(sizeof(name)), name);
    bool held = false;
    if (roles.power) std::fprintf(stderr, "[kindle] power key: %s (%s)\n", path.c_str(), name);
    if (roles.pageKeys) {
      // Held so the paused Kindle UI does not act on them, unless the device
      // also has the power key and powerd may be reading it.
      const bool grab = !roles.power || kindle_system::bare();
      std::fprintf(stderr, "[kindle] page keys: %s (%s)%s%s\n", path.c_str(), name,
                   grab ? ", held" : "", pageKeysSwapped ? ", swapped" : "");
      held = grab && ioctl(f, EVIOCGRAB, 1) == 0;
      if (grab && !held) std::perror("[kindle] page keys EVIOCGRAB");
    }
    keyDevices.push_back({f, roles.power, held});
  }
  bool power = false;
  for (const KeyDevice& d : keyDevices) power = power || d.power;
  if (!power) std::fprintf(stderr, "[kindle] no power key device found\n");
}

// One key event: the power key, or a page-turn button (KEY_PAGEDOWN = next
// page unless CPK_PAGE_KEYS_SWAP=1). Auto-repeat of page keys is ignored.
void handleKey(const input_event& e, std::vector<Event>& out) {
  if (e.type != EV_KEY) return;
  if (e.code == KEY_POWER) {
    // Logged so a missed press shows up in crosspoint.log.
    std::fprintf(stderr, "[kindle] power key %s\n",
                 e.value == 1 ? "down" : e.value == 0 ? "up" : "repeat");
    if (e.value == 1) out.push_back({Event::Type::PowerDown});
    if (e.value == 0) out.push_back({Event::Type::PowerUp});
    return;
  }
  if ((e.code != KEY_PAGEUP && e.code != KEY_PAGEDOWN) || e.value == 2) return;
  const bool next = (e.code == KEY_PAGEDOWN) != pageKeysSwapped;
  if (debugTouch())
    std::fprintf(stderr, "[kindle] page key %d %s: %s page\n", e.code, e.value ? "down" : "up",
                 next ? "next" : "previous");
  if (e.value == 1) out.push_back({next ? Event::Type::NextDown : Event::Type::PrevDown});
  if (e.value == 0) out.push_back({next ? Event::Type::NextUp : Event::Type::PrevUp});
}

void pollKeys(std::vector<Event>& out) {
  input_event evs[16];
  for (const KeyDevice& d : keyDevices) {
    for (;;) {
      const ssize_t n = read(d.fd, evs, sizeof(evs));
      if (n <= 0) break;
      for (size_t i = 0; i < static_cast<size_t>(n) / sizeof(input_event); ++i)
        handleKey(evs[i], out);
    }
  }
}

// Cover switch (openCover, coverState). Not grabbed: powerd reads it under
// the Kindle framework, and on a bare system nothing else does.
int coverFd = -1;
bool coverFound = false;
bool coverInverted = false;  // CPK_COVER_INVERT=1: SW_LID 1 = open
int coverLast = -1;          // last state reported, for the debug log
// CPK_TEST_COVER: (ms after openCover, SW_LID value), and the value so far.
bool coverTesting = false;
std::vector<std::pair<long, int>> coverTestEvents;
unsigned long coverTestStart = 0;
int coverTestLid = 0;

bool isCoverSwitch(const unsigned long* evBits, const unsigned long* swBits) {
  return testBit(evBits, EV_SW) && testBit(swBits, SW_LID);
}

// 1 = closed, 0 = open, from the SW_LID value.
int coverFromLid(bool lid, bool inverted) { return lid != inverted ? 1 : 0; }

}  // namespace

bool openCover() {
  static bool tried = false;
  if (tried) return coverFound;
  tried = true;
  coverInverted = envFlag("CPK_COVER_INVERT", false);
  if (const char* v = std::getenv("CPK_TEST_COVER"); v && *v) {
    long ms = 0;
    int lid = 0;
    int used = 0;
    while (std::sscanf(v, "%ld:%d%n", &ms, &lid, &used) == 2) {
      coverTestEvents.push_back({ms, lid});
      v += used;
      if (*v != ',') break;
      ++v;
    }
    // Not again after the wake restart (it would close the cover again).
    unsetenv("CPK_TEST_COVER");
    coverTesting = true;
    coverFound = true;
    coverTestStart = nowMs();
    coverLast = coverState();
    std::fprintf(stderr, "[kindle] cover: test events (CPK_TEST_COVER)%s, %s\n",
                 coverInverted ? ", inverted" : "", coverLast == 1 ? "closed" : "open");
    return true;
  }
  for (int i = 0; i < 16; ++i) {
    const std::string path = "/dev/input/event" + std::to_string(i);
    const int f = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (f < 0) continue;
    unsigned long evBits[EV_MAX / (sizeof(unsigned long) * 8) + 1] = {};
    unsigned long swBits[SW_MAX / (sizeof(unsigned long) * 8) + 1] = {};
    if (ioctl(f, EVIOCGBIT(0, sizeof(evBits)), evBits) < 0 ||
        ioctl(f, EVIOCGBIT(EV_SW, sizeof(swBits)), swBits) < 0 || !isCoverSwitch(evBits, swBits)) {
      close(f);
      continue;
    }
    char name[128] = "?";
    ioctl(f, EVIOCGNAME(sizeof(name)), name);
    coverFd = f;
    coverFound = true;
    coverLast = coverState();
    std::fprintf(stderr, "[kindle] cover: %s (%s), SW_LID%s, %s\n", path.c_str(), name,
                 coverInverted ? " inverted" : "",
                 coverLast == 1 ? "closed" : coverLast == 0 ? "open" : "state unknown");
    return true;
  }
  return false;
}

int coverState() {
  if (!coverFound) return -1;
  bool lid = false;
  if (coverTesting) {
    for (auto& e : coverTestEvents) {
      if (e.first < 0 || nowMs() - coverTestStart < static_cast<unsigned long>(e.first)) continue;
      e.first = -1;
      std::fprintf(stderr, "[kindle] test: cover switch %d\n", e.second);
      coverTestLid = e.second != 0;
    }
    lid = coverTestLid != 0;
  } else {
    if (coverFd < 0) return -1;
    // The events only wake waitForInput(); the state comes from the kernel.
    input_event junk[16];
    while (read(coverFd, junk, sizeof(junk)) > 0) {
    }
    unsigned long swBits[SW_MAX / (sizeof(unsigned long) * 8) + 1] = {};
    if (ioctl(coverFd, EVIOCGSW(sizeof(swBits)), swBits) < 0) return -1;
    lid = testBit(swBits, SW_LID);
  }
  const int state = coverFromLid(lid, coverInverted);
  if (state != coverLast && coverLast >= 0 && debugTouch())
    std::fprintf(stderr, "[kindle] cover %s (SW_LID=%d)\n", state ? "closed" : "opened", lid ? 1 : 0);
  coverLast = state;
  return state;
}

bool hasPowerKey() {
  for (const KeyDevice& d : keyDevices)
    if (d.power) return true;
  return false;
}

bool waitForPowerPress(int timeoutMs) {
  std::vector<pollfd> fds;
  for (const KeyDevice& d : keyDevices)
    if (d.power) fds.push_back({d.fd, POLLIN, 0});
  if (fds.empty()) {
    usleep(static_cast<useconds_t>(timeoutMs) * 1000);
    return false;
  }
  if (::poll(fds.data(), fds.size(), timeoutMs) <= 0) return false;
  std::vector<Event> evs;
  pollKeys(evs);  // page keys pressed while asleep are dropped too
  // Drop touches that arrived while asleep.
  if (fd >= 0) {
    input_event junk[64];
    while (read(fd, junk, sizeof(junk)) > 0) {
    }
  }
  for (const Event& e : evs)
    if (e.type == Event::Type::PowerDown) return true;
  return false;
}

void waitForInput(int timeoutMs) {
  std::vector<pollfd> fds;
  if (fd >= 0) fds.push_back({fd, POLLIN, 0});
  for (const KeyDevice& d : keyDevices) fds.push_back({d.fd, POLLIN, 0});
  if (coverFd >= 0) fds.push_back({coverFd, POLLIN, 0});
  if (fds.empty()) {
    usleep(static_cast<useconds_t>(timeoutMs) * 1000);
    return;
  }
  ::poll(fds.data(), fds.size(), timeoutMs);
}

bool begin(Orientation defaults) {
  orient.swapAxes = envFlag("CPK_TOUCH_SWAP_XY", defaults.swapAxes);
  orient.mirrorX = envFlag("CPK_TOUCH_MIRROR_X", defaults.mirrorX);
  orient.mirrorY = envFlag("CPK_TOUCH_MIRROR_Y", defaults.mirrorY);
  pageKeysSwapped = envFlag("CPK_PAGE_KEYS_SWAP", false);
  openKeyDevices();
  // Kindle: no grab test on the power key any more. It only fed a log line,
  // and on the Paperwhite 4 (5.18.1, stock UI) start-up stopped right after
  // the power key was found (issue #10): never touch powerd's device.
  fd = openTouchDevice();
  if (fd < 0) {
    std::fprintf(stderr, "[kindle] no touchscreen found\n");
    return false;
  }
  // Keep touches away from the paused Kindle UI; it would replay them later.
  if (ioctl(fd, EVIOCGRAB, 1) < 0) std::perror("[kindle] EVIOCGRAB");
  grabPens();
  std::fprintf(stderr, "[kindle] touch transform: swap=%d mirrorX=%d mirrorY=%d\n",
               orient.swapAxes, orient.mirrorX, orient.mirrorY);
  return true;
}

void poll(std::vector<Event>& out) {
  pollKeys(out);
  // Tests: CPK_TEST_POWER_TAP_MS=<ms> delivers one quick power tap (press and
  // release in the same poll) that many ms after start.
  static long tapAt = [] {
    const char* v = std::getenv("CPK_TEST_POWER_TAP_MS");
    return v && *v ? std::atol(v) : -1L;
  }();
  static const long long startMs = nowMs();
  if (tapAt >= 0 && nowMs() - startMs >= tapAt) {
    tapAt = -1;
    std::fprintf(stderr, "[kindle] test: power tap\n");
    out.push_back({Event::Type::PowerDown});
    out.push_back({Event::Type::PowerUp});
  }
  // Tests: CPK_TEST_KEYS=<ms>:<code>[,<ms>:<code>...] taps key <code> (press
  // and release in the same poll) that many ms after start, through the same
  // path as a real key (109 = KEY_PAGEDOWN, 104 = KEY_PAGEUP).
  static std::vector<std::pair<long, int>> testKeys = [] {
    std::vector<std::pair<long, int>> keys;
    const char* v = std::getenv("CPK_TEST_KEYS");
    long ms = 0;
    int code = 0;
    int used = 0;
    while (v && std::sscanf(v, "%ld:%d%n", &ms, &code, &used) == 2) {
      keys.push_back({ms, code});
      v += used;
      if (*v != ',') break;
      ++v;
    }
    return keys;
  }();
  for (auto& k : testKeys) {
    if (k.first < 0 || nowMs() - startMs < k.first) continue;
    k.first = -1;
    std::fprintf(stderr, "[kindle] test: key %d tap\n", k.second);
    input_event e{};
    e.type = EV_KEY;
    e.code = static_cast<uint16_t>(k.second);
    e.value = 1;
    handleKey(e, out);
    e.value = 0;
    handleKey(e, out);
  }
  if (fd < 0) return;
  input_event evs[64];
  for (;;) {
    const ssize_t n = read(fd, evs, sizeof(evs));
    if (n <= 0) break;
    const size_t count = static_cast<size_t>(n) / sizeof(input_event);
    for (size_t i = 0; i < count; ++i) handle(evs[i], out);
  }
}

void end() {
  releasePens();
  for (const KeyDevice& d : keyDevices) {
    if (d.held) ioctl(d.fd, EVIOCGRAB, 0);
    close(d.fd);
  }
  keyDevices.clear();
  if (coverFd >= 0) {
    close(coverFd);
    coverFd = -1;
  }
  if (fd >= 0) {
    ioctl(fd, EVIOCGRAB, 0);
    close(fd);
    fd = -1;
  }
}

}  // namespace kindle_input
