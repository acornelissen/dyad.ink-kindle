// Entry point for the Kindle build of CrossPoint.
//
// Same frame loop as the desktop simulator, without SDL. The launcher script
// (kual/crosspoint/bin/crosspoint.sh) pauses the Kindle UI before starting us
// and resumes it after we exit.

#include <signal.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstring>

#include "Arduino.h"
#include "HalDisplay.h"
#include "HalGPIO.h"
#include "KindleBatteryWatch.h"
#include "KindleInput.h"
#include "KindleLink.h"
#include "KindleServe.h"
#include "KindleMaintAccess.h"
#include "KindleScreen.h"
#include "KindleSystem.h"
#include "KindleWifi.h"
#include "SimulatorLifecycle.h"

extern void setup();
extern void loop();
extern HalDisplay display;  // defined in main.cpp
extern std::atomic<bool> quitRequested;
extern std::atomic<bool> kindleScreensaverUp;  // HalGPIO.cpp
extern std::atomic<unsigned> kindleScreensaverRaised;  // HalGPIO.cpp
extern std::atomic<bool> kindleRestartRequested;  // HalGPIO.cpp (Home > Power > Restart CrossPoint)
extern std::atomic<bool> kindleUsbTransferRequested;  // HalGPIO.cpp (Home > USB transfer)
extern std::atomic<bool> kindleKindleRestartRequested;  // HalGPIO.cpp (Home > Power > Restart Kindle)

namespace {
volatile sig_atomic_t redrawRequested = 0;

// A signal (shutdown, Ctrl-C) always ends the process, even after Restart.
void onQuitSignal(int) {
  kindleRestartRequested.store(false);
  quitRequested.store(true);
}
// Sent by the launcher when powerd reports the Kindle left its screensaver
// (the stock UI may have drawn over the panel): repaint the last frame.
void onRedrawSignal(int) {
  kindleScreensaverUp.store(false);
  redrawRequested = 1;
}
// Sent by the launcher when powerd shows the Kindle screensaver (models where
// powerd owns sleep): touches are ignored until it is gone.
void onScreensaverSignal(int) {
  kindleScreensaverRaised.fetch_add(1);
  kindleScreensaverUp.store(true);
}
}  // namespace

int kindleProbe();  // Kindle: KindleProbe.cpp

int main(int argc, char **argv) {
  // Kindle: read-only device report for adding new models (bin/probe.sh).
  if (argc > 1 && std::strcmp(argv[1], "--probe") == 0) _exit(kindleProbe());
  setvbuf(stderr, nullptr, _IOLBF, 0);
  signal(SIGTERM, onQuitSignal);
  signal(SIGINT, onQuitSignal);
  signal(SIGHUP, onQuitSignal);
  signal(SIGUSR1, onRedrawSignal);
  // Bare system: no powerd, no screensaver; a stray SIGUSR2 must not leave
  // every touch dropped.
  signal(SIGUSR2, kindle_system::bare() ? SIG_IGN : onScreensaverSignal);
  signal(SIGPIPE, SIG_IGN);

  SimulatorLifecycle::initProcessArgs(argv);
  setup();
  while (!display.shouldQuit()) {
    // Clear input edge latches once per frame (see HalGPIO::update()).
    gpio.beginFrame();
    loop();
    // Bare: the battery (low warning, power-off when empty), between frames
    // so no activity code is half way through anything.
    kindle_battery::tick();
    if (redrawRequested) {
      redrawRequested = 0;
      if (kindle_screen::redrawLast())
        std::fprintf(stderr, "[kindle] redrawn: another program drew on the panel\n");
    }
    // Short pause between frames, like the desktop simulator. Input is
    // polled non-blocking from loop(); when idle, the patched main loop
    // blocks on the input devices instead (kindleIdleWait in HalGPIO.cpp).
    usleep(1000);
  }
  // Bare: Maintenance access off before Exit, Restart, Exit to Kindle and
  // USB transfer (and a signal): the next process starts with it off.
  // Bare: a Wi-Fi networks helper run still going is killed first (it would
  // be refused while Maintenance access changes anyway).
  kindle_wifi::stopHelper("leaving");
  // Bare: the reader's own Wi-Fi link goes down too (KindleLink.h).
  const char* leavingBecause = kindleRestartRequested.load()          ? "restart"
                               : kindleUsbTransferRequested.load()    ? "usb transfer"
                               : kindleKindleRestartRequested.load() ? "kindle restart"
                                                                      : "exit";
  // Bare: File transfer's firewall closes and its servers stop first.
  kindle_serve::closeBeforeLeaving(leavingBecause);
  kindle_link::downBeforeLeaving(leavingBecause);
  kindle_maint::offBeforeLeaving(leavingBecause);
  kindle_input::end();
  // Home > Power > Restart CrossPoint (bare system): start again as a fresh process, the same
  // way the launcher started this one (no wake markers; see SimulatorLifecycle).
  if (kindleRestartRequested.load()) {
    const char* byLauncher = std::getenv("CPK_RESTART_EXIT");
    if (byLauncher && std::strcmp(byLauncher, "1") == 0) {
      std::fprintf(stderr, "[kindle] restarting through the launcher (exit status %d)\n",
                   kindle_system::kRestartExitStatus);
      std::fflush(nullptr);
      _exit(kindle_system::kRestartExitStatus);
    }
    std::fprintf(stderr, "[kindle] restarting\n");
    SimulatorLifecycle::restartProcess();
  }
  std::fprintf(stderr, "[kindle] bye\n");
  // Skip global destructors: the render task never returns (see the
  // simulator's notes on _exit).
  _exit(SimulatorLifecycle::exitCode());
}
