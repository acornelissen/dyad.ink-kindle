// Host test for the evdev gesture parser: feeds synthetic multitouch
// protocol-B streams into KindleInput.cpp and checks the emitted events.
// Build: g++ -std=c++17 -I../src kindle_input_test.cpp -o /tmp/kit && /tmp/kit
#include "../src/KindleInput.cpp"

#include <cassert>
#include <initializer_list>
#include <vector>
#include <cstdio>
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

  // Cover state through the test hook, which feeds the same state as the
  // device: closed at once, open after 100 ms; read once per process.
  {
    assert(coverState() == -1);  // nothing opened yet: no cover
    setenv("CPK_TEST_COVER", "0:1,100:0", 1);
    assert(openCover());
    assert(std::getenv("CPK_TEST_COVER") == nullptr);  // not replayed after the wake restart
    assert(coverState() == 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    assert(coverState() == 0);
    coverInverted = true;  // CPK_COVER_INVERT=1: SW_LID 0 now means closed
    assert(coverState() == 1);
    coverInverted = false;
    assert(openCover() && coverState() == 0);  // a second call opens nothing new
  }
  std::puts("cover state ok");
  std::puts("ALL PASS");
}
