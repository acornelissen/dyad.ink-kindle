#pragma once
// Kindle, bare system: File transfer and Calibre wireless listen only while
// their screen is open. The servers (HTTP 80 and WebSocket 81, bound to the
// Wi-Fi address; UDP 8134 discovery and the mDNS responder) are reachable
// only after the CPK_WIFI_CMD helper (KindleWifi.h) opens the firewall for
// them, and the firewall closes again before the servers stop:
//   <cmd> serve on [mdns]  -> "ok" (exit 0) | "error <reason>" (exit != 0),
//                             e.g. "File Transfer needs a network with a
//                             password"; refused unless the reader holds the
//                             link and wlan0 has an address
//   <cmd> serve off        -> "ok", always, idempotent (`down` closes it too;
//                             `up` never opens it). Also run once at start:
//                             a crash and restart can leave an opening.
// run like every helper call (kindle_maint::spawnArgs: no shell, PATH as the
// whole environment, stdin and stderr /dev/null, its own process group).
//
//   Closed/Failed -(HTTP and WebSocket bound)-> Opening -(serve on ok)-> Open
//   Opening -(serve on refused, timed out)-> serve off, servers stopped -> Failed(reason)
//   Open -(screen closed, a server stopping, sleep, exit)-> serve off, servers stopped -> Closed
//   Open -(no request for idleMs)-> serve off, servers stopped -> Closed (idle: the screen leaves)
//   Open -(the link no longer up)-> serve off, servers stopped -> Failed("Wi-Fi connection lost")
//   Open -(the Wi-Fi address changed)-> serve off, servers stopped -> Failed("Wi-Fi address changed")
// The screen then releases the link (it owns it, KindleLink.h). serve off
// always runs before a server stops, so nothing listens behind an open hole
// and no hole stays open behind a stopped server.
//
// The machine is not thread-safe; KindleServe.cpp holds the one instance.
// The helper's reason is shown on screen only, never logged.
// Host-tested in tests/kindle_serve_test.cpp.

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "KindleWifi.h"

namespace kindle_serve {

enum class State { Closed, Opening, Open, Failed };
enum class Listener { Http, WebSocket };

constexpr long kIdleMs = 10 * 60 * 1000;      // no request for this long: close
constexpr long kOnTimeoutMs = 15 * 1000;      // serve on
constexpr long kOffTimeoutMs = 10 * 1000;     // serve off
constexpr const char* kLostReason = "Wi-Fi connection lost";
constexpr const char* kAddressReason = "Wi-Fi address changed";

inline const char* stateName(State s) {
  switch (s) {
    case State::Closed:
      return "closed";
    case State::Opening:
      return "opening";
    case State::Open:
      return "open";
    case State::Failed:
      return "failed";
  }
  return "closed";
}

// The helper's arguments after argv[0], exactly as the contract says.
inline std::vector<std::string> serveArgs(bool on, bool mdns) {
  if (!on) return {"serve", "off"};
  if (mdns) return {"serve", "on", "mdns"};
  return {"serve", "on"};
}

struct Result {
  bool ok = false;
  std::string reason;  // !ok: "timed out", "failed" or the helper's reason
};

// What one `serve` run means: ok = exit 0 and the last line exactly "ok";
// "error <reason>" with a non-zero exit = that reason (printable ASCII, cut
// to kindle_wifi::kMaxReason); anything else = "failed".
inline Result judge(bool timedOut, int exitStatus, const std::vector<std::string>& lines, bool overflow) {
  Result r;
  r.reason = timedOut ? "timed out" : "failed";
  if (timedOut || overflow || lines.empty()) return r;
  const std::string& last = lines.back();
  if (exitStatus == 0 && last == "ok") {
    r.ok = true;
    r.reason.clear();
    return r;
  }
  const kindle_wifi::Last l = kindle_wifi::parseLast(last);
  if (l.kind == kindle_wifi::Last::Kind::Error && exitStatus != 0) r.reason = l.reason;
  return r;
}

// Runs `path serve ...` to its end or its time limit (kindle_maint::spawnArgs).
inline Result runHelper(const std::string& path, const std::vector<std::string>& args, long limitMs) {
  std::vector<const char*> argv;
  for (const std::string& a : args) argv.push_back(a.c_str());
  argv.push_back(nullptr);
  kindle_wifi::Run r;
  int fd = -1;
  const pid_t pid = kindle_maint::spawnArgs(path.c_str(), argv.data(), -1, fd);
  if (pid < 0) return judge(false, -1, {}, false);
  r.pid = pid;
  r.fd = fd;
  r.startedMs = kindle_maint::nowMs();
  int exitStatus = -1;
  while (!kindle_wifi::poll(r, exitStatus)) {
    if (kindle_maint::nowMs() - r.startedMs >= limitMs) {
      kindle_wifi::stop(r);
      return judge(true, -1, r.out.lines, r.out.overflow);
    }
    usleep(20 * 1000);
  }
  return judge(false, exitStatus, r.out.lines, r.out.overflow);
}

class Machine {
 public:
  // Everything outside the machine, so tests can stand in for it.
  struct Env {
    // Runs the helper with these arguments (serveArgs) and judges it.
    std::function<Result(const std::vector<std::string>& args)> run;
    // Stops one listening server (its socket closes; called after serve off).
    std::function<void(Listener)> stopListener;
    // Stops the mDNS responder.
    std::function<void()> stopMdns;
    std::function<void(const char* line)> log;
  };

  explicit Machine(Env env) : env_(std::move(env)) {}

  // A server bound its socket. When both are bound, the firewall opens
  // (serve on, waits for it). False: refused (the caller's server has
  // already been stopped through Env::stopListener).
  bool listenerUp(Listener which, long nowMs, bool mdns) {
    if (closing_) return false;
    up(which) = true;
    if (view_.state != State::Opening && view_.state != State::Open) set(State::Opening, std::string());
    if (view_.state == State::Open) return true;  // e.g. the WebSocket server started again
    if (!up(Listener::Http) || !up(Listener::WebSocket)) return true;
    mayBeOpen_ = true;  // even a refused or timed-out `on` may have done part of its work
    const Result r = env_.run(serveArgs(true, mdns));
    if (r.ok) {
      set(State::Open, std::string());
      lastActivityMs_ = nowMs;
      log(mdns ? "open (with mDNS)" : "open");
      return true;
    }
    logFailure("serve on", r);
    shut(r.reason.empty() ? "failed" : r.reason, true);
    return false;
  }

  // A server is stopping on its own (the screen's server object goes):
  // the firewall closes first, then the other server stops too.
  void listenerStopping(Listener which) {
    if (closing_) return;
    if (!up(which)) return;
    if (view_.state == State::Open || view_.state == State::Opening) {
      logWhy("closing", "server stopped");
      shut(std::string(), false);
      return;
    }
    up(which) = false;
  }

  // Leaving the screen, sleep, exit: the firewall closes, then the servers.
  void close(const char* why) {
    if (closing_) return;
    if (view_.state != State::Open && view_.state != State::Opening && !mayBeOpen_ && !anyUp()) return;
    logWhy("closing", why);
    shut(std::string(), false);
  }

  // From the main loop. lastRequestMs: when the servers last saw a request
  // (0 = none since opening). linkUp: the reader's link is up.
  // addressChanged: the Wi-Fi address is no longer the one bound.
  void poll(long nowMs, long lastRequestMs, bool linkUp, bool addressChanged = false) {
    if (view_.state != State::Open) return;
    if (lastRequestMs > lastActivityMs_) lastActivityMs_ = lastRequestMs;
    if (!linkUp) {
      log("closing (link lost)");
      shut(kLostReason, true);
      return;
    }
    if (addressChanged) {
      log("closing (address changed)");
      shut(kAddressReason, true);
      return;
    }
    if (nowMs - lastActivityMs_ >= idleMs_) {
      log("closing (idle)");
      idleClosed_ = true;
      shut(std::string(), false);
    }
  }

  struct View {
    State state = State::Closed;
    std::string reason;       // Failed: for the screen only, never logged
    bool idleClosed = false;  // the last close was the idle timer
    bool failedWhileOpen = false;  // Failed after it had been open (link lost)
    unsigned generation = 0;
  };
  View view() const {
    View v = view_;
    v.idleClosed = idleClosed_;
    return v;
  }
  long idleMs() const { return idleMs_; }
  void setIdleMs(long ms) { idleMs_ = ms; }
  bool mayBeOpen() const { return mayBeOpen_; }
  long lastActivityMs() const { return lastActivityMs_; }

 private:
  bool& up(Listener l) { return l == Listener::Http ? httpUp_ : wsUp_; }
  bool anyUp() const { return httpUp_ || wsUp_; }

  void set(State s, const std::string& reason) {
    if (s == State::Opening) {
      idleClosed_ = false;
      view_.failedWhileOpen = false;
    }
    view_.state = s;
    view_.reason = reason;
    ++view_.generation;
  }

  // serve off (if it may be open), then every server that still listens,
  // then mDNS. failed: ends in Failed(reason), else Closed.
  void shut(const std::string& reason, bool failed) {
    closing_ = true;
    const bool wasOpen = view_.state == State::Open;
    if (mayBeOpen_) {
      const Result r = env_.run(serveArgs(false, false));
      if (r.ok) {
        mayBeOpen_ = false;
        log("firewall closed");
      } else {
        logFailure("serve off", r);
      }
    }
    if (httpUp_) {
      httpUp_ = false;
      if (env_.stopListener) env_.stopListener(Listener::Http);
    }
    if (wsUp_) {
      wsUp_ = false;
      if (env_.stopListener) env_.stopListener(Listener::WebSocket);
    }
    if (env_.stopMdns) env_.stopMdns();
    closing_ = false;
    if (failed) {
      set(State::Failed, reason);
      view_.failedWhileOpen = wasOpen;
    } else {
      set(State::Closed, std::string());
    }
  }

  void log(const char* what) {
    if (!env_.log) return;
    std::string line = "[kindle] file transfer: ";
    line += what;
    env_.log(line.c_str());
  }
  void logWhy(const char* what, const char* why) {
    std::string line = what;
    line += " (";
    line += why ? why : "?";
    line += ")";
    log(line.c_str());
  }
  // Never the helper's reason (shown on screen only): the kind of failure.
  void logFailure(const char* op, const Result& r) {
    std::string line = op;
    line += " failed (";
    line += r.reason == "timed out" ? "timed out" : r.reason == "failed" ? "no valid answer" : "helper refused";
    line += ")";
    log(line.c_str());
  }

  Env env_;
  View view_;
  bool httpUp_ = false;
  bool wsUp_ = false;
  bool mayBeOpen_ = false;
  bool closing_ = false;
  bool idleClosed_ = false;
  long lastActivityMs_ = 0;
  long idleMs_ = kIdleMs;
};

// --- the reader's one instance (KindleServe.cpp) ------------------------------

// Bare system with servers allowed (KindleNet.h serversAllowed).
bool managed();
// Servers call these (WebServer.cpp, WebSocketsServer.cpp): the address to
// bind (host byte order, 0 = none: refuse), a socket bound (false = refused,
// the server was stopped), a server stopping. `stop` stops that server's
// socket without calling back.
uint32_t bindAddress();
bool listenerUp(Listener which, std::function<void()> stop);
void listenerStopping(Listener which);
// mDNS (KindleMdns.cpp) started or stopped; `stop` ends it without calling back.
void mdnsChanged(bool running, std::function<void()> stop);
// A request (or a chunk of one) arrived: any thread. Both modes: it also
// keeps a screen's keep-awake hold counting (KindleAwakeHold.h).
void noteRequest();
// When noteRequest last ran (kindle_maint::nowMs; 0 = not since the
// servers last opened).
long lastRequestAt();
// From the main loop (HalGPIO::update): link and idle checks.
void poll();
// The screen that owned the link closed (patched ActivityManager, before
// the link is released): the firewall closes, then the servers.
void ownerGone(const void* activity);
// Before sleep, exit, restart, power-off: the firewall closes, the servers stop.
void closeBeforeLeaving(const char* why);
// At start (HalGPIO::begin): `serve off` once, in case a crashed run left
// an opening.
void closeAtStart();
// Any thread: a copy of the state.
Machine::View view();
long idleMs();

}  // namespace kindle_serve
