#pragma once
// Kindle: the battery and the charger. On a bare system (no Amazon power
// daemon) nothing else stops a dying battery from cutting the power in the
// middle of a write, so CrossPoint watches it (rules in KindleBattery.h):
// a short warning once when it runs low, and a clean power-off when it is
// empty. Under the Kindle framework powerd owns all of that and this only
// answers usbConnected().
//
// Oasis 3 (max77796): capacity and voltage_now (mV) in
// /sys/class/power_supply/max77796-battery, online and charging in
// .../max77796-charger. Tests: CPK_TEST_BATTERY_DIR and CPK_TEST_CHARGER_DIR
// name folders read instead, CPK_TEST_POWEROFF a file that receives the word
// "poweroff" in place of the real power-off (then exit 0). All environment
// only.

namespace kindle_battery {

// HalGPIO::isUsbConnected(): the charger's `online` on an Oasis 3 with the
// max77796 charger (cached a few seconds); true elsewhere, as before. Any
// thread.
bool usbConnected();

// Frame loop (simulator_main.cpp, after loop()), bare only: a reading every
// kPollMs (the first one at once, a confirming one kConfirmGapMs after a
// critical one); shows the low warning; powers off when empty.
void tick();

// The sleep-screen wait (soft sleep and the wait between suspends), bare
// only: the same readings and power-off, no warning.
void tickAsleep();

// Right after every resume from suspend, before deciding to suspend again
// (bare only): a critical reading is confirmed 5 s later right there, and
// then the Kindle powers off instead of going back to sleep.
void checkAfterResume();

}  // namespace kindle_battery
