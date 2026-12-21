// Kindle, bare system: "Maintenance access" state (see KindleMaintAccess.h and
// the helper contract in KindleMaint.h).
//
// The helper only ever runs from the main loop (setOn, poll,
// offBeforeLeaving), one at a time; the mutex guards what view() hands to the
// render task. Log lines name the state only: never the address, and a
// failure reason goes through the log scrubber first.

#include "KindleMaintAccess.h"

#include <cstdio>
#include <cstdlib>
#include <mutex>

#include "KindleMaint.h"
#include "KindlePrivacy.h"
#include "KindleSystem.h"

namespace kindle_maint {
namespace {

std::mutex mutex;
View shown;             // guarded by mutex
Child child;            // main loop only
Op childOp = Op::Off;
bool mayBeOn = false;   // "on" was started and no "off" has succeeded since
std::string pendingFailure;  // "off" after a failed "on": the reason to show after

const char* command() {
  const char* cmd = std::getenv("CPK_MAINT_CMD");
  return kindle_system::bare() && cmd && *cmd ? cmd : nullptr;
}

void logFailure(const std::string& reason) {
  std::string line = reason;
  kindle_privacy::scrubLogLine(line);
  std::fprintf(stderr, "[kindle] maintenance access: failed (%s)\n", line.c_str());
}

void publish(State state, const Outcome* outcome = nullptr, const std::string& reason = std::string()) {
  std::lock_guard<std::mutex> lock(mutex);
  shown.state = state;
  shown.address = outcome ? outcome->address : std::string();
  shown.port = outcome ? outcome->port : 0;
  shown.reason = reason;
  shown.elapsedSec = 0;
  ++shown.generation;
}

// Starts the helper; false (and Failed, logged) if it may not or cannot run.
bool launch(Op op) {
  const char* cmd = command();
  if (!cmd || !commandTrusted(cmd)) {
    std::fprintf(stderr, "[kindle] maintenance access: helper not trusted\n");
    publish(State::Failed, nullptr, "helper not trusted");
    return false;
  }
  if (!start(cmd, op, child)) {
    logFailure("could not start the helper");
    publish(State::Failed, nullptr, "failed");
    return false;
  }
  childOp = op;
  if (op == Op::On) mayBeOn = true;
  publish(op == Op::On ? State::Starting : State::Stopping);
  return true;
}

// The helper ended (or timed out): what it means.
void finish(const Outcome& o) {
  if (childOp == Op::On) {
    if (o.kind == Outcome::Kind::On) {
      std::fprintf(stderr, "[kindle] maintenance access: on\n");
      publish(State::On, &o);
      return;
    }
    // A failed or timed-out start may have left Wi-Fi or the server half up.
    logFailure(o.reason);
    pendingFailure = o.reason;
    if (!launch(Op::Off)) pendingFailure.clear();
    return;
  }
  // "off"
  if (o.kind == Outcome::Kind::Off) {
    mayBeOn = false;
    std::fprintf(stderr, "[kindle] maintenance access: off\n");
    if (!pendingFailure.empty()) {
      publish(State::Failed, nullptr, pendingFailure);
      pendingFailure.clear();
    } else {
      publish(State::Off);
    }
    return;
  }
  logFailure(o.reason);
  publish(State::Failed, nullptr, pendingFailure.empty() ? o.reason : pendingFailure);
  pendingFailure.clear();
}

}  // namespace

bool available() {
  static bool logged = false;
  const char* cmd = command();
  if (!cmd) return false;
  if (commandTrusted(cmd)) return true;
  if (!logged) {
    logged = true;
    std::fprintf(stderr, "[kindle] maintenance access: helper not trusted\n");
  }
  return false;
}

void setOn(bool on) {
  const State state = view().state;
  if (on) {
    if (state != State::Off && state != State::Failed) return;
    std::fprintf(stderr, "[kindle] maintenance access: starting\n");
    launch(Op::On);
    return;
  }
  if (state == State::Starting) {
    stop(child);  // cancelled: clean up with "off"
    std::fprintf(stderr, "[kindle] maintenance access: start cancelled\n");
  } else if (state != State::On) {
    return;
  }
  launch(Op::Off);
}

void poll() {
  if (!child.running()) return;
  int exitStatus = -1;
  const long limit = childOp == Op::On ? kOnTimeoutMs : kOffTimeoutMs;
  if (poll(child, exitStatus)) {
    finish(judge(childOp, false, exitStatus, child.raw, child.more));
    return;
  }
  const long elapsed = nowMs() - child.startedMs;
  if (elapsed >= limit) {
    stop(child);
    finish(judge(childOp, true, -1, child.raw, child.more));
    return;
  }
  std::lock_guard<std::mutex> lock(mutex);
  shown.elapsedSec = elapsed / 1000;
}

View view() {
  std::lock_guard<std::mutex> lock(mutex);
  return shown;
}

void offBeforeLeaving(const char* why) {
  if (!child.running() && !mayBeOn) return;
  std::fprintf(stderr, "[kindle] maintenance access: turning off (%s)\n", why);
  stop(child);  // a start or stop still running
  pendingFailure.clear();
  const char* cmd = command();
  if (!cmd || !commandTrusted(cmd)) {
    std::fprintf(stderr, "[kindle] maintenance access: helper not trusted\n");
    publish(State::Failed, nullptr, "helper not trusted");
    return;
  }
  const Outcome o = run(cmd, Op::Off, kOffTimeoutMs);
  if (o.kind == Outcome::Kind::Off) {
    mayBeOn = false;
    std::fprintf(stderr, "[kindle] maintenance access: off\n");
    publish(State::Off);
  } else {
    logFailure(o.reason);
    publish(State::Failed, nullptr, o.reason);
  }
}

}  // namespace kindle_maint
