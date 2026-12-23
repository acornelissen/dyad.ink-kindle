// Input for the Kindle build. Originally the simulator's SDL keyboard/mouse
// HAL; on the Kindle there is no SDL (KindleSdlCompat.h stubs it) and input
// comes from the touchscreen and power key (KindleInput.cpp) and the cover
// sensor. Kindle additions, all marked "Kindle:" or kindle*():
//   - touch: panel -> firmware coordinates, the menus' left-strip Back,
//     two-finger tap = Home (KindleInput.cpp);
//   - power key and cover = sleep; kernel suspend and wake
//     (kindleSleepUntilWake);
//   - the idle main-loop wait (kindleIdleWait) and the power log hooks;
//   - bare Oasis 3: the 180-degree auto flip (setUpAutoFlip, pollAutoFlip);
//   - bare: Maintenance access runs in the background (kindle_maint::poll)
//     and is turned off before every sleep (startDeepSleep); so does the
//     reader's own Wi-Fi link (kindle_link::poll, downBeforeLeaving), which
//     also goes on the firmware's restart (kindleRadioOffForRestart);
//   - the charger state (isUsbConnected, Oasis 3) and, bare, the battery
//     check after every resume and in the sleep-screen wait
//     (KindleBatteryWatch.cpp; the frame loop's check is in simulator_main);
//   - hooks the patched firmware calls: kindleSetActivity, kindleRequestExit,
//     and on a bare system kindleBare, kindleRequestRestart,
//     kindleRequestBootStock, kindleUsbTransfer, kindleRequestUsbTransfer,
//     kindleRestartKindle, kindleRequestKindleRestart.
// The simulator's scripted input (CROSSPOINT_SIM_INPUT_SCRIPT) is kept for
// tests run under qemu.

#include "HalGPIO.h"

#include <BoardConfig.h>
#include <GfxRenderer.h>
#include "KindleBatteryWatch.h"
#include "KindleCoverGpio.h"
#include "KindleFlip.h"
#include "KindleWake.h"
#include "KindleInput.h"
#include "KindleLink.h"
#include "KindleServe.h"
#include "KindleMaintAccess.h"
#include "KindleNet.h"
#include "KindlePowerLog.h"
#include "KindleScreen.h"
#include "KindleSdlCompat.h"
#include "KindleSuspend.h"
#include "KindleSystem.h"
#include "KindleWifi.h"

#include <algorithm>
#include <sched.h>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <regex>
#include <string>
#include <vector>
#include <ctime>

#include <glob.h>
#include <unistd.h>

#include "HalDisplay.h"
#include "KindleGeometry.h"
#include "SimLog.h"
#include "SimulatorLifecycle.h"

// Defined in HalDisplay.cpp — set here so all SDL event polling lives in one
// place.
extern std::atomic<bool> quitRequested;
extern GfxRenderer renderer;
// Defined in HalDisplay.cpp: saves the next presented frame to `path`.
void scheduleSimulatorScreenshot(const std::string &path);

void kindleTouchUp(float nx, float ny);  // below; shared by real and scripted taps
static bool readerActive = false;    // see kindleSetActivity()
static bool homeActive = false;      // see kindleSetActivity()
static bool backStripOff = false;    // see kindleSetActivity()
static bool backStripClearBottom = false;  // see kindleSetActivity()
static bool keyboardActive = false;

// Desktop simulator keyboard mapping (kept from the simulator; the Kindle
// has no keyboard, so these only matter for SDL stubs and scripted KEY input):
//   BTN_BACK    (0) → Escape
//   BTN_CONFIRM (1) → Return
//   BTN_LEFT    (2) → Left arrow
//   BTN_RIGHT   (3) → Right arrow
//   BTN_UP      (4) → Up arrow
//   BTN_DOWN    (5) → Down arrow
//   BTN_POWER   (6) → P
//   Simulator sleep shortcut → S

static constexpr int NUM_BUTTONS = 7;
static constexpr SDL_Scancode SIMULATOR_SLEEP_SCANCODE = SDL_SCANCODE_S;
static constexpr SDL_Scancode HOME_KEY_SCANCODE = SDL_SCANCODE_H;
static constexpr SDL_Scancode SLIDE_SWITCH_SCANCODE = SDL_SCANCODE_T;
// Kindle (300 ppi panel): a finger may drift up to ~4 mm and still count as
// a tap; a swipe must travel at least ~5 mm.
static constexpr int TOUCH_TAP_SLOP_PX = 48;
static constexpr int TOUCH_SWIPE_MIN_PX = 60;
// Kindle: 700 ms rejected slow, deliberate pulls (e.g. the frontlight
// pull-down); a finger on a 6" panel often takes longer.
static constexpr unsigned long TOUCH_SWIPE_MAX_MS = 1500;
static constexpr unsigned long TOUCH_LONG_PRESS_MS = 500;
static constexpr unsigned long HOME_KEY_LONG_PRESS_MS = 700;

static const SDL_Scancode buttonScancode[NUM_BUTTONS] = {
    SDL_SCANCODE_ESCAPE, // BTN_BACK
    SDL_SCANCODE_RETURN, // BTN_CONFIRM
    SDL_SCANCODE_LEFT,   // BTN_LEFT
    SDL_SCANCODE_RIGHT,  // BTN_RIGHT
    SDL_SCANCODE_UP,     // BTN_UP
    SDL_SCANCODE_DOWN,   // BTN_DOWN
    SDL_SCANCODE_P,      // BTN_POWER
};

static bool pressedThisFrame[NUM_BUTTONS] = {};
static bool releasedThisFrame[NUM_BUTTONS] = {};
static unsigned long buttonPressTime[NUM_BUTTONS] = {};
static bool syntheticButtonDown[NUM_BUTTONS] = {};
static bool simulatorSleepRequested = false;
static bool coverButtonDown[NUM_BUTTONS] = {};
static bool capacitivePagePressedThisFrame = false;
// Kindle: page-turn buttons (see pageKeyDown).
static unsigned long pageKeyPressFrame[NUM_BUTTONS] = {};
static bool pageKeyReleasePending[NUM_BUTTONS] = {};

namespace {

struct TouchState {
  bool down = false;
  bool pressedThisFrame = false;
  bool releasedThisFrame = false;
  bool movedBeyondTapSlop = false;
  bool longPressThisFrame = false;
  bool longPressFired = false;
  bool suppressed = false;
  bool activityThisFrame = false;
  float startNx = 0.0f;
  float startNy = 0.0f;
  float currentNx = 0.0f;
  float currentNy = 0.0f;
  unsigned long pressedAt = 0;
  unsigned long lastHeldMs = 0;
};

TouchState touchState;
bool homeKeyDown = false;
bool homeKeyPressedThisFrame = false;
bool homeKeyTappedThisFrame = false;
bool homeKeyLongPressedThisFrame = false;
bool homeKeyLongFired = false;
unsigned long homeKeyPressedAt = 0;
bool toggleSwitchOn = false;

void setToggleSwitch(bool on) {
  if (BoardConfig::ACTIVE.input.toggleSwitch < 0)
    return;
  toggleSwitchOn = on;
}

enum class SyntheticAction {
  KeyDown,
  KeyUp,
  CoverDown,
  CoverUp,
  TouchDown,
  TouchUp,
  HomeDown,
  HomeUp,
  SwitchOn,
  SwitchOff,
  Sleep,
  Quit,
  Wait,
  Screenshot
};

struct SyntheticEvent {
  unsigned long atMs;
  SyntheticAction action;
  int button = -1;
  float logicalNx = 0.0f;
  float logicalNy = 0.0f;
  bool handled = false;
  // Each WAIT starts a new segment; atMs counts from the segment start.
  size_t segment = 0;
  std::string text{}; // WAIT pattern or SHOT path
  std::regex pattern{};
  unsigned long waitingSinceMs = 0;
};

std::vector<SyntheticEvent> syntheticEvents;
bool syntheticEventsInitialized = false;
// millis() when each script segment started; segment 0 starts at boot.
std::vector<long> segmentStartMs;
// Start of the last scripted input, so WAIT also sees lines it caused.
unsigned long lastInputMs = 0;
unsigned long waitTimeoutMs = 30000;

float clamp01(float value) { return std::max(0.0f, std::min(1.0f, value)); }

bool isPortraitOrientation() {
  const auto o = renderer.getOrientation();
  return o == GfxRenderer::Portrait || o == GfxRenderer::PortraitInverted;
}

int orientedPanelWidth() {
  return isPortraitOrientation() ? kindle_geometry::get().height
                                 : kindle_geometry::get().width;
}

int orientedPanelHeight() {
  return isPortraitOrientation() ? kindle_geometry::get().width
                                 : kindle_geometry::get().height;
}

void logicalToPanelNormalized(float logicalNx, float logicalNy, float &panelNx,
                              float &panelNy) {
  const int logicalWidth = orientedPanelWidth();
  const int logicalHeight = orientedPanelHeight();
  const int lx = static_cast<int>(clamp01(logicalNx) *
                                  static_cast<float>(logicalWidth - 1));
  const int ly = static_cast<int>(clamp01(logicalNy) *
                                  static_cast<float>(logicalHeight - 1));

  int physicalX = 0;
  int physicalY = 0;
  switch (renderer.getOrientation()) {
  case GfxRenderer::Portrait:
    physicalX = ly;
    physicalY = kindle_geometry::get().height - 1 - lx;
    break;
  case GfxRenderer::PortraitInverted:
    physicalX = kindle_geometry::get().width - 1 - ly;
    physicalY = lx;
    break;
  case GfxRenderer::LandscapeClockwise:
    physicalX = kindle_geometry::get().width - 1 - lx;
    physicalY = kindle_geometry::get().height - 1 - ly;
    break;
  case GfxRenderer::LandscapeCounterClockwise:
  default:
    physicalX = lx;
    physicalY = ly;
    break;
  }

  panelNx = clamp01(static_cast<float>(physicalX) /
                    static_cast<float>(kindle_geometry::get().width - 1));
  panelNy = clamp01(static_cast<float>(physicalY) /
                    static_cast<float>(kindle_geometry::get().height - 1));
}

void updateTouchMovement(float panelNx, float panelNy) {
  touchState.currentNx = panelNx;
  touchState.currentNy = panelNy;
  const float dx =
      (touchState.currentNx - touchState.startNx) * kindle_geometry::get().width;
  const float dy =
      (touchState.currentNy - touchState.startNy) * kindle_geometry::get().height;
  if (std::abs(dx) > TOUCH_TAP_SLOP_PX || std::abs(dy) > TOUCH_TAP_SLOP_PX) {
    touchState.movedBeyondTapSlop = true;
  }
}

void beginTouch(float logicalNx, float logicalNy) {
  if (!BoardConfig::hasTouch())
    return;
  float panelNx = 0.0f;
  float panelNy = 0.0f;
  logicalToPanelNormalized(logicalNx, logicalNy, panelNx, panelNy);
  touchState.down = true;
  touchState.pressedThisFrame = true;
  touchState.activityThisFrame = true;
  touchState.movedBeyondTapSlop = false;
  touchState.longPressThisFrame = false;
  touchState.longPressFired = false;
  touchState.suppressed = false;
  touchState.startNx = panelNx;
  touchState.startNy = panelNy;
  touchState.currentNx = panelNx;
  touchState.currentNy = panelNy;
  touchState.pressedAt = SDL_GetTicks();
}

void moveTouch(float logicalNx, float logicalNy) {
  if (!touchState.down)
    return;
  float panelNx = 0.0f;
  float panelNy = 0.0f;
  logicalToPanelNormalized(logicalNx, logicalNy, panelNx, panelNy);
  updateTouchMovement(panelNx, panelNy);
}

void endTouch(float logicalNx, float logicalNy) {
  if (!touchState.down)
    return;
  moveTouch(logicalNx, logicalNy);
  touchState.down = false;
  touchState.releasedThisFrame = true;
  touchState.activityThisFrame = true;
  touchState.lastHeldMs = SDL_GetTicks() - touchState.pressedAt;
  static const bool debugTouch = std::getenv("CPK_DEBUG_TOUCH") != nullptr;
  if (debugTouch && !keyboardActive)  // keyboard taps spell out what is typed
    std::fprintf(stderr,
                 "[kindle] touch up: start=(%.3f,%.3f) end=(%.3f,%.3f) held=%lums "
                 "moved=%d suppressed=%d logical=(%.3f,%.3f) reader=%d keyboard=%d\n",
                 touchState.startNx, touchState.startNy, touchState.currentNx,
                 touchState.currentNy, touchState.lastHeldMs,
                 touchState.movedBeyondTapSlop ? 1 : 0,
                 touchState.suppressed ? 1 : 0, logicalNx, logicalNy,
                 readerActive ? 1 : 0, keyboardActive ? 1 : 0);
}

void updateTouchHold() {
  if (touchState.down && !touchState.movedBeyondTapSlop &&
      !touchState.longPressFired && !touchState.suppressed &&
      SDL_GetTicks() - touchState.pressedAt >= TOUCH_LONG_PRESS_MS) {
    touchState.longPressFired = true;
    touchState.longPressThisFrame = true;
  }
}

void beginHomeKey() {
  if (!BoardConfig::hasHomeKey() || homeKeyDown)
    return;
  homeKeyDown = true;
  homeKeyPressedThisFrame = true;
  homeKeyLongFired = false;
  homeKeyPressedAt = SDL_GetTicks();
}

void endHomeKey() {
  if (!homeKeyDown)
    return;
  if (!homeKeyLongFired &&
      SDL_GetTicks() - homeKeyPressedAt < HOME_KEY_LONG_PRESS_MS) {
    homeKeyTappedThisFrame = true;
  }
  homeKeyDown = false;
}

void updateHomeKeyHold() {
  if (homeKeyDown && !homeKeyLongFired &&
      SDL_GetTicks() - homeKeyPressedAt >= HOME_KEY_LONG_PRESS_MS) {
    homeKeyLongFired = true;
    homeKeyLongPressedThisFrame = true;
  }
}

bool parseTouchSpec(const std::string &detail, float &x1, float &y1, float &x2,
                    float &y2, unsigned long &duration, bool swipe) {
  unsigned parsedDuration = swipe ? 250 : 80;
  int parsed = 0;
  if (swipe) {
    parsed = std::sscanf(detail.c_str(), "%f,%f,%f,%f,%u", &x1, &y1, &x2, &y2,
                         &parsedDuration);
    if (parsed < 4)
      return false;
  } else {
    parsed = std::sscanf(detail.c_str(), "%f,%f,%u", &x1, &y1, &parsedDuration);
    if (parsed < 2)
      return false;
    x2 = x1;
    y2 = y1;
  }

  // Scripts normally use logical display pixels because those coordinates are
  // easy to read from UI layouts and screenshots. Preserve support for the
  // earlier 0.0-1.0 normalized form so existing local QA scripts keep working.
  const auto normalize = [](float value, int extent) {
    if (value >= 0.0f && value <= 1.0f)
      return value;
    return clamp01(value / static_cast<float>(std::max(1, extent - 1)));
  };
  const int logicalWidth = orientedPanelWidth();
  const int logicalHeight = orientedPanelHeight();
  x1 = normalize(x1, logicalWidth);
  y1 = normalize(y1, logicalHeight);
  x2 = normalize(x2, logicalWidth);
  y2 = normalize(y2, logicalHeight);
  duration = parsedDuration;
  return true;
}

void requestSimulatorSleep() {
  simulatorSleepRequested = true;
  // Current CrossPoint firmware sleeps on a held physical power button. Keep
  // the compatibility latch above for older consumers, and also drive the
  // current public HalGPIO state so the S shortcut follows the real firmware
  // sleep path.
  pressedThisFrame[HalGPIO::BTN_POWER] = true;
  syntheticButtonDown[HalGPIO::BTN_POWER] = true;
  buttonPressTime[HalGPIO::BTN_POWER] = SDL_GetTicks();
}

bool buttonAvailable(int button) {
  if (BoardConfig::isPicco())
    return button == HalGPIO::BTN_CONFIRM || button == HalGPIO::BTN_POWER ||
           button == HalGPIO::BTN_UP || button == HalGPIO::BTN_DOWN;
  if (BoardConfig::isEegoA4())
    return button == HalGPIO::BTN_POWER || button == HalGPIO::BTN_UP ||
           button == HalGPIO::BTN_DOWN;
  if (!BoardConfig::isMetalioEInk4() && !BoardConfig::isMetalioEInk4Plus())
    return true;
  // BOOT/POWER and the expander/cover page keys are the only button inputs.
  // Kindle: Back too, synthesized by the left-edge tap strip in menus.
  return button == HalGPIO::BTN_CONFIRM || button == HalGPIO::BTN_POWER ||
         button == HalGPIO::BTN_BACK ||
         button == HalGPIO::BTN_UP || button == HalGPIO::BTN_DOWN;
}

void beginCoverButton(int button) {
  if ((!BoardConfig::isMetalioEInk4() && !BoardConfig::isMetalioEInk4Plus()) ||
      coverButtonDown[button])
    return;
  coverButtonDown[button] = true;
  capacitivePagePressedThisFrame = true;
  if (!syntheticButtonDown[button] &&
      !SDL_GetKeyboardState(nullptr)[buttonScancode[button]]) {
    pressedThisFrame[button] = true;
    buttonPressTime[button] = SDL_GetTicks();
  }
}

void endCoverButton(int button) {
  if (!coverButtonDown[button])
    return;
  coverButtonDown[button] = false;
  if (!syntheticButtonDown[button] &&
      !SDL_GetKeyboardState(nullptr)[buttonScancode[button]])
    releasedThisFrame[button] = true;
}

std::string uppercase(std::string value) {
  std::transform(
      value.begin(), value.end(), value.begin(),
      [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return value;
}

int namedButton(const std::string &name) {
  if (name == "ESCAPE" || name == "BACK")
    return HalGPIO::BTN_BACK;
  if (name == "RETURN" || name == "ENTER" || name == "CONFIRM")
    return HalGPIO::BTN_CONFIRM;
  if (name == "LEFT")
    return HalGPIO::BTN_LEFT;
  if (name == "RIGHT")
    return HalGPIO::BTN_RIGHT;
  if (name == "UP")
    return HalGPIO::BTN_UP;
  if (name == "DOWN")
    return HalGPIO::BTN_DOWN;
  if (name == "P" || name == "POWER")
    return HalGPIO::BTN_POWER;
  return -1;
}

void initializeSyntheticEvents() {
  if (syntheticEventsInitialized)
    return;
  syntheticEventsInitialized = true;

  const char *script = std::getenv("CROSSPOINT_SIM_INPUT_SCRIPT");
  if (!script || script[0] == '\0')
    return;

  if (const char *timeout = std::getenv("CROSSPOINT_SIM_WAIT_TIMEOUT_MS"))
    waitTimeoutMs = std::strtoul(timeout, nullptr, 10);

  const std::string spec(script);
  size_t segment = 0;
  size_t start = 0;
  while (start < spec.size()) {
    const size_t end = spec.find(';', start);
    const std::string item = spec.substr(
        start, end == std::string::npos ? std::string::npos : end - start);
    const size_t firstEvent = syntheticEvents.size();
    const size_t firstColon = item.find(':');
    const size_t secondColon = firstColon == std::string::npos
                                   ? std::string::npos
                                   : item.find(':', firstColon + 1);
    if (firstColon != std::string::npos) {
      const unsigned long atMs =
          std::strtoul(item.substr(0, firstColon).c_str(), nullptr, 10);
      const std::string key = uppercase(
          item.substr(firstColon + 1, secondColon == std::string::npos
                                          ? std::string::npos
                                          : secondColon - firstColon - 1));
      if (key == "SWITCH_ON" || key == "SWITCH_OFF") {
        syntheticEvents.push_back({atMs, key == "SWITCH_ON"
                                             ? SyntheticAction::SwitchOn
                                             : SyntheticAction::SwitchOff});
      } else if (key == "QUIT") {
        syntheticEvents.push_back({atMs, SyntheticAction::Quit});
      } else if ((key == "WAIT" || key == "SHOT") &&
                 secondColon != std::string::npos) {
        SyntheticEvent event{atMs, key == "WAIT" ? SyntheticAction::Wait
                                                 : SyntheticAction::Screenshot};
        event.text = item.substr(secondColon + 1);
        if (key == "WAIT") {
          try {
            event.pattern = std::regex(event.text);
          } catch (const std::regex_error &e) {
            std::fprintf(stderr, "[SIM] Bad WAIT pattern \"%s\": %s\n",
                         event.text.c_str(), e.what());
            SimulatorLifecycle::setExitCode(2);
            quitRequested.store(true);
          }
        }
        syntheticEvents.push_back(std::move(event));
      } else if (key == "S" || key == "SLEEP") {
        syntheticEvents.push_back({atMs, SyntheticAction::Sleep});
      } else if (key == "PREV" || key == "NEXT") {
        const int button = key == "PREV" ? HalGPIO::BTN_UP : HalGPIO::BTN_DOWN;
        const unsigned long holdMs =
            secondColon == std::string::npos
                ? 80
                : std::strtoul(item.substr(secondColon + 1).c_str(), nullptr,
                               10);
        syntheticEvents.push_back({atMs, SyntheticAction::CoverDown, button});
        syntheticEvents.push_back(
            {atMs + holdMs, SyntheticAction::CoverUp, button});
      } else if (key == "HOME") {
        const unsigned long holdMs =
            secondColon == std::string::npos
                ? 80
                : std::strtoul(item.substr(secondColon + 1).c_str(), nullptr,
                               10);
        syntheticEvents.push_back({atMs, SyntheticAction::HomeDown});
        syntheticEvents.push_back({atMs + holdMs, SyntheticAction::HomeUp});
      } else if ((key == "TAP" || key == "SWIPE") &&
                 secondColon != std::string::npos) {
        float x1 = 0.0f;
        float y1 = 0.0f;
        float x2 = 0.0f;
        float y2 = 0.0f;
        unsigned long duration = 0;
        const bool swipe = key == "SWIPE";
        if (parseTouchSpec(item.substr(secondColon + 1), x1, y1, x2, y2,
                           duration, swipe)) {
          syntheticEvents.push_back(
              {atMs, SyntheticAction::TouchDown, -1, x1, y1});
          syntheticEvents.push_back(
              {atMs + duration, SyntheticAction::TouchUp, -1, x2, y2});
        }
      } else {
        const int button = namedButton(key);
        if (button >= 0) {
          const unsigned long holdMs =
              secondColon == std::string::npos
                  ? 80
                  : std::strtoul(item.substr(secondColon + 1).c_str(), nullptr,
                                 10);
          syntheticEvents.push_back({atMs, SyntheticAction::KeyDown, button});
          syntheticEvents.push_back(
              {atMs + holdMs, SyntheticAction::KeyUp, button});
        }
      }
    }

    for (size_t i = firstEvent; i < syntheticEvents.size(); ++i) {
      syntheticEvents[i].segment = segment;
      if (syntheticEvents[i].action == SyntheticAction::Wait)
        ++segment;
    }

    if (end == std::string::npos)
      break;
    start = end + 1;
  }

  segmentStartMs.assign(segment + 1, -1);
  segmentStartMs[0] = 0;
  std::stable_sort(syntheticEvents.begin(), syntheticEvents.end(),
                   [](const SyntheticEvent &a, const SyntheticEvent &b) {
                     return a.segment != b.segment ? a.segment < b.segment
                                                   : a.atMs < b.atMs;
                   });
}

// True once a WAIT's pattern is seen; times out the run after waitTimeoutMs.
bool waitFinished(SyntheticEvent &event, unsigned long now) {
  std::string line;
  if (sim_log::findSince(lastInputMs, event.pattern, &line)) {
    std::fprintf(stderr, "[SIM] WAIT matched: %s\n", line.c_str());
    segmentStartMs[event.segment + 1] = static_cast<long>(now);
    return true;
  }
  if (event.waitingSinceMs == 0) {
    event.waitingSinceMs = now;
  } else if (now - event.waitingSinceMs > waitTimeoutMs) {
    std::fprintf(stderr, "[SIM] WAIT timed out after %lu ms: %s\n",
                 waitTimeoutMs, event.text.c_str());
    SimulatorLifecycle::setExitCode(1);
    quitRequested.store(true);
    return true;
  }
  return false;
}

void processSyntheticEvents() {
  initializeSyntheticEvents();
  const unsigned long now = millis();
  for (auto &event : syntheticEvents) {
    const long segmentStart = segmentStartMs[event.segment];
    if (event.handled || segmentStart < 0 ||
        static_cast<unsigned long>(segmentStart) + event.atMs > now)
      continue;
    if (event.action == SyntheticAction::Wait) {
      event.handled = waitFinished(event, now);
      continue;
    }
    event.handled = true;
    switch (event.action) {
    case SyntheticAction::KeyDown:
    case SyntheticAction::CoverDown:
    case SyntheticAction::TouchDown:
    case SyntheticAction::HomeDown:
    case SyntheticAction::SwitchOn:
    case SyntheticAction::SwitchOff:
    case SyntheticAction::Sleep:
      lastInputMs = now;
      break;
    default:
      break;
    }
    switch (event.action) {
    case SyntheticAction::KeyDown:
      if (!buttonAvailable(event.button))
        break;
      // Held-time calculations use SDL_GetTicks() for real keyboard events;
      // synthetic presses must use the same clock origin to avoid unsigned
      // underflow being mistaken for an immediate long press.
      if (!coverButtonDown[event.button]) {
        pressedThisFrame[event.button] = true;
        buttonPressTime[event.button] = SDL_GetTicks();
      }
      syntheticButtonDown[event.button] = true;
      break;
    case SyntheticAction::KeyUp:
      if (!buttonAvailable(event.button))
        break;
      if (!coverButtonDown[event.button])
        releasedThisFrame[event.button] = true;
      syntheticButtonDown[event.button] = false;
      break;
    case SyntheticAction::CoverDown:
      beginCoverButton(event.button);
      break;
    case SyntheticAction::CoverUp:
      endCoverButton(event.button);
      break;
    case SyntheticAction::TouchDown:
      beginTouch(event.logicalNx, event.logicalNy);
      break;
    case SyntheticAction::TouchUp:
      kindleTouchUp(event.logicalNx, event.logicalNy);
      break;
    case SyntheticAction::HomeDown:
      beginHomeKey();
      break;
    case SyntheticAction::HomeUp:
      endHomeKey();
      break;
    case SyntheticAction::SwitchOn:
      setToggleSwitch(true);
      break;
    case SyntheticAction::SwitchOff:
      setToggleSwitch(false);
      break;
    case SyntheticAction::Sleep:
      requestSimulatorSleep();
      break;
    case SyntheticAction::Quit:
      quitRequested.store(true);
      break;
    case SyntheticAction::Screenshot:
      scheduleSimulatorScreenshot(event.text);
      break;
    case SyntheticAction::Wait:
      break;
    }
  }
}

} // namespace

static void clearButtonState() {
  for (int i = 0; i < NUM_BUTTONS; i++) {
    pressedThisFrame[i] = false;
    releasedThisFrame[i] = false;
    buttonPressTime[i] = 0;
    syntheticButtonDown[i] = false;
    coverButtonDown[i] = false;
    pageKeyReleasePending[i] = false;
  }
  touchState = {};
  homeKeyDown = false;
  homeKeyPressedThisFrame = false;
  homeKeyTappedThisFrame = false;
  homeKeyLongPressedThisFrame = false;
  homeKeyLongFired = false;
  homeKeyPressedAt = 0;
}

static int scancodeToButton(SDL_Scancode sc) {
  for (int i = 0; i < NUM_BUTTONS; i++) {
    if (buttonScancode[i] == sc)
      return i;
  }
  return -1;
}

// Kindle: convert a touch in portrait panel coordinates (u right, v down, the
// Paperwhite held upright) into the simulator's "logical window" coordinates,
// which logicalToPanelNormalized() maps back into the firmware buffer.
// The panel shows the buffer rotated 90 degrees CW (HalDisplay panelMapping),
// so the buffer point is bx = v, by = 1 - u; each case below inverts
// logicalToPanelNormalized() for that orientation.
static void panelToLogical(float u, float v, float &logicalNx,
                           float &logicalNy) {
  const float bx = v;
  const float by = 1.0f - u;
  switch (renderer.getOrientation()) {
  case GfxRenderer::Portrait:
    logicalNx = 1.0f - by;
    logicalNy = bx;
    break;
  case GfxRenderer::PortraitInverted:
    logicalNx = by;
    logicalNy = 1.0f - bx;
    break;
  case GfxRenderer::LandscapeClockwise:
    logicalNx = 1.0f - bx;
    logicalNy = 1.0f - by;
    break;
  case GfxRenderer::LandscapeCounterClockwise:
  default:
    logicalNx = bx;
    logicalNy = by;
    break;
  }
}

// Which screen is showing (set every frame by the patched ActivityManager).
void kindleSetActivity(const char *name, bool reader) {
  readerActive = reader;
  // Home is the top level: Back there has nowhere to go (the cover tile
  // resumes the book), so the left strip stays a plain tap.
  homeActive = name && std::strcmp(name, "Home") == 0;
  keyboardActive = name && std::strstr(name, "Keyboard") != nullptr;
  // The left Back strip would take controls these screens draw at the left
  // edge (docs/dyadell-touch-audit.md): the light panel's "-", the footnote
  // popup's "Go to note", the dictionary's previous-page zone. Each has its
  // own way back. OPDS pages keep the strip above the pagination bar.
  backStripOff = name && (std::strcmp(name, "FrontlightPanel") == 0 || std::strcmp(name, "KindleNote") == 0 ||
                          std::strncmp(name, "Dictionary", 10) == 0);
  backStripClearBottom = name && std::strcmp(name, "OpdsBookBrowser") == 0;
  // CPK_DEBUG_TOUCH logs where each finger lands: on a keyboard that spells
  // out what is typed (a Wi-Fi or OPDS password), so it stays quiet there.
  kindle_input::setQuiet(keyboardActive);
}

// Menus (not Home): a tap in the left 10% (below the top strip) is Back. Press now,
// release on the next frame, like a real button.
static constexpr float kBackStripFrac = 0.10f;
static constexpr float kTopStripFrac = 1.0f / 12.0f;
static unsigned long frameNo = 0;
static bool coverPressPending = false;  // see pollCover()
static unsigned long coverPressFrame = 0;
// Edge mode: this sleep was started by a cover event (see kindleSleepUntilWake).
static bool sleepFromCover = false;
// Edge mode: the cover's power press is held until this millis() (or until
// the sleep starts), since the firmware ignores sleep requests for 2 s
// after setup (allowSleepAt) and a close just after a wake must not be lost.
static constexpr unsigned long kCoverHoldMs = 5000;
static unsigned long coverHoldUntil = 0;
static void pollCover();
static void chooseCoverSource();
static void pollKindleScreensaver();
static unsigned long backPressedFrame = 0;
static bool backPending = false;

// The bottom band left clear on OPDS pages: their pagination bar (a tab bar,
// at least 9 mm, KindleTouch.cpp) plus margin, as a fraction of the shorter
// logical side, so it is never smaller in landscape.
static float backStripBottomFrac() {
  const auto& g = kindle_geometry::get();
  const int shorter = std::max(1, static_cast<int>(std::min(g.width, g.height)));
  return 1.0f - static_cast<float>(kindle_geometry::mmToLogical(12.0f)) / static_cast<float>(shorter);
}

static bool isBackStripTap(float logicalNx, float logicalNy) {
  if (backStripClearBottom && logicalNy >= backStripBottomFrac())
    return false;
  return !readerActive && !keyboardActive && !homeActive && !backStripOff && logicalNx < kBackStripFrac &&
         logicalNy >= kTopStripFrac && !touchState.movedBeyondTapSlop &&
         !touchState.suppressed;
}

// Finger lifted: a normal tap/release, or a Back press in the menus' left strip.
// Real touches and scripted test taps both come through here.
void kindleTouchUp(float nx, float ny) {
  if (!touchState.down)
    return;
  moveTouch(nx, ny);
  if (isBackStripTap(nx, ny)) {
    static const bool debugTouch = std::getenv("CPK_DEBUG_TOUCH") != nullptr;
    if (debugTouch)
      std::fprintf(stderr, "[kindle] Back (left strip tap at %.3f,%.3f)\n", nx, ny);
    touchState.suppressed = true;  // a Back, not a tap on the row under it
    endTouch(nx, ny);
    pressedThisFrame[HalGPIO::BTN_BACK] = true;
    syntheticButtonDown[HalGPIO::BTN_BACK] = true;
    buttonPressTime[HalGPIO::BTN_BACK] = SDL_GetTicks();
    backPending = true;
    backPressedFrame = frameNo;
    return;
  }
  endTouch(nx, ny);
}

// Home > Power > "Sleep": the patched main loop sleeps on the next frame, as
// for a power-button sleep click (main.cpp, kindleTakeSleepRequest). Not a
// synthetic power press, so the Power button settings do not apply to it.
static std::atomic<bool> sleepRequested{false};
void kindleRequestSleep() {
  std::fprintf(stderr, "[kindle] sleep requested from the menu\n");
  sleepRequested.store(true);
}
bool kindleTakeSleepRequest() { return sleepRequested.exchange(false); }

// Home > Power > "Exit to Kindle" (Amazon framework).
void kindleRequestExit() {
  std::fprintf(stderr, "[kindle] exit requested from the menu\n");
  quitRequested.store(true);
}

// Bare system (no Amazon framework): Home > Power offers Restart CrossPoint,
// Restart Kindle (CPK_KINDLE_RESTART=1) and Exit to Kindle (Boot stock Kindle).
bool kindleBare() { return kindle_system::bare(); }
// Bare system with the servers off (no trusted Wi-Fi helper): no File
// transfer row on Home, and File transfer goes Home (tools/build.py).
bool kindleNoFileTransfer() { return kindle_system::bare() && !kindle_net::serversAllowed(); }

// Home > Power > Restart CrossPoint (bare): leave the frame loop like an exit, then the process
// re-executes itself as a fresh start (simulator_main.cpp).
std::atomic<bool> kindleRestartRequested{false};
void kindleRequestRestart() {
  std::fprintf(stderr, "[kindle] restart requested from the menu\n");
  kindleRestartRequested.store(true);
  quitRequested.store(true);
}

// Home > Power > "Exit to Kindle" (bare, was Boot stock Kindle): exit like Exit, with status
// kBootStockExitStatus. The caller has drawn a last message while holding the
// render lock; no later frame replaces it.
void kindleFreezeScreen();  // HalDisplay.cpp
void kindleRequestBootStock() {
  std::fprintf(stderr, "[kindle] boot stock Kindle requested from the menu (exit status %d)\n",
               kindle_system::kBootStockExitStatus);
  kindleFreezeScreen();
  SimulatorLifecycle::setExitCode(kindle_system::kBootStockExitStatus);
  quitRequested.store(true);
}

// Home > "USB transfer" (bare, CPK_USB_TRANSFER=1 in the environment only, never
// crosspoint.conf): shown only then. The launcher's caller handles exit status
// kUsbTransferExitStatus by offering the storage over USB; CrossPoint does
// nothing with USB itself.
bool kindleUsbTransfer() {
  if (!kindle_system::bare()) return false;
  const char* v = std::getenv("CPK_USB_TRANSFER");
  return v && std::strcmp(v, "1") == 0;
}

// Like kindleRequestBootStock: the caller has drawn the last frame while
// holding the render lock; no later frame replaces it. simulator_main.cpp
// turns Maintenance access off ("usb transfer") before the process exits.
std::atomic<bool> kindleUsbTransferRequested{false};
void kindleRequestUsbTransfer() {
  std::fprintf(stderr, "[kindle] USB transfer requested from Home (exit status %d)\n",
               kindle_system::kUsbTransferExitStatus);
  kindleUsbTransferRequested.store(true);
  kindleFreezeScreen();
  SimulatorLifecycle::setExitCode(kindle_system::kUsbTransferExitStatus);
  quitRequested.store(true);
}

// Home > Power > "Restart Kindle" (bare, CPK_KINDLE_RESTART=1 in the
// environment only, never crosspoint.conf): shown only then. The launcher's
// caller handles exit status kKindleRestartExitStatus by shutting the Kindle
// down cleanly and rebooting it into CrossPoint; CrossPoint reboots nothing.
bool kindleRestartKindle() {
  if (!kindle_system::bare()) return false;
  const char* v = std::getenv("CPK_KINDLE_RESTART");
  return v && std::strcmp(v, "1") == 0;
}

// Like kindleRequestBootStock: the caller has drawn the last frame while
// holding the render lock; no later frame replaces it. simulator_main.cpp
// turns the link and Maintenance access off ("kindle restart") first.
std::atomic<bool> kindleKindleRestartRequested{false};
void kindleRequestKindleRestart() {
  std::fprintf(stderr, "[kindle] Kindle restart requested from the menu (exit status %d)\n",
               kindle_system::kKindleRestartExitStatus);
  kindleKindleRestartRequested.store(true);
  kindleFreezeScreen();
  SimulatorLifecycle::setExitCode(kindle_system::kKindleRestartExitStatus);
  quitRequested.store(true);
}

// millis() at startup when this process is the restart after a wake; 0 otherwise.
static unsigned long kindleWokeAt = 0;
// Power key: the frame its press was reported, and a release held back to
// the next frame (see PowerUp below).
static unsigned long powerPressFrame = 0;
static bool powerReleasePending = false;

// Kindle: on models whose power button only powerd sees (no input device,
// Kindle 8th gen), powerd owns sleep: its screensaver and suspend handle the
// button and the cover, CrossPoint's own sleep requests go to powerd, and
// CrossPoint keeps powerd's idle timer from firing while it is used (it
// grabs the touchscreen, so powerd sees no activity). Elsewhere CrossPoint
// sleeps the Kindle itself (kindleSleepUntilWake).
std::atomic<bool> kindleScreensaverUp{false};  // set/cleared by SIGUSR2/SIGUSR1
std::atomic<unsigned> kindleScreensaverRaised{0};  // SIGUSR2 count
static bool powerdOwnsSleep() {
  return !kindle_input::hasPowerKey() && !std::getenv("CPK_FAKE_FB") &&
         !kindle_system::bare();
}
// For Settings (KindleSettingsRows.cpp): the power button's settings do
// nothing where powerd owns sleep.
bool kindlePowerdOwnsSleep() { return powerdOwnsSleep(); }

// Kindle: page-turn buttons (Oasis), as the firmware's side buttons: previous
// = BTN_UP, next = BTN_DOWN, which MappedInputManager turns into PageBack and
// PageForward in the reader (and Up/Down in menus). A release read in the
// same poll as its press is held back one frame, as for the power key.

static void pageKeyDown(int button) {
  if (syntheticButtonDown[button])
    return;
  pressedThisFrame[button] = true;
  syntheticButtonDown[button] = true;
  buttonPressTime[button] = std::max<uint32_t>(1, SDL_GetTicks());
  pageKeyPressFrame[button] = frameNo;
  pageKeyReleasePending[button] = false;
}

static void pageKeyUp(int button) {
  if (!syntheticButtonDown[button])
    return;
  if (pageKeyPressFrame[button] == frameNo) {
    pageKeyReleasePending[button] = true;
    return;
  }
  releasedThisFrame[button] = true;
  syntheticButtonDown[button] = false;
}

static bool pageKeyReleasesPending() {
  return pageKeyReleasePending[HalGPIO::BTN_UP] || pageKeyReleasePending[HalGPIO::BTN_DOWN];
}

static void releasePendingPageKeys() {
  for (int button : {HalGPIO::BTN_UP, HalGPIO::BTN_DOWN}) {
    if (pageKeyReleasePending[button] && frameNo > pageKeyPressFrame[button]) {
      pageKeyReleasePending[button] = false;
      syntheticButtonDown[button] = false;
      releasedThisFrame[button] = true;
    }
  }
}

// Reset powerd's idle (T1) timer, at most once a minute, as KOReader does.
static void keepPowerdAwake() {
  static unsigned long last = 0;
  if (last != 0 && millis() - last < 60000)
    return;
  last = std::max<unsigned long>(1, millis());
  if (std::system("lipc-set-prop -i com.lab126.powerd touchScreenSaverTimeout 1 >/dev/null 2>&1 &") != 0)
    std::fprintf(stderr, "[kindle] could not reset powerd's idle timer\n");
}

// A keep-awake hold that still counts (KindleAwakeHold.cpp) must also reach
// powerd where powerd owns sleep (Kindle 8th gen, CPK_KINDLE_MODE=koreader):
// otherwise a long upload with no touches is cut by powerd's idle timeout.
void kindlePowerdHoldAwake() {
  if (powerdOwnsSleep()) keepPowerdAwake();
}

// powerd's state ("active", "screenSaver", "suspended", ...); empty if
// lipc-get-prop is not there (PC test runs).
static std::string powerdState() {
  std::string out;
  if (FILE *p = popen("lipc-get-prop com.lab126.powerd state 2>/dev/null", "r")) {
    char buf[64] = {0};
    if (std::fgets(buf, sizeof(buf), p))
      out = buf;
    pclose(p);
  }
  while (!out.empty() && (out.back() == '\n' || out.back() == ' '))
    out.pop_back();
  return out;
}

// Safety net for a missed outOfScreenSaver: the launcher's watcher runs one
// lipc-wait-event per event, so an event that arrives between two of them is
// lost. Then kindleScreensaverUp would stay set and every touch would be
// dropped. Once the flag has been up for 3 s, ask powerd every second; if it is
// active again, clear the flag as SIGUSR1 would. Returns true when it did
// (the caller repaints).
static bool screensaverFlagStale() {
  static unsigned long upSince = 0, lastCheck = 0;
  static unsigned seenRaised = 0;
  if (!kindleScreensaverUp.load()) {
    upSince = 0;
    return false;
  }
  const unsigned long now = millis();
  // Restart the wait for every new screensaver, even one raised again
  // between two calls (the flag alone would look continuous).
  const unsigned raised = kindleScreensaverRaised.load();
  if (upSince == 0 || raised != seenRaised) {
    upSince = now;
    seenRaised = raised;
  }
  if (now - upSince < 3000 || now - lastCheck < 1000)
    return false;
  lastCheck = now;
  if (powerdState() != "active")
    return false;
  kindleScreensaverUp.store(false);
  upSince = 0;
  std::fprintf(stderr, "[kindle] powerd is active but no outOfScreenSaver came: screensaver over\n");
  return true;
}

// Bare Oasis 3: the Kindle held turned round, buttons on the left (see
// KindleFlip.h). Shown turned by 180 degrees; touches turned back here, the
// page keys swapped in KindleInput.
static bool autoFlipOn = false;
static bool autoFlipped = false;
static std::string accelPath;
static kindle_flip::Tracker flipTracker;
static int flipSaved = -1;  // what the state file holds: 0, 1, -1 unknown

static void applyFlip(bool flipped) {
  autoFlipped = flipped;
  kindle_screen::setFlipped(flipped);
  kindle_input::setPageKeysFlipped(flipped);
  // Kept across the wake restart and Home > Power > Restart CrossPoint (same environment), and
  // across launches in the data folder (the working directory).
  setenv("CPK_AUTO_FLIP_STATE", flipped ? "1" : "0", 1);
  if (flipSaved != (flipped ? 1 : 0)) {
    if (kindle_flip::writeState(kindle_flip::kStateFile, flipped)) {
      flipSaved = flipped ? 1 : 0;
    } else {
      static bool logged = false;
      if (!logged)
        std::fprintf(stderr, "[kindle] auto flip: cannot save the state in %s\n",
                     kindle_flip::kStateFile);
      logged = true;
    }
  }
}

// At start-up (and the restart after a wake), before the first frame:
// CPK_AUTO_FLIP=0|1 (environment only; default on for a bare Oasis 3), the
// sensor, and the state now (the sensor if decisive, else the last state).
static void setUpAutoFlip() {
  const int setting = kindle_flip::parseSwitch(std::getenv("CPK_AUTO_FLIP"));
  if (setting == -2)
    std::fprintf(stderr, "[kindle] CPK_AUTO_FLIP is not 0 or 1; using the default\n");
  const bool on = setting >= 0 ? setting == 1
                               : kindle_system::bare() &&
                                     std::strcmp(kindle_screen::deviceName(), "Oasis 3") == 0;
  if (!on) {
    std::fprintf(stderr, "[kindle] auto flip: off\n");
    return;
  }
  const char *testPath = std::getenv("CPK_TEST_ACCEL_PATH");
  const bool testing = testPath && *testPath;
  if (testing) {
    if (testPath[0] != '/') {
      std::fprintf(stderr, "[kindle] auto flip: off (CPK_TEST_ACCEL_PATH is not absolute)\n");
      return;
    }
    accelPath = testPath;
  } else {
    accelPath = kindle_flip::findSensorValuePath();
  }
  if (accelPath.empty()) {
    std::fprintf(stderr, "[kindle] auto flip: off (no %s accelerometer)\n",
                 kindle_flip::kSensorName);
    return;
  }
  flipSaved = kindle_flip::readState(kindle_flip::kStateFile);
  const int passed = kindle_flip::parseSwitch(std::getenv("CPK_AUTO_FLIP_STATE"));
  const bool last = passed >= 0 ? passed == 1 : flipSaved == 1;
  kindle_flip::Reading r;
  const bool have = kindle_flip::readValue(accelPath.c_str(), r);
  const bool flipped = kindle_flip::initialFlipped(have ? &r : nullptr, last);
  const bool decisive = have && kindle_flip::poseFromY(r.y) != kindle_flip::Pose::Unsure;
  flipTracker = kindle_flip::Tracker(flipped);
  autoFlipOn = true;
  applyFlip(flipped);
  std::fprintf(stderr, "[kindle] auto flip: on, %s (%s); %s (%s)\n",
               testing ? "test path, CPK_TEST_ACCEL_PATH" : accelPath.c_str(),
               kindle_flip::kSensorName, flipped ? "turned round" : "upright",
               decisive ? "sensor" : have ? "sensor undecided, last state" : "no reading, last state");
}

// HalGPIO::update(), twice a second while awake (never while asleep: the
// sleep loop does not come here). Not while a finger or a page key is down,
// so its release is read the same way round as its press.
static void pollAutoFlip() {
  if (!autoFlipOn || quitRequested.load())
    return;
  if (touchState.down || syntheticButtonDown[HalGPIO::BTN_UP] ||
      syntheticButtonDown[HalGPIO::BTN_DOWN] || pageKeyReleasesPending())
    return;
  static unsigned long lastRead = 0;
  if (lastRead != 0 && millis() - lastRead < 500)
    return;
  lastRead = std::max<unsigned long>(1, millis());
  kindle_flip::Reading r;
  const bool have = kindle_flip::readValue(accelPath.c_str(), r);
  if (!flipTracker.sample(have ? &r : nullptr))
    return;
  applyFlip(flipTracker.flipped());
  std::fprintf(stderr, "[kindle] auto flip: %s\n",
               flipTracker.flipped() ? "turned round" : "upright");
}

static void pollKindleTouch() {
  if (screensaverFlagStale())
    kindle_screen::redrawLast();
  if (backPending && frameNo > backPressedFrame) {
    backPending = false;
    syntheticButtonDown[HalGPIO::BTN_BACK] = false;
    releasedThisFrame[HalGPIO::BTN_BACK] = true;
  }
  static std::vector<kindle_input::Event> events;
  events.clear();
  kindle_input::poll(events);
  if (kindleScreensaverUp.load()) {
    // The Kindle screensaver is showing: these touches are not for the page
    // underneath (keep the power key events, which powerd also gets).
    events.erase(std::remove_if(events.begin(), events.end(),
                                [](const kindle_input::Event &e) {
                                  return e.type != kindle_input::Event::Type::PowerDown &&
                                         e.type != kindle_input::Event::Type::PowerUp;
                                }),
                 events.end());
  } else if (!events.empty() && powerdOwnsSleep()) {
    keepPowerdAwake();
  }
  for (const auto &ev : events) {
    float nx = 0.0f, ny = 0.0f;
    // Kindle turned round (auto flip): the image is turned by 180 degrees
    // on the panel, so the touch is turned back first.
    float u = ev.u, v = ev.v;
    if (autoFlipped)
      kindle_flip::flipTouch(u, v);
    panelToLogical(u, v, nx, ny);
    switch (ev.type) {
    case kindle_input::Event::Type::Down:
      beginTouch(nx, ny);
      break;
    case kindle_input::Event::Type::Move:
      moveTouch(nx, ny);
      break;
    case kindle_input::Event::Type::Up:
      kindleTouchUp(nx, ny);
      break;
    case kindle_input::Event::Type::Cancel:
      if (touchState.down) {
        touchState.suppressed = true;
        endTouch(touchState.currentNx, touchState.currentNy);
      }
      break;
    case kindle_input::Event::Type::HomeTap:
      beginHomeKey();
      endHomeKey();
      break;
    case kindle_input::Event::Type::PowerDown:
      // Just woke up: extra presses from waking must not send it back to sleep.
      // (Not the cover: its events only have the 1 s debounce from the wake,
      // so a real close in these 3 s still sleeps; see pollCover.)
      if (kindleWokeAt && millis() - kindleWokeAt < 3000) {
        std::fprintf(stderr, "[kindle] power press ignored (just woke)\n");
        break;
      }
      // Any press of the Kindle's power button means "sleep". The firmware
      // sleeps on a hold of more than 400 ms (a short press does nothing by
      // default), so report the press as already held that long.
      pressedThisFrame[HalGPIO::BTN_POWER] = true;
      syntheticButtonDown[HalGPIO::BTN_POWER] = true;
      buttonPressTime[HalGPIO::BTN_POWER] = std::max<uint32_t>(1, SDL_GetTicks() - 600);
      powerPressFrame = frameNo;
      powerReleasePending = false;
      sleepFromCover = false;
      break;
    case kindle_input::Event::Type::PowerUp:
      if (!syntheticButtonDown[HalGPIO::BTN_POWER])
        break;
      if (powerPressFrame == frameNo) {
        // A quick tap: press and release arrived in the same poll. Releasing
        // now would hide the hold from the firmware (held time 0 = no sleep),
        // so keep the button down until the next frame.
        powerReleasePending = true;
        break;
      }
      releasedThisFrame[HalGPIO::BTN_POWER] = true;
      syntheticButtonDown[HalGPIO::BTN_POWER] = false;
      break;
    case kindle_input::Event::Type::PrevDown:
      pageKeyDown(HalGPIO::BTN_UP);
      break;
    case kindle_input::Event::Type::PrevUp:
      pageKeyUp(HalGPIO::BTN_UP);
      break;
    case kindle_input::Event::Type::NextDown:
      pageKeyDown(HalGPIO::BTN_DOWN);
      break;
    case kindle_input::Event::Type::NextUp:
      pageKeyUp(HalGPIO::BTN_DOWN);
      break;
    }
  }
}

// Main loop, idle (patched into main.cpp): wait for input instead of waking
// every 10 ms. Anything in flight (a finger down, a button held, a release
// due next frame) gets the stock short delay instead. CPK_IDLE_WAIT_MS sets
// the longest wait (default 500 ms; 0 = stock behaviour). Scripted test runs
// keep the stock timing, since their input does not come from the devices.
void kindleIdleWait() {
  static const int waitMs = [] {
    const char *v = std::getenv("CPK_IDLE_WAIT_MS");
    int ms = v && *v ? std::atoi(v) : 500;
    if (std::getenv("CROSSPOINT_SIM_INPUT_SCRIPT") && !std::getenv("CPK_TEST_IDLE_WAIT"))
      ms = 0;
    std::fprintf(stderr, "[kindle] idle wait: %d ms\n", ms);
    return ms;
  }();
  const bool busy = gpio.rawInputActive() || powerReleasePending || coverPressPending ||
                    backPending || pageKeyReleasesPending();
  if (waitMs <= 0 || busy) {
    // Stock behaviour: 50 ms in 10 ms slices, ending early on input.
    const unsigned long idleStart = millis();
    while (millis() - idleStart < 50) {
      delay(10);
      if (gpio.rawInputActive())
        break;
    }
    return;
  }
  kindle_input::waitForInput(waitMs);
}

// Kindle: the main loop's wait when a screen asks for a fast loop
// (Activity::skipLoopDelay: File transfer, Calibre, Clear cache, Clock sync,
// font download, the reader's background build). The firmware only yields,
// which on Linux returns at once: the loop spun at about 1 kHz on a waiting
// screen. Now up to kBusyWaitMs in poll() on the input devices (a touch or
// key ends it at once); the reader's build keeps the plain yield so it is
// not slowed. Servers run on their own threads and queue requests.
void kindleBusyWait(bool readerBuilding) {
  constexpr int kBusyWaitMs = 5;
  // While a web server runs (File transfer, Calibre) its threads queue the
  // work and wake us (KindleWake.h), so wait longer: an idle transfer page
  // otherwise makes 100-200 passes a second, each calling handleClient()
  // 80-500 times. Timers polled from update() (serve idle close, link
  // status) still run at least every 50 ms.
  constexpr int kServerWaitMs = 50;
  if (readerBuilding || gpio.rawInputActive() || powerReleasePending ||
      coverPressPending || backPending || pageKeyReleasesPending()) {
    sched_yield();
    return;
  }
  if (kindle_wake::serverRunning()) {
    kindle_input::waitForInputOr(kindle_wake::fd(), kServerWaitMs);
    kindle_wake::drain();
    return;
  }
  kindle_input::waitForInput(kBusyWaitMs);
}

// The firmware's ESP.restart() (after network screens; a no-op here).
void kindleRadioOffForRestart() {
  kindle_net::setRadio(false);
  // Bare: the restart stands for "done with the network": the file transfer
  // firewall closes, then the link is released.
  if (kindle_system::bare()) {
    kindle_serve::closeBeforeLeaving("restart");
    kindle_link::release("restart");
  }
}

void HalGPIO::begin() {
  kindle_net::setRadio(false);  // no-op unless the launcher turned Wi-Fi off
  kindle_serve::closeAtStart();  // bare: no firewall opening left by a crashed run
#if defined(SIMULATOR_DEVICE_PICCO)
  _deviceType = DeviceType::X4;
  BoardConfig::selectDevice(BoardConfig::Board::Picco);
#elif defined(SIMULATOR_DEVICE_EEGO_A4)
  _deviceType = DeviceType::X4;
  BoardConfig::selectDevice(BoardConfig::Board::EegoA4);
#elif defined(SIMULATOR_DEVICE_METALIO_EINK4)
  _deviceType = DeviceType::X4;
  BoardConfig::selectDevice(BoardConfig::Board::MetalioEInk4);
#elif defined(SIMULATOR_DEVICE_METALIO_EINK4_PLUS)
  _deviceType = DeviceType::X4;
  BoardConfig::selectDevice(BoardConfig::Board::MetalioEInk4Plus);
#elif defined(SIMULATOR_DEVICE_PAPERMONO)
  _deviceType = DeviceType::X4;
  BoardConfig::selectDevice(BoardConfig::Board::PaperMono);
#elif defined(SIMULATOR_DEVICE_STICKY)
  // The firmware's non-C3 path leaves the legacy device discriminator on X4;
  // BoardConfig carries the actual Sticky identity and capabilities.
  _deviceType = DeviceType::X4;
  BoardConfig::selectDevice(BoardConfig::Board::Sticky);
#elif defined(SIMULATOR_DEVICE_X4_PRO)
  _deviceType = DeviceType::X4;
  BoardConfig::selectDevice(BoardConfig::Board::XteinkX4Pro);
#elif defined(SIMULATOR_DEVICE_X4_CLASSIC)
  _deviceType = DeviceType::X4;
  BoardConfig::selectDevice(BoardConfig::Board::XteinkX4Classic);
#elif defined(SIMULATOR_DEVICE_X3)
  _deviceType = DeviceType::X3;
#if defined(SIMULATOR_DISPLAY_UC8279)
  BoardConfig::selectDevice(BoardConfig::Board::XteinkX3Uc8279);
#else
  BoardConfig::selectDevice(BoardConfig::Board::XteinkX3);
#endif
#else
  _deviceType = DeviceType::X4;
  BoardConfig::selectDevice(BoardConfig::Board::XteinkX4);
#endif
  const char *position = std::getenv("CROSSPOINT_SIM_SLIDE_SWITCH");
  toggleSwitchOn = false;
  setToggleSwitch(position && std::strcmp(position, "on") == 0);
  // Kindle: the model FBInk detected (About screen, logs, web UI).
  static const std::string deviceName = std::string("Kindle ") + kindle_screen::deviceName();
  BoardConfig::ACTIVE.name = deviceName.c_str();
  // The firmware lays out for the zoomed buffer, not the physical panel.
  BoardConfig::ACTIVE.displayWidth = kindle_geometry::get().width;
  BoardConfig::ACTIVE.displayHeight = kindle_geometry::get().height;
  if (std::getenv("CPK_JUST_WOKE")) {
    unsetenv("CPK_JUST_WOKE");
    kindleWokeAt = std::max<unsigned long>(1, millis());
    std::fprintf(stderr, "[kindle] wake restart: power presses ignored for 3 s\n");
  }
  setUpAutoFlip();
  kindle_input::Orientation quirks;
  kindle_screen::touchQuirks(quirks.swapAxes, quirks.mirrorX, quirks.mirrorY);
  if (!kindle_input::begin(quirks) && !std::getenv("CPK_FAKE_FB")) {
    // No touchscreen means no way to operate or leave the app. Exit code 4.
    std::fprintf(stderr, "[kindle] touchscreen unavailable; exiting\n");
    _exit(4);
  }
  // Kindle: with no power button device (Kindle 8th gen), CrossPoint cannot
  // see presses; only powerd can. Let powerd act on them as usual: the
  // launcher set preventScreenSaver, which turned the button off. powerd
  // then shows the Kindle screensaver and sleeps; on wake the launcher's
  // outOfScreenSaver watcher makes CrossPoint redraw (SIGUSR1).
  if (powerdOwnsSleep()) {
    std::fprintf(stderr, "[kindle] no power button device: the Kindle's own sleep handles the "
                         "power button (screensaver, then CrossPoint redraws on wake)\n");
    if (std::system("lipc-set-prop com.lab126.powerd preventScreenSaver 0 >/dev/null 2>&1") != 0)
      std::fprintf(stderr, "[kindle] could not re-enable powerd's screensaver\n");
  }
  chooseCoverSource();
  // A key a script presses at 0 ms is held at power-on, so setup() sees it
  // the way the device sees a held button (Back skips reopening the book).
  processSyntheticEvents();
}

bool HalGPIO::isXteinkDevice() const {
  // Match the firmware helper's narrower meaning: the runtime-detected C3
  // X3/X4 pair. X4 Pro and X4 Classic use their own S3 board profiles.
  return BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX3 ||
         BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX3Uc8279 ||
         BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX4;
}

bool HalGPIO::hasEdgeSideButtons() const {
  return BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX3 ||
         BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX3Uc8279 ||
         BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX4Pro ||
         BoardConfig::ACTIVE.board == BoardConfig::Board::XteinkX4Classic;
}

// Kindle: the charger was plugged in or out since the last frame (see update()).
static bool usbChangedThisFrame = false;

void HalGPIO::beginFrame() {
  ++frameNo;
  usbChangedThisFrame = false;
  kindlePowerLogFrame();
  // Clear the press/release edge latches once per frame. See update() for why
  // this is deliberately separate from the SDL poll.
  for (int i = 0; i < NUM_BUTTONS; i++) {
    pressedThisFrame[i] = false;
    releasedThisFrame[i] = false;
  }
  capacitivePagePressedThisFrame = false;
  touchState.pressedThisFrame = false;
  touchState.releasedThisFrame = false;
  touchState.activityThisFrame = false;
  touchState.longPressThisFrame = false;
  homeKeyPressedThisFrame = false;
  homeKeyTappedThisFrame = false;
  homeKeyLongPressedThisFrame = false;
}

void HalGPIO::update() {
  // Per-frame press/release edges are intentionally NOT cleared here; that
  // happens once per frame in beginFrame(). The firmware calls update() several
  // times within a single frame (e.g. CrossPointWebServerActivity polls input
  // between handleClient() bursts, on top of the top-of-loop gpio.update() in
  // main.cpp). If edges were cleared on every update(), a key press drained by
  // an earlier update() would be wiped before a later update()'s wasPressed()
  // check could observe it — which made Back/Exit require repeated presses.
  // Latching edges for the whole frame keeps wasPressed() stable across all
  // update() calls in that frame, matching the on-device InputManager.

  // Kindle: touchscreen and power key events, then the deferred releases
  // (a release that arrived in the same poll as its press is reported one
  // frame later, so the firmware sees the press as held).
  pollKindleTouch();
  if (powerReleasePending && frameNo > powerPressFrame) {
    powerReleasePending = false;
    syntheticButtonDown[HalGPIO::BTN_POWER] = false;
    releasedThisFrame[HalGPIO::BTN_POWER] = true;
  }
  releasePendingPageKeys();
  pollAutoFlip();
  if (coverPressPending && frameNo > coverPressFrame && millis() >= coverHoldUntil) {
    coverPressPending = false;
    syntheticButtonDown[HalGPIO::BTN_POWER] = false;
    releasedThisFrame[HalGPIO::BTN_POWER] = true;
  }
  pollCover();
  pollKindleScreensaver();
  kindle_maint::poll();  // bare: Maintenance access helper
  kindle_link::poll();   // bare: the reader's Wi-Fi link (KindleLink.h)
  kindle_serve::poll();  // bare: file transfer idle and link checks (KindleServe.h)
  // Charger plugged or unplugged: latched for the whole frame, like the
  // button edges (the firmware redraws the battery icon on it).
  static int lastUsb = -1;
  const bool usb = isUsbConnected();
  if (lastUsb >= 0 && usb != (lastUsb == 1))
    usbChangedThisFrame = true;
  lastUsb = usb ? 1 : 0;
  kindlePowerLogTick();
  processSyntheticEvents();
  updateTouchHold();
  updateHomeKeyHold();
}

bool HalGPIO::isPressed(uint8_t buttonIndex) const {
  if (buttonIndex >= NUM_BUTTONS || !buttonAvailable(buttonIndex))
    return false;
  const uint8_t *state = SDL_GetKeyboardState(NULL);
  return state[buttonScancode[buttonIndex]] ||
         syntheticButtonDown[buttonIndex] || coverButtonDown[buttonIndex];
}

bool HalGPIO::rawInputActive() {
  for (uint8_t button = 0; button < NUM_BUTTONS; ++button) {
    if (isPressed(button)) return true;
  }
  return touchState.down || homeKeyDown;
}

bool HalGPIO::wasPressed(uint8_t buttonIndex) const {
  if (buttonIndex >= NUM_BUTTONS || !buttonAvailable(buttonIndex))
    return false;
  return pressedThisFrame[buttonIndex];
}

bool HalGPIO::wasReleased(uint8_t buttonIndex) const {
  if (buttonIndex >= NUM_BUTTONS || !buttonAvailable(buttonIndex))
    return false;
  return releasedThisFrame[buttonIndex];
}

bool HalGPIO::wasAnyPressed() const {
  for (int i = 0; i < NUM_BUTTONS; i++) {
    if (pressedThisFrame[i])
      return true;
  }
  return false;
}

bool HalGPIO::wasAnyReleased() const {
  for (int i = 0; i < NUM_BUTTONS; i++) {
    if (releasedThisFrame[i])
      return true;
  }
  return false;
}

unsigned long HalGPIO::getHeldTime() const {
  // Return the longest held time among all currently pressed buttons
  unsigned long now = SDL_GetTicks();
  unsigned long maxHeld = 0;
  const uint8_t *state = SDL_GetKeyboardState(NULL);
  for (int i = 0; i < NUM_BUTTONS; i++) {
    if (buttonAvailable(i) &&
        (state[buttonScancode[i]] || syntheticButtonDown[i] ||
         coverButtonDown[i]) &&
        buttonPressTime[i] > 0) {
      unsigned long held = now - buttonPressTime[i];
      if (held > maxHeld)
        maxHeld = held;
    }
  }
  return maxHeld;
}

unsigned long HalGPIO::getPowerButtonHeldTime() const {
  const uint8_t *state = SDL_GetKeyboardState(NULL);
  if ((!state[buttonScancode[BTN_POWER]] && !syntheticButtonDown[BTN_POWER]) ||
      buttonPressTime[BTN_POWER] == 0)
    return 0;
  return SDL_GetTicks() - buttonPressTime[BTN_POWER];
}

bool HalGPIO::wasCapacitivePagePressed() const {
  return capacitivePagePressedThisFrame;
}

bool HalGPIO::isCapacitivePagePressed(uint8_t buttonIndex) const {
  return buttonIndex < NUM_BUTTONS && coverButtonDown[buttonIndex];
}

bool HalGPIO::hasTouch() const { return BoardConfig::hasTouch(); }

bool HalGPIO::hasHomeKey() const { return BoardConfig::hasHomeKey(); }

bool HalGPIO::hasToggleSwitch() const {
  return BoardConfig::ACTIVE.input.toggleSwitch >= 0;
}

bool HalGPIO::isToggleSwitchOn() const {
  return hasToggleSwitch() && toggleSwitchOn;
}

bool HalGPIO::wasHomeKeyPressed() const { return homeKeyPressedThisFrame; }

bool HalGPIO::wasHomeKeyTapped() const { return homeKeyTappedThisFrame; }

bool HalGPIO::wasHomeKeyLongPressed() const {
  return homeKeyLongPressedThisFrame;
}

bool HalGPIO::wasTouchTap(float &nx, float &ny) const {
  if (!touchState.releasedThisFrame || touchState.movedBeyondTapSlop ||
      touchState.suppressed)
    return false;
  nx = touchState.startNx;
  ny = touchState.startNy;
  return true;
}

bool HalGPIO::wasTouchDown(float &nx, float &ny) const {
  if (!touchState.pressedThisFrame)
    return false;
  nx = touchState.startNx;
  ny = touchState.startNy;
  return true;
}

bool HalGPIO::wasTouchReleased() const { return touchState.releasedThisFrame; }

bool HalGPIO::wasTouchReleasedAt(float &nx, float &ny) const {
  if (!wasTouchReleased())
    return false;
  nx = touchState.currentNx;
  ny = touchState.currentNy;
  return true;
}

bool HalGPIO::isTouchTapCandidate(float &nx, float &ny,
                                  unsigned long &heldMs) const {
  if (!touchState.down || touchState.movedBeyondTapSlop ||
      touchState.suppressed) {
    heldMs = 0;
    return false;
  }
  nx = touchState.startNx;
  ny = touchState.startNy;
  heldMs = SDL_GetTicks() - touchState.pressedAt;
  return true;
}

bool HalGPIO::isTouchHeldAt(float &nx, float &ny) const {
  if (!touchState.down || touchState.suppressed)
    return false;
  nx = touchState.currentNx;
  ny = touchState.currentNy;
  return true;
}

bool HalGPIO::wasTouchLongPress(float &nx, float &ny) const {
  if (!touchState.longPressThisFrame || touchState.suppressed)
    return false;
  nx = touchState.startNx;
  ny = touchState.startNy;
  return true;
}

void HalGPIO::suppressTouchContact() {
  if (touchState.down || touchState.releasedThisFrame)
    touchState.suppressed = true;
}

unsigned long HalGPIO::lastTouchHeldMs() const { return touchState.lastHeldMs; }

bool HalGPIO::wasSwipe(float &nxStart, float &nyStart, float &nxEnd,
                       float &nyEnd) const {
  // Kindle: swipes in all directions, as in stock touch CrossPoint (page
  // turns, list scrolling, top-edge pull-down = light, bottom-edge swipe up
  // = reader menu). Taps work alongside them.
  if (!touchState.releasedThisFrame || touchState.suppressed ||
      touchState.lastHeldMs > TOUCH_SWIPE_MAX_MS)
    return false;
  const float dx =
      (touchState.currentNx - touchState.startNx) * kindle_geometry::get().width;
  const float dy =
      (touchState.currentNy - touchState.startNy) * kindle_geometry::get().height;
  if (std::abs(dx) < TOUCH_SWIPE_MIN_PX && std::abs(dy) < TOUCH_SWIPE_MIN_PX)
    return false;
  nxStart = touchState.startNx;
  nyStart = touchState.startNy;
  nxEnd = touchState.currentNx;
  nyEnd = touchState.currentNy;
  return true;
}

bool HalGPIO::wasTouchActivity() const { return touchState.activityThisFrame; }
void HalGPIO::setSharedConfirmPowerShortPressEmitsPower(bool /*enabled*/) {}

bool HalGPIO::consumeSimulatorSleepRequest() {
  const bool requested = simulatorSleepRequested;
  simulatorSleepRequested = false;
  return requested;
}

HalGPIO::WakeupReason HalGPIO::getWakeupReason() const {
  if (SimulatorLifecycle::consumeWakeReason() ==
      SimulatorLifecycle::WakeReason::PowerButton) {
    return WakeupReason::PowerButton;
  }
  return WakeupReason::Other;
}
// Kindle: the charger's `online` on an Oasis 3 (max77796); elsewhere always
// true, as before (KindleBatteryWatch.cpp).
bool HalGPIO::isUsbConnected() const { return kindle_battery::usbConnected(); }
bool HalGPIO::wasUsbStateChanged() const { return usbChangedThisFrame; }

static void kindleRun(const char *cmd) {
  const int rc = std::system(cmd);
  std::fprintf(stderr, "[kindle] %s -> %d\n", cmd, rc);
}

// Time the system spent suspended so far: CLOCK_BOOTTIME keeps counting in
// suspend, CLOCK_MONOTONIC does not.
static double suspendedSeconds() {
  timespec boot{}, mono{};
  clock_gettime(CLOCK_BOOTTIME, &boot);
  clock_gettime(CLOCK_MONOTONIC, &mono);
  return (boot.tv_sec - mono.tv_sec) + (boot.tv_nsec - mono.tv_nsec) / 1e9;
}

static double clockSeconds(clockid_t clock) {
  timespec t{};
  clock_gettime(clock, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

// Seconds since boot, suspended time included (as far as the kernel counts it).
static double bootSeconds() { return clockSeconds(CLOCK_BOOTTIME); }

// Cover (hall sensor): 1 = magnet present = cover closed. The PW3 exposes it
// as /sys/devices/system/wario_hall/wario_hall0/hall_detect; other models use
// the same name under their own board prefix or a platform device, so search.
static std::string hallPath() {
  static std::string path = [] {
    std::string found;
    if (const char *forced = std::getenv("CPK_HALL_PATH"); forced && *forced)
      return std::string(forced);  // tests
    // PW3: /sys/devices/system/wario_hall/wario_hall0; Scribe:
    // /sys/devices/platform/eink_hall (reads 0 with the cover open).
    for (const char *pattern : {"/sys/devices/system/*hall*/*hall*/hall_detect",
                                "/sys/devices/platform/*hall*/hall_detect"}) {
      glob_t g{};
      if (glob(pattern, 0, nullptr, &g) == 0 && g.gl_pathc > 0)
        found = g.gl_pathv[0];
      globfree(&g);
      if (!found.empty())
        break;
    }
    return found;
  }();
  return path;
}

// Bare Oasis 3: the hall sensor's GPIO line (KindleCoverGpio.h), when
// chooseCoverSource set it up. Its value file is read, never its events.
static bool coverGpioOn = false;
static int coverGpioLine = -1;
static std::string coverGpioPath;
static int coverGpioClosedLevel = 1;
static kindle_cover_gpio::Tracker coverGpioTracker{kindle_input::kCoverDebounceMs};

// -1 = unknown (logged once: it never sleeps, and wakes like an open cover),
// 0 = open, 1 = closed.
static int coverGpioClosed() {
  const int level = kindle_cover_gpio::readLevel(coverGpioPath.c_str());
  if (level < 0) {
    static bool logged = false;
    if (!logged) {
      logged = true;
      std::fprintf(stderr, "[kindle] cover: GPIO %d value unreadable or not 0/1; "
                           "treated as open\n", coverGpioLine);
    }
  }
  return kindle_cover_gpio::coverFromLevel(level, coverGpioClosedLevel);
}

// -1 = no sensor, 0 = open, 1 = closed. The GPIO line or the sysfs file
// where there is one, else the lid switch input device (Oasis 3 with
// CPK_COVER_GPIO=off; see chooseCoverSource).
static int coverClosed() {
  if (coverGpioOn)
    return coverGpioClosed();
  const std::string &path = hallPath();
  if (path.empty())
    return kindle_input::coverState();
  int value = -1;
  if (FILE *f = std::fopen(path.c_str(), "r")) {
    if (std::fscanf(f, "%d", &value) != 1)
      value = -1;
    std::fclose(f);
  }
  return value < 0 ? -1 : (value ? 1 : 0);
}

// True when the cover is the lid switch input device read in edge mode
// (kindle_input::coverEvents): its reported state is never used.
static bool coverEdges() { return hallPath().empty() && kindle_input::coverEdgeMode(); }

// Bare Oasis 3: sets up the cover's GPIO line (exported if needed) and takes
// its level now as the baseline, so a cover closed at start-up (or at the
// restart after a wake) never sleeps by itself. False, logged, when it is
// off or cannot be used: then the input device is used (edge mode).
static bool setUpCoverGpio() {
  if (!kindle_system::bare() || std::strcmp(kindle_screen::deviceName(), "Oasis 3") != 0)
    return false;
  kindle_cover_gpio::Config config;
  if (const char *problem = kindle_cover_gpio::readConfig(std::getenv("CPK_COVER_GPIO"),
                                                          std::getenv("CPK_COVER_GPIO_CLOSED"),
                                                          config)) {
    std::fprintf(stderr, "[kindle] cover: GPIO not used (%s)\n", problem);
    return false;
  }
  if (!config.enabled) {
    std::fprintf(stderr, "[kindle] cover: GPIO off (CPK_COVER_GPIO=off)\n");
    return false;
  }
  const char *testPath = std::getenv("CPK_TEST_COVER_GPIO_PATH");
  const bool testing = testPath && *testPath;
  std::string path;
  if (testing) {
    path = testPath;
  } else {
    if (const char *problem = kindle_cover_gpio::ensureExported(config.line)) {
      std::fprintf(stderr, "[kindle] cover: GPIO %d not used (%s)\n", config.line, problem);
      return false;
    }
    path = kindle_cover_gpio::valuePath(config.line);
  }
  const int level = kindle_cover_gpio::readLevel(path.c_str());
  if (level < 0) {
    std::fprintf(stderr, "[kindle] cover: GPIO %d not used (value unreadable or not 0/1)\n",
                 config.line);
    return false;
  }
  coverGpioOn = true;
  coverGpioLine = config.line;
  coverGpioPath = path;
  coverGpioClosedLevel = config.closedLevel;
  const int closed = kindle_cover_gpio::coverFromLevel(level, config.closedLevel);
  coverGpioTracker.start(closed);
  std::fprintf(stderr, "[kindle] cover: GPIO %d (%s), level mode, %d = closed; %s\n",
               config.line, testing ? "test path, CPK_TEST_COVER_GPIO_PATH" : path.c_str(),
               config.closedLevel, closed ? "closed" : "open");
  return true;
}

// Kindle: where the cover state comes from, chosen once at start-up and
// logged: the hall sensor's sysfs file where there is one (PW3, Scribe), the
// hall sensor's GPIO line on a bare Oasis 3 (setUpCoverGpio), else an input
// device with a lid switch (Oasis 3: hall_sensor_disp), else none. Where
// powerd owns sleep it owns the cover too, and none is read.
static void chooseCoverSource() {
  if (powerdOwnsSleep()) {
    std::fprintf(stderr, "[kindle] cover: left to powerd\n");
    return;
  }
  const std::string &path = hallPath();
  if (!path.empty()) {
    const int state = coverClosed();
    std::fprintf(stderr, "[kindle] cover: %s (sysfs), %s\n", path.c_str(),
                 state == 1 ? "closed" : state == 0 ? "open" : "state unknown");
    return;
  }
  if (setUpCoverGpio())
    return;
  if (!kindle_input::openCover())  // logs the device it found
    std::fprintf(stderr, "[kindle] cover: not found\n");
}

// Interrupt counts from /proc/interrupts, keyed by the line's name part.
// Comparing them before and after a suspend shows what woke the Kindle.
static std::vector<std::pair<std::string, long long>> readInterrupts() {
  std::vector<std::pair<std::string, long long>> out;
  FILE *f = std::fopen("/proc/interrupts", "r");
  if (!f)
    return out;
  char line[256];
  while (std::fgets(line, sizeof(line), f)) {
    char *colon = std::strchr(line, ':');
    if (!colon)
      continue;
    long long count = 0;
    char *rest = colon + 1;
    // Sum the per-CPU columns (numbers right after the colon).
    for (;;) {
      char *end = nullptr;
      const long long v = std::strtoll(rest, &end, 10);
      if (end == rest)
        break;
      count += v;
      rest = end;
    }
    std::string name(line, colon - line);
    std::string tail(rest);
    while (!tail.empty() && (tail.back() == '\n' || tail.back() == ' '))
      tail.pop_back();
    size_t start = tail.find_first_not_of(' ');
    name += start == std::string::npos ? "" : " " + tail.substr(start);
    out.emplace_back(name, count);
  }
  std::fclose(f);
  return out;
}

static void logInterruptChanges(const std::vector<std::pair<std::string, long long>> &before) {
  const auto after = readInterrupts();
  std::string changed;
  for (const auto &a : after) {
    for (const auto &b : before) {
      if (a.first == b.first && a.second != b.second) {
        // Skip the always-busy timer lines.
        if (a.first.find("timer") != std::string::npos ||
            a.first.find("Timer") != std::string::npos)
          break;
        char buf[160];
        std::snprintf(buf, sizeof(buf), "\n    %s +%lld", a.first.c_str(), a.second - b.second);
        changed += buf;
        break;
      }
    }
  }
  std::fprintf(stderr, "[kindle] interrupts during suspend:%s\n",
               changed.empty() ? " (none changed)" : changed.c_str());
}

// Bare system: the program that suspends the Kindle (CPK_SUSPEND_CMD,
// KindleSuspend.h), or nullptr. Never used under the Kindle framework.
static const char *suspendCommand() {
  const char *cmd = std::getenv("CPK_SUSPEND_CMD");
  return kindle_system::bare() && cmd && *cmd ? cmd : nullptr;
}

// Bare system with CPK_SUSPEND_CMD: run it; it takes Wi-Fi down, suspends,
// and returns after the wake with Wi-Fi back. Same result as suspendOnce().
// The path is not logged (it may hold a user name).
static double suspendByCommand(const char *cmd) {
  if (const char *problem = kindle_suspend::commandProblem(cmd)) {
    std::fprintf(stderr, "[kindle] CPK_SUSPEND_CMD refused (%s); soft sleep\n", problem);
    return -1;
  }
  const double suspendedBefore = suspendedSeconds();
  const double wallBefore = clockSeconds(CLOCK_REALTIME);
  const double bootBefore = clockSeconds(CLOCK_BOOTTIME);
  const double monoBefore = clockSeconds(CLOCK_MONOTONIC);
  kindlePowerLogNote("going to sleep");
  const auto irqBefore = readInterrupts();
  std::fprintf(stderr, "[kindle] running CPK_SUSPEND_CMD\n");
  const int rc = kindle_suspend::runCommand(cmd);
  const double wall = clockSeconds(CLOCK_REALTIME) - wallBefore;
  // On the Oasis 3 (kernel 4.1.15) the kernel's own suspended time
  // (BOOTTIME - MONOTONIC) came out at 2-3 s for sleeps of 17 s and more by
  // the wall clock, so all clocks are logged and the wall clock is reported.
  std::fprintf(stderr,
               "[kindle] CPK_SUSPEND_CMD took %.1f s by the wall clock, %.1f s CLOCK_BOOTTIME, "
               "%.1f s CLOCK_MONOTONIC; kernel suspended time %.1f s\n",
               wall, clockSeconds(CLOCK_BOOTTIME) - bootBefore,
               clockSeconds(CLOCK_MONOTONIC) - monoBefore, suspendedSeconds() - suspendedBefore);
  if (rc != 0) {
    std::fprintf(stderr, "[kindle] CPK_SUSPEND_CMD failed (exit %d); soft sleep\n", rc);
    return -1;
  }
  std::fprintf(stderr, "[kindle] CPK_SUSPEND_CMD done (exit 0)\n");
  logInterruptChanges(irqBefore);
  kindlePowerLogNote("woke up");
  // Only logged: the re-suspend gap uses CLOCK_BOOTTIME, which never runs
  // backwards. The wall clock can be set while the program runs (e.g. by
  // NTP once Wi-Fi is back), so it is not trusted for anything else, and a
  // negative value would read as a failure.
  return std::max(0.0, wall);
}

// Suspend the SoC directly: write "mem" to /sys/power/state. Blocks until a
// wake source (power button, cover) resumes the system. Returns the seconds
// spent suspended, or a negative value if the kernel refused.
static double suspendOnce() {
  if (const char *cmd = suspendCommand())
    return suspendByCommand(cmd);
  // Bare system: Wi-Fi is managed outside CrossPoint and must be down before
  // a suspend, so CrossPoint suspends only when told to (CPK_SUSPEND_CMD, or
  // CPK_SUSPEND=1 to write the state itself); otherwise it stays on its sleep
  // screen ("soft sleep").
  if (kindle_system::bare() && !kindle_system::envOn("CPK_SUSPEND", false)) {
    std::fprintf(stderr, "[kindle] kernel suspend off on a bare system "
                         "(CPK_SUSPEND_CMD or CPK_SUSPEND=1 turns it on)\n");
    return -1;
  }
  const char *statePath = std::getenv("CPK_POWER_STATE_PATH");  // tests
  if (!statePath || !*statePath)
    statePath = "/sys/power/state";
  const double before = suspendedSeconds();
  kindlePowerLogNote("going to sleep");
  const auto irqBefore = readInterrupts();
  FILE *f = std::fopen(statePath, "w");
  if (!f) {
    std::fprintf(stderr, "[kindle] cannot open %s: %s\n", statePath, std::strerror(errno));
    return -1;
  }
  const bool ok = std::fputs("mem", f) >= 0 && std::fflush(f) == 0;
  const int err = errno;
  std::fclose(f);
  const double slept = suspendedSeconds() - before;
  if (!ok) {
    std::fprintf(stderr, "[kindle] suspend refused: %s\n", std::strerror(err));
    return -1;
  }
  logInterruptChanges(irqBefore);
  kindlePowerLogNote("woke up");
  return slept;
}

// The firmware has drawn its sleep screen. Put the Kindle to sleep and block
// until the user wakes it with the power button or by opening the cover.
//
// powerd is not involved: with the Kindle UI paused it never leaves Active
// (device logs), so CrossPoint suspends the kernel itself, the way KOReader
// does on Kobo. preventScreenSaver stays set so powerd keeps out of the way.
// If the kernel will not suspend, the sleep screen stays up ("soft sleep")
// and the first power press or cover opening wakes it. No input is ignored
// except what was queued before the sleep started.
//
// What woke it, after a suspend: a power press (its events may come just
// after the resume; they are read here, and the wake restart opens the
// devices afresh and ignores presses for 3 s), the cover opening (read from
// the sensor now, not from queued events), or something else (a timer).
// With the cover still closed and no press, it suspends again (GPIO cover
// with CPK_SUSPEND_CMD: with no press at all, see resuspendAfterResume); with
// CPK_SUSPEND_CMD at most once every kResuspendGapSec (each suspend there
// takes Wi-Fi down and up), waiting on the sleep screen in between.
// The lid switch in edge mode (coverEdges) has no state to read: any cover
// event while asleep is a wake, and "still closed" means the cover started
// this sleep and no key press or cover event came since.
static constexpr double kResuspendGapSec = 10.0;

// Soft sleep: the sleep screen stays up until a power press or the cover
// opening (or quit), or until ms pass (ms < 0: no limit). True when woken.
static bool waitOnSleepScreen(long ms) {
  const unsigned long start = millis();
  const bool edges = coverEdges();
  int lastCover = edges ? -1 : coverClosed();
  while (ms < 0 || millis() - start < static_cast<unsigned long>(ms)) {
    if (quitRequested.load())
      return true;
    kindle_battery::tickAsleep();  // bare: an empty battery powers off
    if (kindle_input::waitForPowerPress(250)) {
      std::fprintf(stderr, "[kindle] woken (power key)\n");
      return true;
    }
    if (edges) {
      if (kindle_input::coverEvents() > 0) {
        std::fprintf(stderr, "[kindle] woken (cover event)\n");
        return true;
      }
      continue;
    }
    const int cover = coverClosed();
    if (lastCover == 1 && cover == 0) {
      std::fprintf(stderr, "[kindle] woken (cover opened)\n");
      return true;
    }
    lastCover = cover;
  }
  return false;
}

// Tests (no power key device off-device): CPK_TEST_RESUME_KEY=<n> reports a
// power press with the n-th resume of this process (1 = the first).
static bool testResumeKey() {
  static const long wanted = [] {
    const char *v = std::getenv("CPK_TEST_RESUME_KEY");
    return v && *v ? std::atol(v) : 0L;
  }();
  static long resumes = 0;
  if (wanted <= 0 || ++resumes != wanted)
    return false;
  std::fprintf(stderr, "[kindle] test: power key with resume %ld\n", resumes);
  return true;
}

static void kindleSleepUntilWake(bool fromCover) {
  std::fprintf(stderr, "[kindle] going to sleep%s\n", fromCover ? " (cover)" : "");
  // Let the panel finish drawing the sleep screen before the EPDC loses
  // power, then drop the press (and release) that started the sleep.
  delay(1500);
  kindle_input::waitForPowerPress(0);

  int spurious = 0;
  double lastStart = -1;  // bootSeconds() when the last suspend began
  const bool edges = coverEdges();
  for (;;) {
    if (quitRequested.load())
      return;
    // Edge mode: the cover moved again since the sleep began (e.g. opened
    // right after closing, past the debounce time): that is a wake.
    if (edges && kindle_input::coverEvents() > 0) {
      std::fprintf(stderr, "[kindle] woken (cover event before suspending)\n");
      return;
    }
    // Level sources: the cover closed to start this sleep and is open again
    // before the suspend (the open's wake signal came while still awake and
    // would be lost): that is a wake too.
    if (!edges && fromCover && coverClosed() == 0) {
      std::fprintf(stderr, "[kindle] woken (cover opened before suspending)\n");
      return;
    }
    if (lastStart >= 0 && suspendCommand()) {
      const double wait = kResuspendGapSec - (bootSeconds() - lastStart);
      if (wait > 0) {
        std::fprintf(stderr, "[kindle] suspending again in %.0f s\n", wait);
        if (waitOnSleepScreen(static_cast<long>(wait * 1000)))
          return;
      }
    }
    lastStart = bootSeconds();
    const double slept = suspendOnce();
    // CPK_SUSPEND_CMD's exit 0 means it slept, however short it looked.
    if (slept < 0 || (slept < 0.5 && !suspendCommand())) {
      // Refused or returned at once: soft sleep, wait for a press or the cover.
      std::fprintf(stderr, "[kindle] no suspend (%.1f s); waiting on the sleep screen\n",
                   slept < 0 ? 0.0 : slept);
      waitOnSleepScreen(-1);
      return;
    }
    // Resumed after a real suspend. Bare: an empty battery (the fuel gauge
    // may be what woke it) powers off here instead of sleeping again.
    kindle_battery::checkAfterResume();
    // Find out why.
    const bool key = kindle_input::waitForPowerPress(300) || testResumeKey();
    if (edges) {
      // Edge mode: a key press or any cover event is the user. Neither: a
      // spurious wake (e.g. a timer); back to sleep if the cover started
      // this sleep, as the cover is then still closed.
      const int events = kindle_input::coverEvents();
      std::fprintf(stderr, "[kindle] resumed after %.0f s (key=%d cover events=%d)\n", slept,
                   key ? 1 : 0, events);
      if (!key && events == 0 && fromCover && (suspendCommand() || ++spurious < 50)) {
        std::fprintf(stderr, "[kindle] no key and no cover event: suspending again\n");
        continue;
      }
      std::fprintf(stderr, "[kindle] woken (%s)\n",
                   key ? "power key" : events > 0 ? "cover event" : "resume");
      return;
    }
    const int cover = coverClosed();
    std::fprintf(stderr, "[kindle] resumed after %.0f s suspended (key=%d cover=%d)\n",
                 slept, key ? 1 : 0, cover);
    // GPIO cover with the suspend command (bare Oasis 3): the button and the
    // cover opening both wake through the power key, so a resume without a
    // press is unexplained, whatever the cover reads (resuspendAfterResume).
    // The rate limit and the sleep-screen wait above still apply.
    if (coverGpioOn && suspendCommand()) {
      if (kindle_cover_gpio::resuspendAfterResume(key, cover, fromCover)) {
        std::fprintf(stderr, "[kindle] no key press: unexplained wake, suspending again\n");
        continue;
      }
      std::fprintf(stderr, "[kindle] woken (%s)\n",
                   key ? "power key" : "cover open, no key press");
      return;
    }
    // A wake with the cover still closed and no power press is spurious
    // (e.g. a timer): go back to sleep. Anything else is the user. Without
    // the command's rate limit, give up after 50 in a row.
    if (!key && cover == 1 && (suspendCommand() || ++spurious < 50))
      continue;
    std::fprintf(stderr, "[kindle] woken (%s)\n",
                 key ? "power key" : cover == 0 ? "cover open" : "resume");
    return;
  }
}

// CrossPoint asked to sleep (auto-sleep timeout, menu) where powerd owns
// sleep: press powerd's virtual power button (as KOReader's toggleSuspend),
// then wait for the screensaver to come and go (SIGUSR2, SIGUSR1 from the
// launcher's powerd watcher). The process is frozen while suspended.
static bool waitWhileScreensaver(int ms) {
  for (int t = 0; t < ms; t += 100) {
    if (!kindleScreensaverUp.load() || quitRequested.load())
      return false;
    delay(100);
    screensaverFlagStale();
  }
  return kindleScreensaverUp.load() && !quitRequested.load();
}

// Set when the Kindle's screensaver (power button, cover, powerd's idle
// timer) started this sleep rather than CrossPoint (pollKindleScreensaver).
static bool sleepFromScreensaver = false;

static void powerdSleepUntilWake() {
  const bool fromScreensaver = sleepFromScreensaver;
  sleepFromScreensaver = false;
  if (fromScreensaver && !kindleScreensaverUp.load()) {
    // The Kindle slept and woke again while the sleep screen was rendering
    // (powerd may suspend at any moment). Pressing powerd's button now would
    // put it straight back to sleep.
    std::fprintf(stderr, "[kindle] Kindle screensaver already gone: waking\n");
    return;
  }
  if (!kindleScreensaverUp.load()) {
    std::fprintf(stderr, "[kindle] asking the Kindle to sleep (powerd)\n");
    kindleRun("lipc-set-prop -i com.lab126.powerd powerButton 1 >/dev/null 2>&1");
    for (int i = 0; i < 50 && !kindleScreensaverUp.load(); ++i) {
      if (quitRequested.load())
        return;
      delay(100);
    }
    if (!kindleScreensaverUp.load()) {
      std::fprintf(stderr, "[kindle] powerd did not show its screensaver; staying awake\n");
      return;
    }
  }
  // The Kindle may draw its own screensaver as it goes down. If it does, put
  // CrossPoint's sleep screen (the last frame, rendered just before this)
  // back over it; checked twice in case the Kindle's is slow. redrawLast()
  // does nothing when the panel still shows our frame, so no extra flash.
  // powerd may suspend the machine at any point; each step checks that the
  // screensaver is still up.
  for (int waitMs : {900, 1600}) {
    if (!waitWhileScreensaver(waitMs))
      break;
    if (kindle_screen::redrawLast())
      std::fprintf(stderr, "[kindle] sleep screen redrawn over the Kindle's\n");
  }
  while (kindleScreensaverUp.load() && !quitRequested.load()) {
    delay(200);
    screensaverFlagStale();  // a missed outOfScreenSaver must not keep us asleep
  }
  std::fprintf(stderr, "[kindle] woken (powerd)\n");
}

// Where powerd owns sleep (Kindle 8th gen), its screensaver is the only sign
// that the power button was pressed or the cover closed: the launcher sends
// SIGUSR2 on goingToScreenSaver. Treat it as a power press, so CrossPoint
// renders its own sleep screen (the book cover, as on other devices) and
// enters startDeepSleep(), which puts that screen back over the Kindle's.
static void pollKindleScreensaver() {
  static bool seen = false;
  const bool up = kindleScreensaverUp.load();
  if (up && !seen && powerdOwnsSleep()) {
    std::fprintf(stderr, "[kindle] Kindle screensaver: showing CrossPoint's sleep screen\n");
    sleepFromScreensaver = true;
    pressedThisFrame[HalGPIO::BTN_POWER] = true;
    syntheticButtonDown[HalGPIO::BTN_POWER] = true;
    buttonPressTime[HalGPIO::BTN_POWER] = std::max<uint32_t>(1, SDL_GetTicks() - 600);
    coverPressPending = true;
    coverPressFrame = frameNo;
  }
  seen = up;
}

// The cover asks for sleep (edge mode or the GPIO line): a power press, held
// up to kCoverHoldMs so a close just after a wake is not lost.
static void coverSleepPress() {
  pressedThisFrame[HalGPIO::BTN_POWER] = true;
  syntheticButtonDown[HalGPIO::BTN_POWER] = true;
  buttonPressTime[HalGPIO::BTN_POWER] = std::max<uint32_t>(1, SDL_GetTicks() - 600);
  coverPressPending = true;
  coverPressFrame = frameNo;
  coverHoldUntil = millis() + kCoverHoldMs;
  sleepFromCover = true;
}

// Cover closed while CrossPoint is running: same as a power press (sleep).
// Called from HalGPIO::update(); reads the sysfs sensor and the GPIO line
// twice a second, the lid switch every frame (cheap, and its events end the
// idle wait, so they must be drained).
static void pollCover() {
  // powerd handles the cover itself where it owns sleep (see powerdOwnsSleep).
  if (powerdOwnsSleep())
    return;
  if (coverGpioOn) {
    // Open -> closed, then closed for kCoverDebounceMs (coverGpioTracker).
    static unsigned long lastRead = 0;
    if (lastRead != 0 && millis() - lastRead < 500)
      return;
    lastRead = std::max<unsigned long>(1, millis());
    if (coverGpioTracker.sample(coverGpioClosed(), millis())) {
      std::fprintf(stderr, "[kindle] cover closed (GPIO): sleeping\n");
      coverSleepPress();
    }
    return;
  }
  if (coverEdges()) {
    // Edge mode: any cover event while awake means it was closed.
    if (kindle_input::coverEvents() > 0) {
      std::fprintf(stderr, "[kindle] cover event while awake: sleeping\n");
      coverSleepPress();
    }
    return;
  }
  static unsigned long lastRead = 0;
  static int last = -2;
  if (!hallPath().empty()) {
    if (millis() - lastRead < 500)
      return;
    lastRead = millis();
  }
  const int now = coverClosed();
  if (last == 0 && now == 1) {
    std::fprintf(stderr, "[kindle] cover closed: sleeping\n");
    pressedThisFrame[HalGPIO::BTN_POWER] = true;
    syntheticButtonDown[HalGPIO::BTN_POWER] = true;
    buttonPressTime[HalGPIO::BTN_POWER] = std::max<uint32_t>(1, SDL_GetTicks() - 600);
    coverPressPending = true;
    coverPressFrame = frameNo;
  }
  last = now;
}

void HalGPIO::startDeepSleep() {
  clearButtonState();
  // Bare: Wi-Fi and SSH never stay up across a sleep (nor after the wake
  // restart, which starts with access off).
  kindle_wifi::stopHelper("sleep");  // normally already stopped by leaving the screen
  kindle_serve::closeBeforeLeaving("sleep");  // file transfer: firewall, then servers
  kindle_link::downBeforeLeaving("sleep");  // the reader's own link, if up
  kindle_maint::offBeforeLeaving("sleep");
  if (std::getenv("CPK_FAKE_FB") && !std::getenv("CPK_TEST_SLEEP")) {
    // PC test runs have no powerd: behave like the old exit.
    std::fprintf(stderr, "[kindle] sleep requested (test run); exiting\n");
    quitRequested.store(true);
    return;
  }
  const bool fromCover = sleepFromCover;
  sleepFromCover = false;
  if (powerdOwnsSleep()) {
    powerdSleepUntilWake();
  } else {
    kindleSleepUntilWake(fromCover);
  }
  if (quitRequested.load())
    return;
  kindle_input::coverWoke();  // edge mode: cover bounce from the wake is ignored
  // powerd's idle timer kept running while we slept; restart it. (Not where
  // powerd owns sleep: there it must stay free to act on the button.)
  if (!powerdOwnsSleep() && !kindle_system::bare())
    kindleRun("lipc-set-prop com.lab126.powerd preventScreenSaver 1 >/dev/null 2>&1");
  // An ESP32 wakes from deep sleep by rebooting, and the firmware expects
  // exactly that (it reopens the book). Restart this process the same way.
  setenv("CPK_JUST_WOKE", "1", 1);
  kindle_input::keepCoverForRestart();
  SimulatorLifecycle::rebootAsPowerWake();
}

bool HalGPIO::verifyPowerButtonWakeup(unsigned long) { return true; }

HalGPIO gpio;
