#pragma once
// Kindle: which userspace CrossPoint runs on.
//
// Framework: the stock Kindle OS (powerd, lipc, cvm or KPPMainApp), started
// by kual/crosspoint/bin/crosspoint.sh. Bare: Kindle hardware with no Amazon
// daemons, e.g. an Alpine chroot on the Oasis 3 (bin/crosspoint-bare.sh).
// On a bare system nothing calls lipc: the front light is written to sysfs,
// sleep never goes through powerd, and network features follow the rule in
// KindleNet.h (outgoing only, through the CPK_WIFI_CMD helper's link).
//
// CPK_BARE=1 or 0 says which; unset, the system is bare when lipc-set-prop
// is not on PATH.

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace kindle_system {

inline bool onPath(const char* program) {
  const char* path = std::getenv("PATH");
  std::string dirs = path && *path ? path : "/usr/bin:/bin";
  size_t start = 0;
  while (start <= dirs.size()) {
    size_t end = dirs.find(':', start);
    if (end == std::string::npos) end = dirs.size();
    const std::string dir = end > start ? dirs.substr(start, end - start) : ".";
    if (access((dir + "/" + program).c_str(), X_OK) == 0) return true;
    start = end + 1;
  }
  return false;
}

inline bool bare() {
  static const bool on = [] {
    const char* v = std::getenv("CPK_BARE");
    const bool isBare = v && *v ? v[0] == '1' : !onPath("lipc-set-prop");
    std::fprintf(stderr, "[kindle] system: %s\n",
                 isBare ? "bare (no Amazon framework)" : "Kindle framework");
    return isBare;
  }();
  return on;
}

// Exit status of Home > Power > "Exit to Kindle" (bare only; was Boot stock Kindle): the
// launcher (bin/crosspoint-bare.sh) passes it on; what happens next is up to
// the system that started it. Startup failures use 3 and 4.
constexpr int kBootStockExitStatus = 10;
// Exit status of Home > Power > Restart CrossPoint when the launcher has said it
// restarts CrossPoint itself (bare, CPK_RESTART_EXIT=1 in the environment
// only): the launcher then runs again from the top, so a new launcher, new
// helpers and new defaults take effect, not only a new binary.
constexpr int kRestartExitStatus = 11;

// Exit status of Home > "USB transfer" (bare only, and only with CPK_USB_TRANSFER=1
// in the environment): the launcher passes it on; the system that started it
// offers the storage to a computer over USB and restarts the Kindle when the
// computer ejects it. CrossPoint itself does nothing with USB.
constexpr int kUsbTransferExitStatus = 12;

// Exit status of Home > Power > "Restart Kindle" (bare only, and only
// with CPK_KINDLE_RESTART=1 in the environment): the launcher passes it on;
// the system that started it shuts the Kindle down cleanly and reboots it
// into CrossPoint. CrossPoint itself reboots nothing.
constexpr int kKindleRestartExitStatus = 13;

// Boolean switch value: null or empty = fallback, 1/y/t = on, else off.
inline bool switchOn(const char* v, bool fallback) {
  if (!v || !*v) return fallback;
  return v[0] == '1' || v[0] == 'y' || v[0] == 'Y' || v[0] == 't' || v[0] == 'T';
}

// Boolean environment switch: unset or empty = fallback, 1/y/t = on.
inline bool envOn(const char* name, bool fallback) { return switchOn(std::getenv(name), fallback); }

}  // namespace kindle_system
