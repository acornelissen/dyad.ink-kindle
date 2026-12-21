#include "SimulatorLifecycle.h"
#include "HalGPIO.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

namespace {

constexpr const char *kWakeReasonEnv = "CROSSPOINT_SIM_WAKE_REASON";
constexpr const char *kInputScriptEnv = "CROSSPOINT_SIM_INPUT_SCRIPT";
constexpr const char *kInputScriptAfterWakeEnv =
    "CROSSPOINT_SIM_INPUT_SCRIPT_AFTER_WAKE";
constexpr const char *kScreenshotsEnv = "CROSSPOINT_SIM_SCREENSHOTS";
constexpr const char *kScreenshotsAfterWakeEnv =
    "CROSSPOINT_SIM_SCREENSHOTS_AFTER_WAKE";
char **gArgv = nullptr;
std::atomic<int> gExitCode{0};

void promoteAfterWakeValue(const char *target, const char *afterWake) {
  const char *value = std::getenv(afterWake);
  if (value) {
    setenv(target, value, 1);
  } else {
    unsetenv(target);
  }
  unsetenv(afterWake);
}

} // namespace

namespace SimulatorLifecycle {

void initProcessArgs(char **argv) { gArgv = argv; }

void setExitCode(int code) { gExitCode.store(code); }

int exitCode() { return gExitCode.load(); }

WakeReason consumeWakeReason() {
  const char *value = std::getenv(kWakeReasonEnv);
  if (!value) {
    return WakeReason::None;
  }

  unsetenv(kWakeReasonEnv);
  if (std::strcmp(value, "power") == 0) {
    return WakeReason::PowerButton;
  }
  return WakeReason::None;
}

// Re-executes this program with the same arguments (same pid). Shared by the
// wake restart and the Kindle menu's Restart.
[[noreturn]] static void execSelf() {
  if (!gArgv || !gArgv[0]) {
    std::fputs("SimulatorLifecycle: missing argv for reboot\n", stderr);
    _exit(1);
  }
  // The next process is a fresh one. Do not replay this process's script,
  // which would otherwise put every relaunched process back to sleep (or
  // restart it) forever. Tests can provide an explicit schedule for the next
  // process when they need to capture or terminate it.
  promoteAfterWakeValue(kInputScriptEnv, kInputScriptAfterWakeEnv);
  promoteAfterWakeValue(kScreenshotsEnv, kScreenshotsAfterWakeEnv);
  // Never a PATH search: the launcher's absolute path, else this very binary.
  if (gArgv[0] && gArgv[0][0] == '/')
    execv(gArgv[0], gArgv);
  execv("/proc/self/exe", gArgv);

  std::perror("execv");
  _exit(1);
}

[[noreturn]] void rebootAsPowerWake() {
  setenv(kWakeReasonEnv, "power", 1);
  // Retain the physical switch level when the host relaunches after sleep.
  if (gpio.hasToggleSwitch())
    setenv("CROSSPOINT_SIM_SLIDE_SWITCH",
           gpio.isToggleSwitchOn() ? "on" : "off", 1);
  execSelf();
}

// Kindle: a cold start, as from the launcher: no wake reason, so the firmware
// boots normally (no power-button wake checks).
[[noreturn]] void restartProcess() {
  unsetenv(kWakeReasonEnv);
  execSelf();
}

} // namespace SimulatorLifecycle
