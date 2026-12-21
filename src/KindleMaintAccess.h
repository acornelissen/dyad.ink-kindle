#pragma once
// Kindle, bare system: the state of "Maintenance access" (Wi-Fi + SSH through
// the CPK_MAINT_CMD helper; KindleMaint.h has the contract). In memory only:
// off at every start. The helper runs in the background; the main loop
// drives it (poll(), from HalGPIO::update) and the Maintenance screen shows
// view(). Before every sleep, restart and exit offBeforeLeaving() turns it off
// and waits. The address is shown on screen only, never logged.

#include <string>

namespace kindle_maint {

enum class State { Off, Starting, On, Stopping, Failed };

struct View {
  State state = State::Off;
  std::string address;  // On
  int port = 0;         // On
  std::string reason;   // Failed
  long elapsedSec = 0;  // Starting, Stopping: seconds since the helper started
  unsigned generation = 0;  // changes with every state change
};

// Bare system with a trusted CPK_MAINT_CMD (checked now).
bool available();

// The switch: on starts "on" (Off, Failed); off stops a start in progress or
// runs "off" (Starting, On). Main loop only.
void setOn(bool on);

// Main loop: collects the helper's answer, enforces the time limits.
void poll();

// Any thread.
View view();

// Before sleep, restart and exit: if access may be on, stop any running
// helper and run "off", waiting for it (up to kOffTimeoutMs). Main loop only.
void offBeforeLeaving(const char* why);

}  // namespace kindle_maint
