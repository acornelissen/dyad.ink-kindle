#pragma once
// Kindle touchscreen and key input for the CrossPoint host build.
//
// Reads the multitouch evdev device directly (protocol A or B, or single-touch
// ABS_X/ABS_Y) and turns it into a small set of events in portrait panel
// coordinates normalized to 0..1 (as the touch controller reports them: the
// auto flip is applied by HalGPIO). Keys: the power key (every device that has
// one) and page-turn buttons (KEY_PAGEUP = previous, KEY_PAGEDOWN = next;
// CPK_PAGE_KEYS_SWAP=1 swaps them for the other hand). Gestures that have no hardware button on the
// Paperwhite are synthesized here:
//   two-finger tap        -> Home
// (Leaving CrossPoint is Home > "Power" > "Exit to Kindle", which asks first.)

#include <vector>

namespace kindle_input {

struct Event {
  enum class Type {
    Down, Move, Up, Cancel, HomeTap, PowerDown, PowerUp,
    PrevDown, PrevUp, NextDown, NextUp  // page-turn buttons (Oasis)
  } type;
  float u = 0.0f;  // 0 = left edge of the panel held upright
  float v = 0.0f;  // 0 = top edge
};

struct Orientation {
  bool swapAxes = false;
  bool mirrorX = false;
  bool mirrorY = false;
};

// Finds and grabs the touchscreen and page-turn buttons, finds the power key. `defaults` come from FBInk's device quirks;
// CPK_TOUCH_SWAP_XY / CPK_TOUCH_MIRROR_X / CPK_TOUCH_MIRROR_Y (0 or 1)
// override them.
bool begin(Orientation defaults);
// Non-blocking. Appends any events since the last call.
void poll(std::vector<Event>& out);

// Waits up to timeoutMs for a power key press (used while asleep). Returns
// true on a press. Other input is discarded.
bool waitForPowerPress(int timeoutMs);
// False on Kindles whose power button is not an input device (Kindle 8th
// gen: powerd reads it from the PMIC). Valid after begin().
bool hasPowerKey();
// True when a page-turn key device (KEY_PAGEUP/KEY_PAGEDOWN) was found.
// Valid after begin().
bool hasPageKeys();
// Blocks until the touchscreen, a key device or the cover switch has an event to read, or
// timeoutMs pass (a signal also ends the wait). Events are left queued.
void waitForInput(int timeoutMs);
// The same, also ending when extraFd (if >= 0) becomes readable.
void waitForInputOr(int extraFd, int timeoutMs);
// The Kindle is held turned round (bare Oasis 3 auto flip): the page-turn
// buttons swap, on top of CPK_PAGE_KEYS_SWAP. Applies to the next key event.
void setPageKeysFlipped(bool flipped);
// Releases the grab so the Kindle UI gets touches again.
void end();
// While true, CPK_DEBUG_TOUCH logs no contacts or keys (set while an
// on-screen keyboard shows: its taps would spell out a password).
void setQuiet(bool quiet);

// Cover switch: an input device with EV_SW and SW_LID (Oasis 3:
// hall_sensor_disp), found by capability and never grabbed (powerd reads it
// under the Kindle framework). Opens it (once); false if there is none.
//
// Two modes. Edge mode (default): the reported value is not used at all,
// because on the Oasis 3 it is not trustworthy (a change while suspended is
// not reflected, so it ends up inverted, and the value for "open" differed
// between runs). Each SW_LID event is one physical close or open: while
// awake it means "sleep", while asleep "wake" (coverEvents). Level mode
// (CPK_COVER_LEVEL=1), for a switch that reports the truth: Linux
// convention, SW_LID 1 = cover closed, CPK_COVER_INVERT=1 reads it the other
// way round (coverState); CPK_COVER_INVERT does nothing in edge mode.
//
// Tests: CPK_TEST_COVER=<ms>:<0|1>[,...] reports SW_LID with that value that
// many ms after openCover(), as if the device had (no device needed; first
// process only). CPK_TEST_COVER_AFTER_WAKE=<same> is used as CPK_TEST_COVER
// by the process started after the wake.
bool openCover();
// True when a cover switch was found and is read in edge mode.
bool coverEdgeMode();
// Level mode: -1 = no cover switch (or edge mode), 0 = open, 1 = closed.
// Reads the kernel's current state (EVIOCGSW) each time, after draining
// queued events, so a state missed while suspended cannot linger. Logs
// changes with CPK_DEBUG_TOUCH.
int coverState();
// Edge mode: reads the queued SW_LID events and returns how many count.
// An event less than kCoverDebounceMs after the last one that counted (or
// after coverWoke()) is bounce and ignored. Never blocks. CPK_DEBUG_TOUCH
// logs each event and whether it counted.
constexpr unsigned long kCoverDebounceMs = 1000;
int coverEvents();
// Edge mode: the Kindle just woke (for any reason: on the Oasis 3 a wake by
// opening the cover shows up as power key events). Cover events in the next
// kCoverDebounceMs are bounce.
void coverWoke();
// Edge mode, just before the wake restart (exec): keeps the cover device
// open across it, with the debounce time, so a close during the restart is
// not lost (CPK_COVER_KEEP, read and cleared by the next openCover()).
void keepCoverForRestart();

}  // namespace kindle_input
