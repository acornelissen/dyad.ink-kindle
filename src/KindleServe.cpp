// Kindle, bare system: File transfer and Calibre listen only while their
// screen is open (see KindleServe.h). The one machine lives here, behind a
// recursive mutex: stopping a server from the machine calls back into it.
// Requests are counted from the servers' own threads without a lock.

#include "KindleServe.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>

#include "KindleLink.h"
#include "KindleMaint.h"
#include "KindleNet.h"
#include "KindleSystem.h"

namespace kindle_serve {
namespace {

std::recursive_mutex opsMutex;  // the machine and the stop functions
std::mutex viewMutex;
Machine::View shown;
std::unique_ptr<Machine> machine;
std::function<void()> stopHttp, stopWs, stopMdnsFn;
bool mdnsRunning = false;
const void* owner = nullptr;
uint32_t boundAddress = 0;  // the Wi-Fi address the servers were bound to
std::atomic<long> lastRequestMs{0};

const char* command() {
  const char* cmd = std::getenv("CPK_WIFI_CMD");
  return cmd && *cmd ? cmd : nullptr;
}

void logLine(const char* line) { std::fprintf(stderr, "%s\n", line); }

// CPK_TEST_SERVE_IDLE_MS: a shorter idle time for test runs (environment
// only: both launchers refuse CPK_TEST_* from crosspoint.conf).
long configuredIdleMs() {
  const char* v = std::getenv("CPK_TEST_SERVE_IDLE_MS");
  if (!v || !*v) return kIdleMs;
  char* end = nullptr;
  const long ms = std::strtol(v, &end, 10);
  if (*end || ms < 1000 || ms > kIdleMs) return kIdleMs;
  std::fprintf(stderr, "[kindle] file transfer: idle time %ld ms (test)\n", ms);
  return ms;
}

Machine& get() {
  if (!machine) {
    Machine::Env env;
    env.run = [](const std::vector<std::string>& args) {
      const char* cmd = command();
      if (!cmd || !kindle_maint::commandTrusted(cmd)) {
        Result r;
        r.reason = "helper not trusted";
        return r;
      }
      const bool on = args.size() > 1 && args[1] == "on";
      return runHelper(cmd, args, on ? kOnTimeoutMs : kOffTimeoutMs);
    };
    env.stopListener = [](Listener which) {
      std::function<void()>& stop = which == Listener::Http ? stopHttp : stopWs;
      std::function<void()> f = std::move(stop);
      stop = nullptr;
      if (f) f();
    };
    env.stopMdns = [] {
      std::function<void()> f = std::move(stopMdnsFn);
      stopMdnsFn = nullptr;
      if (mdnsRunning && f) f();
      mdnsRunning = false;
    };
    env.log = logLine;
    machine.reset(new Machine(std::move(env)));
    machine->setIdleMs(configuredIdleMs());
  }
  return *machine;
}

void publish() {
  std::lock_guard<std::mutex> lock(viewMutex);
  shown = machine ? machine->view() : Machine::View{};
}

}  // namespace

bool managed() {
  static const bool on = kindle_system::bare() && kindle_net::serversAllowed();
  return on;
}

uint32_t bindAddress() { return kindle_net::ipv4(); }

bool listenerUp(Listener which, std::function<void()> stop) {
  std::lock_guard<std::recursive_mutex> lock(opsMutex);
  Machine& m = get();
  (which == Listener::Http ? stopHttp : stopWs) = std::move(stop);
  // The link must be up: the screen asked for it (the "Connecting to Wi-Fi"
  // step) and owns it.
  if (kindle_link::view().state != kindle_link::State::Up) {
    logLine("[kindle] file transfer: refused (no Wi-Fi link)");
    std::function<void()> f = std::move(which == Listener::Http ? stopHttp : stopWs);
    if (f) f();
    return false;
  }
  if (m.view().state != State::Open) {
    lastRequestMs.store(0);
    boundAddress = kindle_net::ipv4();
  }
  const bool ok = m.listenerUp(which, kindle_maint::nowMs(), mdnsRunning);
  // The screen holding the link owns the servers too: its closing closes them.
  if (m.view().state == State::Open) {
    if (!owner) owner = kindle_link::owner();
  } else if (m.view().state != State::Opening) {
    owner = nullptr;
  }
  publish();
  return ok;
}

void listenerStopping(Listener which) {
  std::lock_guard<std::recursive_mutex> lock(opsMutex);
  if (!machine) return;
  machine->listenerStopping(which);
  (which == Listener::Http ? stopHttp : stopWs) = nullptr;
  if (machine->view().state != State::Open && machine->view().state != State::Opening) owner = nullptr;
  publish();
}

void mdnsChanged(bool running, std::function<void()> stop) {
  std::lock_guard<std::recursive_mutex> lock(opsMutex);
  mdnsRunning = running;
  stopMdnsFn = running ? std::move(stop) : nullptr;
}

void noteRequest() { lastRequestMs.store(kindle_maint::nowMs()); }

long lastRequestAt() { return lastRequestMs.load(); }

void poll() {
  std::lock_guard<std::recursive_mutex> lock(opsMutex);
  if (!machine) return;
  const unsigned before = machine->view().generation;
  const bool open = machine->view().state == State::Open;
  machine->poll(kindle_maint::nowMs(), lastRequestMs.load(),
                kindle_link::view().state == kindle_link::State::Up,
                open && kindle_net::ipv4() != boundAddress);
  if (machine->view().generation != before) {
    owner = nullptr;
    publish();
  }
}

void ownerGone(const void* activity) {
  std::lock_guard<std::recursive_mutex> lock(opsMutex);
  if (!machine || !activity || activity != owner) return;
  owner = nullptr;
  machine->close("screen closed");
  publish();
}

void closeBeforeLeaving(const char* why) {
  std::lock_guard<std::recursive_mutex> lock(opsMutex);
  owner = nullptr;
  if (!machine) return;
  machine->close(why);
  publish();
}

void closeAtStart() {
  if (!managed()) return;
  const char* cmd = command();
  if (!cmd || !kindle_maint::commandTrusted(cmd)) return;
  const Result r = runHelper(cmd, serveArgs(false, false), kOffTimeoutMs);
  std::fprintf(stderr, "[kindle] file transfer: closed at start (%s)\n", r.ok ? "ok" : "helper error");
}

Machine::View view() {
  std::lock_guard<std::mutex> lock(viewMutex);
  return shown;
}

long idleMs() {
  std::lock_guard<std::recursive_mutex> lock(opsMutex);
  return get().idleMs();
}

}  // namespace kindle_serve

// --- for the patched firmware screens (tools/build.py) ----------------------

// 0 = not managed here (framework, or servers off), 1 = open, 2 = closed by
// the idle timer (the screen leaves), 3 = failed (kindleServeReason()),
// 4 = opening or closed for another reason.
int kindleServeStatus() {
  if (!kindle_system::bare()) return 0;
  const kindle_serve::Machine::View v = kindle_serve::view();
  switch (v.state) {
    case kindle_serve::State::Open:
      return 1;
    case kindle_serve::State::Failed:
      return 3;
    case kindle_serve::State::Closed:
      return v.idleClosed ? 2 : 4;
    case kindle_serve::State::Opening:
      return 4;
  }
  return 4;
}

// The reason shown with status 3 (the helper's words, or "Wi-Fi connection
// lost"), and whether the servers had been open before.
std::string kindleServeReason(bool* wasOpen) {
  const kindle_serve::Machine::View v = kindle_serve::view();
  if (wasOpen) *wasOpen = v.failedWhileOpen;
  return v.reason.empty() ? std::string("failed") : v.reason;
}

// "Closes after 10 minutes idle" (or seconds, for a shortened test timer).
std::string kindleServeIdleText() {
  const long ms = kindle_serve::idleMs();
  char buf[64];
  if (ms >= 60000 && ms % 60000 == 0) {
    std::snprintf(buf, sizeof(buf), "Closes after %ld minutes idle", ms / 60000);
  } else {
    std::snprintf(buf, sizeof(buf), "Closes after %ld seconds idle", ms / 1000);
  }
  return buf;
}
