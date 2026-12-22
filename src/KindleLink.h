#pragma once
// Kindle, bare system: the reader's own Wi-Fi link. On a bare system the
// firmware's Wi-Fi (WiFi.begin, status, disconnect; WiFi.h) is mapped onto
// this: "the reader wants the link" is a request to the CPK_WIFI_CMD helper
// (KindleWifi.h) to join one of its saved networks (`up`), and "done with
// it" is `down`. The helper keeps the link itself if Maintenance access
// still uses it; the reader does not care.
//
// State lives in memory only and starts Down. Everything runs from the main
// loop without blocking it (poll()), one helper run at a time, except
// downNow(), which waits (at most kDownTimeoutMs) and is used before sleep
// and exit. Network names, addresses and the helper's reasons are never
// logged: the reason is shown on screen only.
//
//   requestUp   Down/Failed -> ComingUp -> (`up` ok) Up
//                                       -> (`up` error/timeout) Failed + `down`
//   release     ComingUp (kills `up`) / Up / Failed -> `down` -> Down
//   poll        while Up, `status` every kStatusEveryMs; "link down" = Failed
//   ownerGone   the screen that asked for the link closed: release
//
// The machine is not thread-safe; KindleLink.cpp holds the one instance
// behind a mutex. Host-tested in tests/kindle_link_test.cpp.

#include <string>
#include <utility>

#include "KindleWifi.h"

namespace kindle_link {

enum class State { Down, ComingUp, Up, Failed };

constexpr long kStatusEveryMs = 30 * 1000;

// The helper's reason when it has nothing to join (contract wording).
constexpr const char* kNoSavedNetwork = "no saved network";
constexpr const char* kLostReason = "Wi-Fi connection lost";

struct View {
  State state = State::Down;
  std::string reason;      // Failed: for the screen only, never logged
  long elapsedSec = 0;     // ComingUp: seconds since the request
  unsigned generation = 0; // changes with every state or reason change
};

inline const char* stateName(State s) {
  switch (s) {
    case State::Down:
      return "down";
    case State::ComingUp:
      return "coming up";
    case State::Up:
      return "up";
    case State::Failed:
      return "failed";
  }
  return "down";
}

class Machine {
 public:
  using TrustFn = bool (*)(const char* path);
  using LogFn = void (*)(const char* line);

  // cmd: the helper (absolute path), checked with `trusted` before every run.
  Machine(std::string cmd, TrustFn trusted, LogFn log) : cmd_(std::move(cmd)), trusted_(trusted), log_(log) {}

  // The reader wants the link. `owner` (may be null: keep the last one) is
  // the screen it is for; ownerGone(owner) releases it.
  void requestUp(const void* owner) {
    if (owner) owner_ = owner;
    want_ = Want::Up;
    if (view_.state == State::Up || view_.state == State::ComingUp) return;
    requestedMs_ = kindle_maint::nowMs();
    set(State::ComingUp, std::string());
    log("coming up");
    if (run_.running()) {
      if (runOp_ == kindle_wifi::Op::Down) return;  // up follows when down is done
      kindle_wifi::stop(run_);                       // a status check
    }
    start(kindle_wifi::Op::Up);
  }

  // The reader no longer needs the link.
  void release(const char* why) {
    owner_ = nullptr;
    const bool upRunning = run_.running() && runOp_ == kindle_wifi::Op::Up;
    want_ = Want::Down;
    if (run_.running() && runOp_ == kindle_wifi::Op::Down) {
      if (view_.state == State::ComingUp) set(State::Down, std::string());
      return;
    }
    if (run_.running()) kindle_wifi::stop(run_);  // an up (cancelled) or a status check
    if (view_.state != State::Down) set(State::Down, std::string());
    if (!mayBeUp_ && !upRunning) return;
    logWhy("going down", why);
    start(kindle_wifi::Op::Down);
  }

  // A screen closed; if it asked for the link, the link goes.
  void ownerGone(const void* owner) {
    if (owner && owner == owner_) release("screen closed");
  }

  // From the main loop: follows a helper run, never waits.
  void poll() {
    const long now = kindle_maint::nowMs();
    if (!run_.running()) {
      if (view_.state == State::Up && now - lastStatusMs_ >= limits_.statusEveryMs) start(kindle_wifi::Op::Status);
      return;
    }
    if (view_.state == State::ComingUp) {
      const long sec = (now - requestedMs_) / 1000;
      if (sec != view_.elapsedSec) view_.elapsedSec = sec;
    }
    int exitStatus = -1;
    if (kindle_wifi::poll(run_, exitStatus)) {
      finished(kindle_wifi::judge(runOp_, false, exitStatus, run_.out.lines, run_.out.overflow));
      return;
    }
    if (now - run_.startedMs >= limitMs(runOp_)) {
      kindle_wifi::stop(run_);
      finished(kindle_wifi::judge(runOp_, true, -1, run_.out.lines, run_.out.overflow));
    }
  }

  // Before sleep and exit: the link goes down now (waits for `down`, at most
  // its time limit). Nothing to do if no `up` ever ran or `down` already did.
  void downNow(const char* why) {
    owner_ = nullptr;
    want_ = Want::Down;
    if (run_.running()) kindle_wifi::stop(run_);
    if (view_.state != State::Down) set(State::Down, std::string());
    if (!mayBeUp_) return;
    logWhy("going down", why);
    if (!trusted_(cmd_.c_str())) {
      log("helper not trusted");
      return;
    }
    std::string none;
    const kindle_wifi::Result r = kindle_wifi::run(cmd_.c_str(), kindle_wifi::Op::Down, none, limits_.downMs);
    if (r.ok) {
      mayBeUp_ = false;
      log("down");
    } else {
      logFailure("down", r);
    }
  }

  // Time limits (tests shorten them).
  struct Limits {
    long upMs = kindle_wifi::kUpTimeoutMs;
    long downMs = kindle_wifi::kDownTimeoutMs;
    long statusMs = kindle_wifi::kStatusTimeoutMs;
    long statusEveryMs = kStatusEveryMs;
  };
  void setLimits(const Limits& l) { limits_ = l; }

  const View& view() const { return view_; }
  // An `up` ran and no `down` has succeeded since.
  bool mayBeUp() const { return mayBeUp_; }
  bool helperRunning() const { return run_.running(); }
  const void* owner() const { return owner_; }

 private:
  enum class Want { Down, Up };

  long limitMs(kindle_wifi::Op op) const {
    return op == kindle_wifi::Op::Up ? limits_.upMs : op == kindle_wifi::Op::Status ? limits_.statusMs : limits_.downMs;
  }

  void set(State s, const std::string& reason) {
    view_.state = s;
    view_.reason = reason;
    view_.elapsedSec = 0;
    ++view_.generation;
  }

  void log(const char* what) {
    if (!log_) return;
    std::string line = "[kindle] wifi link: ";
    line += what;
    log_(line.c_str());
  }
  void logWhy(const char* what, const char* why) {
    std::string line = what;
    line += " (";
    line += why ? why : "?";
    line += ")";
    log(line.c_str());
  }
  // Never the helper's own reason (it may name a network): only what kind
  // of failure it was.
  void logFailure(const char* op, const kindle_wifi::Result& r) {
    std::string line = op;
    line += " failed (";
    line += r.reason == "timed out" ? "timed out" : r.reason == "failed" ? "no valid answer" : "helper error";
    line += ")";
    log(line.c_str());
  }

  void start(kindle_wifi::Op op) {
    runOp_ = op;
    if (op == kindle_wifi::Op::Status) lastStatusMs_ = kindle_maint::nowMs();
    if (!trusted_(cmd_.c_str())) {
      log("helper not trusted");
      kindle_wifi::Result r;
      r.reason = "helper not trusted";
      finishedNotRun(op, r);
      return;
    }
    std::string none;
    if (!kindle_wifi::start(cmd_.c_str(), op, none, run_)) {
      log("could not start the helper");
      finishedNotRun(op, kindle_wifi::judge(op, false, -1, {}, false));
      return;
    }
    if (op == kindle_wifi::Op::Up) mayBeUp_ = true;
  }

  // A run that never started: an `up` fails without a cleanup `down` (it
  // cannot run either); mayBeUp stays as it was before the attempt.
  void finishedNotRun(kindle_wifi::Op op, const kindle_wifi::Result& r) {
    if (op == kindle_wifi::Op::Up) {
      want_ = Want::Down;
      set(State::Failed, r.reason);
    }
  }

  void finished(const kindle_wifi::Result& r) {
    using kindle_wifi::Op;
    switch (runOp_) {
      case Op::Up:
        if (r.ok) {
          lastStatusMs_ = kindle_maint::nowMs();
          set(State::Up, std::string());
          log("up");
          return;
        }
        logFailure("up", r);
        want_ = Want::Down;  // a failure ends the request; "try again" asks anew
        set(State::Failed, r.reason);
        // A failed or timed-out join may have left Wi-Fi half up.
        start(Op::Down);
        return;
      case Op::Down:
        if (r.ok) {
          mayBeUp_ = false;
          log("down");
        } else {
          logFailure("down", r);
        }
        if (want_ == Want::Up) {
          start(Op::Up);  // asked for again while going down
          return;
        }
        if (view_.state == State::ComingUp || view_.state == State::Up) set(State::Down, std::string());
        return;
      case Op::Status:
        if (r.ok && !r.linkUp && view_.state == State::Up) {
          log("lost");
          set(State::Failed, kLostReason);
        }
        return;
      default:
        return;
    }
  }

  std::string cmd_;
  TrustFn trusted_;
  LogFn log_;
  kindle_wifi::Run run_;
  kindle_wifi::Op runOp_ = kindle_wifi::Op::Down;
  Want want_ = Want::Down;
  bool mayBeUp_ = false;
  View view_;
  long requestedMs_ = 0;
  long lastStatusMs_ = 0;
  const void* owner_ = nullptr;
  Limits limits_;
};

// --- the reader's one link (KindleLink.cpp), main loop unless noted ---------

// Bare system with a trusted CPK_WIFI_CMD (checked now).
bool managed();
void requestUp(const void* owner);
void release(const char* why);
void poll();
// A screen closed (patched ActivityManager): releases the link it owned.
void ownerGone(const void* activity);
// Before sleep and exit (startDeepSleep, simulator_main.cpp, power off).
void downBeforeLeaving(const char* why);
// Any thread: a copy of the current state.
View view();
// Main loop: the screen that holds the link (null: none).
const void* owner();

}  // namespace kindle_link
