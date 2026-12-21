#pragma once

namespace SimulatorLifecycle {

enum class WakeReason { None, PowerButton };

void initProcessArgs(char** argv);
WakeReason consumeWakeReason();
[[noreturn]] void rebootAsPowerWake();
// Kindle: re-executes the program as a fresh start (Home > Power > Restart CrossPoint, bare).
[[noreturn]] void restartProcess();
// Process exit status; a failed input script sets it to non-zero.
void setExitCode(int code);
int exitCode();

}  // namespace SimulatorLifecycle
