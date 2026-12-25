#include "KindleInput.h"

#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

#include "KindleFlip.h"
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
// Quiet while a keyboard shows (setQuiet): contacts there spell out what is
// typed, a password included.
std::atomic<bool> quiet{false};
bool debugTouch() {
  static const bool on = std::getenv("CPK_DEBUG_TOUCH") != nullptr;
  return on && !quiet.load(std::memory_order_relaxed);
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
bool pageKeysFlipped = false;  // the Kindle is turned round (setPageKeysFlipped)
bool pageKeysFound = false;    // a page-turn key device was opened (hasPageKeys)
input_absinfo absX{}, absY{};
bool multiTouch = false;
Orientation orient;

Slot slots[kMaxSlots];
int currentSlot = 0;
bool stPressed = false;  // single-touch BTN_TOUCH state

// Kindle (chamnit/crosspoint-kindle 276852d): older multitouch protocol without slots ("type A", e.g. the
// cyttsp5 panel of the Basic 10th gen): every frame lists all contacts, each
// ended by SYN_MT_REPORT. Recognized by the first SYN_MT_REPORT, which slot
// drivers never send. Contacts are copied to the slots at SYN_REPORT.
struct Contact {
  bool hasPos = false;
  int id = -1;
  int x = 0, y = 0;
  int tool = 0;
};
bool typeA = false;
Contact pending;               // the contact being received
Contact frame[kMaxSlots];      // contacts completed in this frame
int frameCount = 0;
bool frameReported = false;    // SYN_MT_REPORT seen in this frame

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

// Type A: make the slots match the contacts listed in this frame.
void applyTypeAFrame() {
  // A frame without any SYN_MT_REPORT carries only keys, not a lift: the
  // cyttsp5 sends BTN_TOOL_DOUBLETAP that way with both fingers still down.
  if (frameReported) {
    // Finger ids may be renumbered when a finger joins or lifts: measure
    // movement from here on, or the other finger's position looks like a move.
    if (frameCount != activeCount())
      for (Slot& s : slots) s.startU = -1;
    bool seen[kMaxSlots] = {};
    for (int i = 0; i < frameCount; ++i) {
      const Contact& c = frame[i];
      const int n = c.id >= 0 && c.id < kMaxSlots ? c.id : i;
      Slot& s = slots[n];
      if (!s.active) s.startU = -1;  // filled by onFrame()
      s.active = true;
      s.x = c.x;
      s.y = c.y;
      s.tool = c.tool;
      seen[n] = true;
    }
    for (int i = 0; i < kMaxSlots; ++i)
      if (!seen[i]) slots[i].active = false;
  }
  pending = Contact{};
  frameCount = 0;
  frameReported = false;
}

void handle(const input_event& ev, std::vector<Event>& out) {
  if (ev.type == EV_ABS) {
    switch (ev.code) {
      case ABS_MT_TRACKING_ID: pending.id = ev.value; break;
      case ABS_MT_POSITION_X: pending.x = ev.value; pending.hasPos = true; break;
      case ABS_MT_POSITION_Y: pending.y = ev.value; pending.hasPos = true; break;
      case ABS_MT_TOOL_TYPE: pending.tool = ev.value; break;
      default: break;
    }
    if (typeA) return;  // the slots are filled at SYN_REPORT
  }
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
    if (ev.code == SYN_MT_REPORT) {
      if (!typeA) {
        typeA = true;
        std::fprintf(stderr, "[kindle] touch: contacts without slots (SYN_MT_REPORT)\n");
      }
      frameReported = true;
      if (pending.hasPos && frameCount < kMaxSlots) frame[frameCount++] = pending;
      pending = Contact{};
    } else if (ev.code == SYN_REPORT) {
      if (typeA) applyTypeAFrame();
      pending = Contact{};
      onFrame(out);
    } else if (ev.code == SYN_DROPPED) {
      for (Slot& s : slots) s.active = false;
      pending = Contact{};
      frameCount = 0;
      frameReported = false;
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
// CPK_POWERD_SLEEP=1 from the framework launcher (never on a bare system).
bool powerdSleep() {
  static const bool on = [] {
    const char* v = std::getenv("CPK_POWERD_SLEEP");
    const bool set = v && std::strcmp(v, "1") == 0 && !kindle_system::bare();
    if (set) std::fprintf(stderr, "[kindle] power key left to powerd (CPK_POWERD_SLEEP=1)\n");
    return set;
  }();
  return on;
}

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
    // KOReader-style mode (CPK_KINDLE_MODE=koreader, the launcher sets
    // CPK_POWERD_SLEEP=1): powerd owns the power button, so its devices are
    // not read; page keys still are. With no power key, powerdOwnsSleep()
    // (HalGPIO.cpp) is true and CrossPoint sleeps through powerd's events.
    const bool hasPower = roles.power;
    if (powerdSleep()) roles.power = false;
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
      const bool grab = !hasPower || kindle_system::bare();
      std::fprintf(stderr, "[kindle] page keys: %s (%s)%s%s\n", path.c_str(), name,
                   grab ? ", held" : "", pageKeysSwapped ? ", swapped" : "");
      held = grab && ioctl(f, EVIOCGRAB, 1) == 0;
      if (grab && !held) std::perror("[kindle] page keys EVIOCGRAB");
    }
    keyDevices.push_back({f, roles.power, held});
    if (roles.pageKeys) pageKeysFound = true;
  }
  bool power = false;
  for (const KeyDevice& d : keyDevices) power = power || d.power;
  if (!power) std::fprintf(stderr, "[kindle] no power key device found\n");
}

// One key event: the power key, or a page-turn button (KEY_PAGEDOWN = next
// page unless CPK_PAGE_KEYS_SWAP=1; the Kindle turned round swaps them
// again). Auto-repeat of page keys is ignored.
// One press seen on several devices counts once: a second "down" within
// kDuplicatePressUs (event time) of the first, with no release between, is
// the same press. Later than that it counts again, so a release lost across
// a sleep cannot swallow the next press.
bool powerDown = false;
long long powerDownUs = 0;
constexpr long long kDuplicatePressUs = 500000;

long long eventUs(const input_event& e) {
  return static_cast<long long>(e.input_event_sec) * 1000000 + e.input_event_usec;
}

void handleKey(const input_event& e, std::vector<Event>& out) {
  if (e.type != EV_KEY) return;
  if (e.code == KEY_POWER) {
    // Logged so a missed press shows up in crosspoint.log.
    std::fprintf(stderr, "[kindle] power key %s\n",
                 e.value == 1 ? "down" : e.value == 0 ? "up" : "repeat");
    // Every KEY_POWER device is read, and some Kindles report one press on
    // two (Oasis 3: snvs-powerkey and max77796-key; PW4: snvs-powerkey and
    // bd71827-power): pass it on once (from chamnit/crosspoint-kindle 0f48ffa).
    if (e.value == 1) {
      const long long at = eventUs(e);
      if (powerDown && at >= powerDownUs && at - powerDownUs < kDuplicatePressUs) return;
      powerDown = true;
      powerDownUs = at;
      out.push_back({Event::Type::PowerDown});
    } else if (e.value == 0 && powerDown) {
      powerDown = false;
      out.push_back({Event::Type::PowerUp});
    }
    return;
  }
  if ((e.code != KEY_PAGEUP && e.code != KEY_PAGEDOWN) || e.value == 2) return;
  const bool next = kindle_flip::keyIsNext(e.code == KEY_PAGEDOWN, pageKeysSwapped, pageKeysFlipped);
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

// Cover switch (openCover, coverState, coverEvents). Not grabbed: powerd
// reads it under the Kindle framework, and on a bare system nothing else does.
int coverFd = -1;
bool coverFound = false;
bool coverLevel = false;     // CPK_COVER_LEVEL=1: use the reported state
bool coverInverted = false;  // CPK_COVER_INVERT=1 (level mode): SW_LID 1 = open
int coverLast = -1;          // last state reported, for the debug log
// Edge mode: the event times are CLOCK_MONOTONIC (as nowMs()) when the
// device accepted EVIOCSCLOCKID, else the time they were read.
bool coverMonotonic = false;
bool coverActed = false;     // an event counted, or the Kindle woke
unsigned long coverActedMs = 0;
// CPK_TEST_COVER: (ms after openCover, SW_LID value), and the value so far.
bool coverTesting = false;
std::vector<std::pair<long, int>> coverTestEvents;
unsigned long coverTestStart = 0;
int coverTestLid = 0;

bool isCoverSwitch(const unsigned long* evBits, const unsigned long* swBits) {
  return testBit(evBits, EV_SW) && testBit(swBits, SW_LID);
}

bool fdIsCoverSwitch(int f) {
  unsigned long evBits[EV_MAX / (sizeof(unsigned long) * 8) + 1] = {};
  unsigned long swBits[SW_MAX / (sizeof(unsigned long) * 8) + 1] = {};
  return ioctl(f, EVIOCGBIT(0, sizeof(evBits)), evBits) >= 0 &&
         ioctl(f, EVIOCGBIT(EV_SW, sizeof(swBits)), swBits) >= 0 && isCoverSwitch(evBits, swBits);
}

// 1 = closed, 0 = open, from the SW_LID value.
int coverFromLid(bool lid, bool inverted) { return lid != inverted ? 1 : 0; }

// The kernel's SW_LID value, or -1. For the start-up log only in edge mode.
int reportedLid(int f) {
  unsigned long swBits[SW_MAX / (sizeof(unsigned long) * 8) + 1] = {};
  if (ioctl(f, EVIOCGSW(sizeof(swBits)), swBits) < 0) return -1;
  return testBit(swBits, SW_LID) ? 1 : 0;
}

unsigned long eventMs(const input_event& e) {
#ifdef input_event_sec
  return static_cast<unsigned long>(e.input_event_sec) * 1000UL + e.input_event_usec / 1000;
#else
  return static_cast<unsigned long>(e.time.tv_sec) * 1000UL + e.time.tv_usec / 1000;
#endif
}

// Edge mode: one SW_LID event at `atMs`. True if it counts.
bool takeCoverEvent(int value, unsigned long atMs) {
  const long since = static_cast<long>(atMs - coverActedMs);
  const bool bounce = coverActed && since < static_cast<long>(kCoverDebounceMs);
  if (debugTouch()) {
    if (bounce)
      std::fprintf(stderr, "[kindle] cover event (SW_LID=%d): ignored, %ld ms after the last\n",
                   value, since);
    else
      std::fprintf(stderr, "[kindle] cover event (SW_LID=%d): counted\n", value);
  }
  if (bounce) return false;
  coverActed = true;
  coverActedMs = atMs;
  return true;
}

// CPK_COVER_KEEP=<fd>:<ms> from the process before the wake restart: the
// cover device it kept open (-1 = none) and its debounce time (0 = none).
// Read once and cleared. Anything malformed is ignored.
void readKeptCover(int& keptFd, unsigned long& keptMs) {
  keptFd = -1;
  keptMs = 0;
  const char* v = std::getenv("CPK_COVER_KEEP");
  if (!v || !*v) return;
  char* end = nullptr;
  errno = 0;
  const long f = std::strtol(v, &end, 10);
  if (errno == 0 && end != v && *end == ':') {
    const char* msText = end + 1;
    const unsigned long ms = std::strtoul(msText, &end, 10);
    if (errno == 0 && end != msText && *end == 0) {
      keptFd = f > STDERR_FILENO && f < 65536 ? static_cast<int>(f) : -1;
      // Only a time in the last minute (the restart takes seconds).
      const unsigned long now = nowMs();
      keptMs = ms > 0 && ms <= now && now - ms < 60000 ? ms : 0;
    }
  }
  unsetenv("CPK_COVER_KEEP");
}

}  // namespace

bool openCover() {
  static bool tried = false;
  if (tried) return coverFound;
  tried = true;
  coverLevel = envFlag("CPK_COVER_LEVEL", false);
  coverInverted = envFlag("CPK_COVER_INVERT", false);
  int keptFd = -1;
  unsigned long keptMs = 0;
  readKeptCover(keptFd, keptMs);
  if (!coverLevel && keptMs > 0) {
    coverActed = true;
    coverActedMs = keptMs;
  }
  const char* mode = coverLevel ? "level mode (CPK_COVER_LEVEL=1)"
                                : "edge mode (each change: awake = sleep, asleep = wake)";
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
    // Not again after the wake restart (it would close the cover again),
    // unless the test gave events for that process.
    unsetenv("CPK_TEST_COVER");
    if (const char* after = std::getenv("CPK_TEST_COVER_AFTER_WAKE"); after && *after) {
      setenv("CPK_TEST_COVER", after, 1);
      unsetenv("CPK_TEST_COVER_AFTER_WAKE");
    }
    coverTesting = true;
    coverFound = true;
    coverTestStart = nowMs();
    if (coverLevel) {
      coverLast = coverState();
      std::fprintf(stderr, "[kindle] cover: test events (CPK_TEST_COVER), %s%s, %s\n", mode,
                   coverInverted ? ", inverted" : "", coverLast == 1 ? "closed" : "open");
    } else {
      std::fprintf(stderr, "[kindle] cover: test events (CPK_TEST_COVER), %s\n", mode);
    }
    return true;
  }
  for (int i = -1; i < 16; ++i) {
    // The device kept open across the wake restart first, then a search.
    int f = -1;
    std::string path;
    if (i < 0) {
      if (keptFd < 0 || fcntl(keptFd, F_GETFD) < 0 || !fdIsCoverSwitch(keptFd)) continue;
      f = keptFd;
      fcntl(f, F_SETFD, FD_CLOEXEC);
      path = "kept across the wake restart";
    } else {
      path = "/dev/input/event" + std::to_string(i);
      f = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
      if (f < 0) continue;
      if (!fdIsCoverSwitch(f)) {
        close(f);
        continue;
      }
    }
    char name[128] = "?";
    ioctl(f, EVIOCGNAME(sizeof(name)), name);
    coverFd = f;
    coverFound = true;
    if (coverLevel) {
      coverLast = coverState();
      std::fprintf(stderr, "[kindle] cover: %s (%s), SW_LID%s, %s, %s\n", path.c_str(), name,
                   coverInverted ? " inverted" : "", mode,
                   coverLast == 1 ? "closed" : coverLast == 0 ? "open" : "state unknown");
    } else {
      int clock = CLOCK_MONOTONIC;
      coverMonotonic = ioctl(f, EVIOCSCLOCKID, &clock) == 0;
      std::fprintf(stderr, "[kindle] cover: %s (%s), SW_LID, %s; reported SW_LID=%d (not used)\n",
                   path.c_str(), name, mode, reportedLid(f));
    }
    return true;
  }
  return false;
}

bool coverEdgeMode() { return coverFound && !coverLevel; }

int coverState() {
  if (!coverFound || !coverLevel) return -1;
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
    const int reported = reportedLid(coverFd);
    if (reported < 0) return -1;
    lid = reported == 1;
  }
  const int state = coverFromLid(lid, coverInverted);
  if (state != coverLast && coverLast >= 0 && debugTouch())
    std::fprintf(stderr, "[kindle] cover %s (SW_LID=%d)\n", state ? "closed" : "opened", lid ? 1 : 0);
  coverLast = state;
  return state;
}

int coverEvents() {
  if (!coverEdgeMode()) return 0;
  int counted = 0;
  if (coverTesting) {
    for (auto& e : coverTestEvents) {
      if (e.first < 0 || nowMs() - coverTestStart < static_cast<unsigned long>(e.first)) continue;
      const unsigned long at = coverTestStart + static_cast<unsigned long>(e.first);
      e.first = -1;
      std::fprintf(stderr, "[kindle] test: cover switch %d\n", e.second);
      if (takeCoverEvent(e.second, at)) ++counted;
    }
    return counted;
  }
  if (coverFd < 0) return 0;
  input_event evs[16];
  for (;;) {
    const ssize_t n = read(coverFd, evs, sizeof(evs));
    if (n <= 0) break;
    const unsigned long readAt = nowMs();
    for (size_t i = 0; i < static_cast<size_t>(n) / sizeof(input_event); ++i) {
      if (evs[i].type != EV_SW || evs[i].code != SW_LID) continue;
      if (takeCoverEvent(evs[i].value, coverMonotonic ? eventMs(evs[i]) : readAt)) ++counted;
    }
  }
  return counted;
}

void coverWoke() {
  if (!coverEdgeMode()) return;
  coverActed = true;
  coverActedMs = nowMs();
}

void keepCoverForRestart() {
  if (!coverEdgeMode()) return;
  // Without close-on-exec the descriptor stays open in the restarted
  // process; events queued in it (a close during the restart) stay queued.
  if (coverFd >= 0) fcntl(coverFd, F_SETFD, 0);
  char value[48];
  std::snprintf(value, sizeof(value), "%d:%lu", coverFd, coverActed ? coverActedMs : 0UL);
  setenv("CPK_COVER_KEEP", value, 1);
}

bool hasPageKeys() { return pageKeysFound; }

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

void waitForInput(int timeoutMs) { waitForInputOr(-1, timeoutMs); }

void waitForInputOr(int extraFd, int timeoutMs) {
  std::vector<pollfd> fds;
  if (fd >= 0) fds.push_back({fd, POLLIN, 0});
  if (extraFd >= 0) fds.push_back({extraFd, POLLIN, 0});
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
  // Tests: CPK_TEST_TOUCH=<ms>:<u>:<v>[,...] puts one finger down that many
  // ms after start at panel point (u, v), each 0..1 as the touch controller
  // would report it (before any flip), and lifts it 100 ms later, through
  // the same path as a real touch (HalGPIO's flip and panel mapping).
  struct TestTouch {
    long at;
    float u, v;
    int stage;  // 0 waiting, 1 down, 2 done
  };
  static std::vector<TestTouch> testTouches = [] {
    std::vector<TestTouch> touches;
    const char* v = std::getenv("CPK_TEST_TOUCH");
    long ms = 0;
    float u = 0, w = 0;
    int used = 0;
    while (v && std::sscanf(v, "%ld:%f:%f%n", &ms, &u, &w, &used) == 3) {
      if (ms >= 0 && u >= 0.0f && u <= 1.0f && w >= 0.0f && w <= 1.0f)
        touches.push_back({ms, u, w, 0});
      v += used;
      if (*v != ',') break;
      ++v;
    }
    return touches;
  }();
  for (auto& t : testTouches) {
    const long elapsed = static_cast<long>(nowMs() - startMs);
    if (t.stage == 0 && elapsed >= t.at) {
      t.stage = 1;
      std::fprintf(stderr, "[kindle] test: touch down at %.4f,%.4f\n", t.u, t.v);
      out.push_back({Event::Type::Down, t.u, t.v});
    } else if (t.stage == 1 && elapsed >= t.at + 100) {
      t.stage = 2;
      out.push_back({Event::Type::Up, t.u, t.v});
    }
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

void setPageKeysFlipped(bool flipped) { pageKeysFlipped = flipped; }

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

void setQuiet(bool on) { quiet.store(on, std::memory_order_relaxed); }

}  // namespace kindle_input
