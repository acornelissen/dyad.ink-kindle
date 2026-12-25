// Host test for the evdev gesture parser: feeds synthetic multitouch
// protocol-B streams into KindleInput.cpp and checks the emitted events.
// Build: g++ -std=c++17 -I../src kindle_input_test.cpp -o /tmp/kit && /tmp/kit
#include "../src/KindleInput.cpp"

#include <cassert>
#include <initializer_list>
#include <vector>
#include <cstdio>
#include <string>
#include <thread>

using namespace kindle_input;
using T = Event::Type;

static std::vector<Event> out;
static void ev(int type, int code, int value) {
  input_event e{};
  e.type = type;
  e.code = code;
  e.value = value;
  handle(e, out);
}
static void syn() { ev(EV_SYN, SYN_REPORT, 0); }
static void down(int slot, int id, int x, int y) {
  ev(EV_ABS, ABS_MT_SLOT, slot);
  ev(EV_ABS, ABS_MT_TRACKING_ID, id);
  ev(EV_ABS, ABS_MT_POSITION_X, x);
  ev(EV_ABS, ABS_MT_POSITION_Y, y);
}
static void move(int slot, int x, int y) {
  ev(EV_ABS, ABS_MT_SLOT, slot);
  ev(EV_ABS, ABS_MT_POSITION_X, x);
  ev(EV_ABS, ABS_MT_POSITION_Y, y);
}
static void up(int slot) {
  ev(EV_ABS, ABS_MT_SLOT, slot);
  ev(EV_ABS, ABS_MT_TRACKING_ID, -1);
}
static void reset() {
  out.clear();
  for (Slot& s : slots) s = Slot{};
  prevCount = 0;
  primarySlot = -1;
  multi = false;
  stPressed = false;
  typeA = false;
  pending = Contact{};
  frameCount = 0;
  frameReported = false;
}

// One contact of a panel without slots (type A).
static void contact(int id, int x, int y) {
  ev(EV_ABS, ABS_MT_TRACKING_ID, id);
  ev(EV_ABS, ABS_MT_POSITION_X, x);
  ev(EV_ABS, ABS_MT_POSITION_Y, y);
  ev(EV_SYN, SYN_MT_REPORT, 0);
}

int main() {
  absX.minimum = 0; absX.maximum = 1071;
  absY.minimum = 0; absY.maximum = 1447;
  multiTouch = true;

  // 1. Single tap -> Down, Up at the same spot.
  reset();
  down(0, 7, 535, 724); syn();
  up(0); syn();
  assert(out.size() == 2 && out[0].type == T::Down && out[1].type == T::Up);
  assert(std::fabs(out[0].u - 0.5f) < 0.01f && std::fabs(out[0].v - 0.5f) < 0.01f);
  std::puts("tap ok");

  // 2. Swipe -> Down, Moves, Up at the end point.
  reset();
  down(0, 8, 900, 700); syn();
  for (int x = 800; x >= 200; x -= 100) { move(0, x, 700); syn(); }
  up(0); syn();
  assert(out.front().type == T::Down && out.back().type == T::Up);
  assert(out.back().u < 0.2f);
  std::puts("swipe ok");

  // 3. Two-finger tap -> Down, Cancel, HomeTap (no page tap).
  reset();
  down(0, 9, 300, 700); syn();
  down(1, 10, 700, 700); syn();
  up(0); up(1); syn();
  assert(out.size() == 3 && out[0].type == T::Down && out[1].type == T::Cancel &&
         out[2].type == T::HomeTap);
  std::puts("two-finger tap ok");

  // 3b. Both fingers in the same frame -> HomeTap only.
  reset();
  down(0, 11, 300, 700); down(1, 12, 700, 700); syn();
  up(0); up(1); syn();
  assert(out.size() == 1 && out[0].type == T::HomeTap);
  std::puts("simultaneous two-finger tap ok");

  // 4. A long two-finger hold does nothing (no Home, no exit).
  reset();
  down(0, 13, 300, 700); down(1, 14, 700, 700); syn();
  multiStartMs = nowMs() - kHomeTapMaxMs - 10;  // held longer than a tap
  up(0); up(1); syn();
  assert(out.empty());
  std::puts("two-finger hold ok");

  // 4b. Panel without slots, frames as captured on a Basic 10th gen
  // (cyttsp5). One finger: an ordinary tap.
  reset();
  absX.maximum = 599;
  absY.maximum = 799;
  ev(EV_KEY, BTN_TOUCH, 1); contact(0, 323, 395); syn();
  contact(0, 323, 394); syn();
  ev(EV_KEY, BTN_TOUCH, 0); syn();
  assert(out.size() == 3 && out[0].type == T::Down && out[1].type == T::Move && out[2].type == T::Up);
  assert(std::fabs(out[2].u - 323.0f / 599) < 0.001f && std::fabs(out[2].v - 394.0f / 799) < 0.001f);
  std::puts("no slots: tap ok");

  // 4c. Two fingers in the same frame, then a frame with only a key change
  // (not a lift): one HomeTap, after the lift.
  out.clear();
  ev(EV_KEY, BTN_TOUCH, 1); contact(0, 233, 409); contact(1, 396, 397); syn();
  ev(EV_KEY, BTN_TOOL_DOUBLETAP, 1); syn();
  contact(0, 232, 409); contact(1, 391, 391); syn();
  assert(out.empty());
  ev(EV_KEY, BTN_TOOL_DOUBLETAP, 0); ev(EV_KEY, BTN_TOUCH, 0); syn();
  assert(out.size() == 1 && out[0].type == T::HomeTap);
  std::puts("no slots: two-finger tap ok");

  // 4d. Fingers that land and lift one after the other: still a HomeTap,
  // whichever finger stays down last, also if it is renumbered to id 0.
  for (int last = 0; last < 3; ++last) {
    reset();
    ev(EV_KEY, BTN_TOUCH, 1); contact(0, 217, 432); syn();
    contact(0, 217, 432); contact(1, 361, 376); syn();
    if (last == 0) contact(0, 219, 439); else contact(last == 1 ? 1 : 0, 361, 378);
    syn();
    ev(EV_KEY, BTN_TOUCH, 0); syn();
    assert(out.size() == 3 && out[0].type == T::Down && out[1].type == T::Cancel &&
           out[2].type == T::HomeTap);
  }
  std::puts("no slots: staggered two-finger tap ok");

  // 4e. Two fingers that slide are not a tap.
  reset();
  ev(EV_KEY, BTN_TOUCH, 1); contact(0, 217, 432); contact(1, 361, 376); syn();
  contact(0, 217, 532); contact(1, 361, 476); syn();
  ev(EV_KEY, BTN_TOUCH, 0); syn();
  assert(out.empty());
  std::puts("no slots: two-finger slide ok");

  // 4f. An empty SYN_MT_REPORT means no contacts: a lift without BTN_TOUCH.
  reset();
  contact(0, 323, 395); syn();
  ev(EV_SYN, SYN_MT_REPORT, 0); syn();
  assert(out.size() == 2 && out[0].type == T::Down && out[1].type == T::Up);
  std::puts("no slots: empty report lift ok");

  // 5. Mirror/swap transforms.
  reset();
  orient = {true, true, false};
  down(0, 15, 0, 1447); syn();  // raw x=0,y=max -> swap -> (1,0) -> mirrorX -> (0,0)
  assert(out[0].u < 0.01f && out[0].v < 0.01f);
  std::puts("transform ok");

  // 6. SYN_DROPPED mid-touch -> Cancel, state cleared.
  reset();
  orient = {};
  down(0, 16, 100, 100); syn();
  ev(EV_SYN, SYN_DROPPED, 0);
  assert(out.back().type == T::Cancel && prevCount == 0);
  std::puts("syn_dropped ok");
  // Device choice, with the Scribe's devices as its probe reported them:
  // the accelerometer and pen digitizer have ABS_X/ABS_Y but are not touch.
  {
    using kindle_input::DeviceKind;
    auto bits = [](std::initializer_list<int> on) {
      std::vector<unsigned long> v((KEY_MAX + 1) / (sizeof(unsigned long) * 8) + 1, 0);
      for (int b : on) v[b / (sizeof(unsigned long) * 8)] |= 1UL << (b % (sizeof(unsigned long) * 8));
      return v;
    };
    const auto none = bits({});
    // kx132-accel: ABS=1000007 (X, Y, Z, PRESSURE), no keys.
    assert(kindle_input::classifyDevice(bits({ABS_X, ABS_Y, ABS_Z, ABS_PRESSURE}).data(),
                                        none.data()) == DeviceKind::Other);
    // WacomDigitizer: ABS=f000003, keys 320 321 330 331 332.
    assert(kindle_input::classifyDevice(
               bits({ABS_X, ABS_Y, ABS_PRESSURE, ABS_DISTANCE, ABS_TILT_X, ABS_TILT_Y}).data(),
               bits({BTN_TOOL_PEN, BTN_TOOL_RUBBER, BTN_TOUCH, BTN_STYLUS, BTN_STYLUS2}).data()) ==
           DeviceKind::Other);
    // pt_mt: ABS=ee18000 0 (MT slot, major, x, y, tool type, tracking id,
    // pressure, distance), no keys.
    assert(kindle_input::classifyDevice(
               bits({ABS_MT_SLOT, ABS_MT_TOUCH_MAJOR, ABS_MT_POSITION_X, ABS_MT_POSITION_Y,
                     ABS_MT_TOOL_TYPE, ABS_MT_TRACKING_ID, ABS_MT_PRESSURE, ABS_MT_DISTANCE})
                   .data(),
               none.data()) == DeviceKind::MultiTouch);
    // A plain single-touch panel.
    assert(kindle_input::classifyDevice(bits({ABS_X, ABS_Y}).data(), bits({BTN_TOUCH}).data()) ==
           DeviceKind::SingleTouch);
  }
  std::puts("device choice ok");

  // Key devices, with the Oasis 3's as measured on the device: gpio-keys has
  // the page-turn buttons (104, 109); snvs-powerkey and max77796-key both
  // report KEY_POWER; the touchscreen and the hall sensor (EV_SW) have no
  // keys CrossPoint reads.
  {
    auto bits = [](std::initializer_list<int> on) {
      std::vector<unsigned long> v((KEY_MAX + 1) / (sizeof(unsigned long) * 8) + 1, 0);
      for (int b : on) v[b / (sizeof(unsigned long) * 8)] |= 1UL << (b % (sizeof(unsigned long) * 8));
      return v;
    };
    KeyRoles r = classifyKeys(bits({KEY_PAGEUP, KEY_PAGEDOWN}).data());
    assert(r.pageKeys && !r.power);
    r = classifyKeys(bits({KEY_POWER}).data());
    assert(r.power && !r.pageKeys);
    r = classifyKeys(bits({BTN_TOUCH}).data());
    assert(!r.power && !r.pageKeys);
    r = classifyKeys(bits({}).data());
    assert(!r.power && !r.pageKeys);
    r = classifyKeys(bits({KEY_POWER, KEY_PAGEDOWN}).data());
    assert(r.power && r.pageKeys);
  }
  std::puts("key device choice ok");

  // Key events: PAGEDOWN = next, PAGEUP = previous; swapped for the other
  // hand; auto-repeat ignored; power key unchanged.
  {
    auto key = [](int code, int value) {
      input_event e{};
      e.type = EV_KEY;
      e.code = code;
      e.value = value;
      handleKey(e, out);
    };
    out.clear();
    pageKeysSwapped = false;
    key(KEY_PAGEDOWN, 1); key(KEY_PAGEDOWN, 2); key(KEY_PAGEDOWN, 0);
    key(KEY_PAGEUP, 1); key(KEY_PAGEUP, 0);
    assert(out.size() == 4 && out[0].type == T::NextDown && out[1].type == T::NextUp &&
           out[2].type == T::PrevDown && out[3].type == T::PrevUp);
    out.clear();
    pageKeysSwapped = true;
    key(KEY_PAGEDOWN, 1); key(KEY_PAGEDOWN, 0);
    key(KEY_PAGEUP, 1); key(KEY_PAGEUP, 0);
    assert(out.size() == 4 && out[0].type == T::PrevDown && out[1].type == T::PrevUp &&
           out[2].type == T::NextDown && out[3].type == T::NextUp);
    pageKeysSwapped = false;
    out.clear();
    key(KEY_POWER, 1); key(KEY_POWER, 0); key(KEY_VOLUMEUP, 1);
    assert(out.size() == 2 && out[0].type == T::PowerDown && out[1].type == T::PowerUp);
    // One press reported by two devices (Oasis 3: snvs-powerkey and
    // max77796-key; PW4: snvs-powerkey and bd71827-power) counts once.
    out.clear();
    key(KEY_POWER, 1); key(KEY_POWER, 1); key(KEY_POWER, 0); key(KEY_POWER, 0);
    assert(out.size() == 2 && out[0].type == T::PowerDown && out[1].type == T::PowerUp);
    // A release with no press first is dropped; the next press still counts.
    out.clear();
    key(KEY_POWER, 0); key(KEY_POWER, 1); key(KEY_POWER, 0);
    assert(out.size() == 2 && out[0].type == T::PowerDown && out[1].type == T::PowerUp);
    // A lost release (across a sleep) does not swallow a later press: a
    // second press 500 ms or more after the first counts again.
    auto powerAt = [](int value, long sec, long usec) {
      input_event e{};
      e.type = EV_KEY;
      e.code = KEY_POWER;
      e.value = value;
      e.input_event_sec = sec;
      e.input_event_usec = usec;
      handleKey(e, out);
    };
    out.clear();
    powerAt(1, 100, 0);       // press, release never seen
    powerAt(1, 100, 499999);  // the other device, same press
    powerAt(1, 100, 500000);  // a new press
    powerAt(0, 100, 600000);
    assert(out.size() == 3 && out[0].type == T::PowerDown && out[1].type == T::PowerDown &&
           out[2].type == T::PowerUp);
  }
  std::puts("page keys ok");

  // Cover switch, with the Oasis 3's hall_sensor_disp as measured: EV_SW
  // only, switch bits "1" (SW_LID). Linux convention: SW_LID 1 = closed.
  {
    auto bits = [](std::initializer_list<int> on) {
      std::vector<unsigned long> v((KEY_MAX + 1) / (sizeof(unsigned long) * 8) + 1, 0);
      for (int b : on) v[b / (sizeof(unsigned long) * 8)] |= 1UL << (b % (sizeof(unsigned long) * 8));
      return v;
    };
    assert(isCoverSwitch(bits({EV_SYN, EV_SW}).data(), bits({SW_LID}).data()));
    // The touchscreen and the key devices have no switches.
    assert(!isCoverSwitch(bits({EV_SYN, EV_KEY, EV_ABS}).data(), bits({}).data()));
    // A switch device without the lid switch (e.g. a headphone jack).
    assert(!isCoverSwitch(bits({EV_SYN, EV_SW}).data(), bits({SW_HEADPHONE_INSERT}).data()));
    assert(coverFromLid(true, false) == 1 && coverFromLid(false, false) == 0);
    assert(coverFromLid(true, true) == 0 && coverFromLid(false, true) == 1);
  }
  std::puts("cover switch choice ok");

  // Level mode (CPK_COVER_LEVEL=1) through the test hook, which feeds the
  // same state as the device: closed at once, open after 100 ms; read once
  // per process. (Level mode was the only mode before edge mode became the
  // default; these are the earlier assertions with CPK_COVER_LEVEL=1 added.)
  {
    assert(coverState() == -1);  // nothing opened yet: no cover
    setenv("CPK_COVER_LEVEL", "1", 1);
    setenv("CPK_TEST_COVER", "0:1,100:0", 1);
    setenv("CPK_TEST_COVER_AFTER_WAKE", "5:1", 1);
    assert(openCover());
    // Not replayed after the wake restart; the after-wake events are used instead.
    assert(std::string(std::getenv("CPK_TEST_COVER")) == "5:1");
    assert(std::getenv("CPK_TEST_COVER_AFTER_WAKE") == nullptr);
    assert(!coverEdgeMode());
    assert(coverState() == 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    assert(coverState() == 0);
    coverInverted = true;  // CPK_COVER_INVERT=1: SW_LID 0 now means closed
    assert(coverState() == 1);
    coverInverted = false;
    assert(openCover() && coverState() == 0);  // a second call opens nothing new
    assert(coverEvents() == 0);                // level mode has no edge events
    unsetenv("CPK_COVER_LEVEL");
  }
  std::puts("cover level mode ok");

  // Edge mode (the default): each SW_LID event is one close or open, whatever
  // its value; events within kCoverDebounceMs of the last one that counted
  // (or of a wake) are bounce. Times come from the test schedule.
  {
    auto schedule = [](std::vector<std::pair<long, int>> events) {
      coverLevel = false;
      coverTestEvents = std::move(events);
      coverTestStart = nowMs();
      coverActed = false;
    };
    auto waitMs = [](int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };
    assert(kCoverDebounceMs == 1000);

    schedule({{0, 1}});
    assert(coverEdgeMode() && coverState() == -1);  // no state in edge mode
    assert(coverEvents() == 1);                     // a close while awake: counts
    assert(coverEvents() == 0);                     // read once

    // Stale or inverted values make no difference: "open" twice is two moves.
    schedule({{0, 0}, {1100, 0}});
    assert(coverEvents() == 1);
    waitMs(1150);
    assert(coverEvents() == 1);
    coverInverted = true;  // CPK_COVER_INVERT does nothing in edge mode
    schedule({{0, 1}});
    assert(coverEvents() == 1);
    coverInverted = false;

    // Bounce: one close that chatters for 300 ms counts once; a real open
    // after the debounce time counts again.
    schedule({{0, 1}, {100, 0}, {300, 1}, {1300, 0}});
    waitMs(350);
    assert(coverEvents() == 1);
    waitMs(1000);
    assert(coverEvents() == 1);

    // Just woke: an event within the debounce time is bounce from the wake,
    // a later one (inside the 3 s where power presses are ignored) counts.
    schedule({{200, 1}, {1200, 0}});
    coverWoke();
    waitMs(250);
    assert(coverEvents() == 0);
    waitMs(1000);
    assert(coverEvents() == 1);
  }
  std::puts("cover edge mode ok");

  // The debounce time and the device kept across the wake restart
  // (CPK_COVER_KEEP=<fd>:<ms>); anything malformed is ignored.
  {
    int f = 0;
    unsigned long ms = 0;
    char v[64];
    const unsigned long now = nowMs();
    std::snprintf(v, sizeof(v), "7:%lu", now - 100);
    setenv("CPK_COVER_KEEP", v, 1);
    readKeptCover(f, ms);
    assert(f == 7 && ms == now - 100 && std::getenv("CPK_COVER_KEEP") == nullptr);
    std::snprintf(v, sizeof(v), "-1:%lu", now - 100);
    setenv("CPK_COVER_KEEP", v, 1);
    readKeptCover(f, ms);
    assert(f == -1 && ms == now - 100);  // test hook: no device, time kept
    std::snprintf(v, sizeof(v), "2:%lu", now + 60000);  // stderr; a future time
    setenv("CPK_COVER_KEEP", v, 1);
    readKeptCover(f, ms);
    assert(f == -1 && ms == 0);
    for (const char* bad : {"abc", "7", "7:", "7:12x", ":5", ""}) {
      setenv("CPK_COVER_KEEP", bad, 1);
      readKeptCover(f, ms);
      assert(f == -1 && ms == 0);
    }
    // keepCoverForRestart (test hook: no descriptor) passes the time on.
    coverWoke();
    keepCoverForRestart();
    readKeptCover(f, ms);
    assert(f == -1 && ms == coverActedMs);
  }
  std::puts("cover kept across restart ok");
  std::puts("ALL PASS");
}
