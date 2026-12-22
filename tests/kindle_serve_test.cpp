// Host test for the bare system's file transfer window (KindleServe.h):
// the helper's `serve` contract (argv exactly as specified, what its answers
// mean, a real /bin/sh helper run), and the state machine with a recorded
// stand-in for the helper and the servers: open only after both servers are
// bound; a refused or timed-out `serve on` stops the servers and keeps the
// reason; every close (screen, a server stopping, sleep or exit, idle, link
// lost) runs `serve off` before any server stops; the helper's reason never
// reaches a log line.
// Runs scripts in a fresh folder under KST_DIR (default: $TMPDIR or /tmp).
//   g++ -std=c++17 -Isrc tests/kindle_serve_test.cpp -o /tmp/kse && /tmp/kse
#include "KindleServe.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using kindle_serve::Listener;
using kindle_serve::Machine;
using kindle_serve::Result;
using kindle_serve::State;

static int failures = 0;
static void expect(bool ok, const std::string& what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok) ++failures;
}

static void writeFile(const std::string& path, const std::string& text, mode_t mode) {
  FILE* f = std::fopen(path.c_str(), "w");
  if (!f) {
    std::perror(path.c_str());
    std::exit(2);
  }
  std::fputs(text.c_str(), f);
  std::fclose(f);
  chmod(path.c_str(), mode);
}

static std::string readFile(const std::string& path) {
  std::string out;
  if (FILE* f = std::fopen(path.c_str(), "r")) {
    char buf[512];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
  }
  return out;
}

static Result judgeText(const std::string& text, int exitStatus, bool timedOut = false) {
  kindle_wifi::LineReader r;
  r.feed(text.data(), text.size());
  r.finish();
  return kindle_serve::judge(timedOut, exitStatus, r.lines, r.overflow);
}

// A stand-in world: every helper run, server stop and mDNS stop is recorded
// in order; the helper's answers come from a queue (default "ok serve").
struct World {
  std::vector<std::string> ops;
  std::vector<Result> answers;
  std::vector<std::string> logs;
  Machine machine;
  World()
      : machine(Machine::Env{
            [this](const std::vector<std::string>& args) {
              std::string op;
              for (const std::string& a : args) op += (op.empty() ? "" : " ") + a;
              ops.push_back(op);
              if (answers.empty()) {
                Result ok;
                ok.ok = true;
                return ok;
              }
              Result r = answers.front();
              answers.erase(answers.begin());
              return r;
            },
            [this](Listener l) { ops.push_back(l == Listener::Http ? "stop http" : "stop ws"); },
            [this] { ops.push_back("stop mdns"); },
            [this](const char* line) { logs.push_back(line); }}) {}
  std::string seq() const {
    std::string s;
    for (const std::string& o : ops) s += (s.empty() ? "" : ", ") + o;
    return s;
  }
  bool logsContain(const std::string& needle) const {
    for (const std::string& l : logs)
      if (l.find(needle) != std::string::npos) return true;
    return false;
  }
  void open(bool mdns = false) {
    machine.listenerUp(Listener::Http, 1000, mdns);
    machine.listenerUp(Listener::WebSocket, 1000, mdns);
  }
};

static Result refused(const char* reason) {
  Result r;
  r.reason = reason;
  return r;
}

int main() {
  // --- the contract ------------------------------------------------------------------
  {
    auto on = kindle_serve::serveArgs(true, false), onMdns = kindle_serve::serveArgs(true, true),
         off = kindle_serve::serveArgs(false, true);
    expect(on == std::vector<std::string>{"serve", "on"}, "argv: serve on");
    expect(onMdns == std::vector<std::string>{"serve", "on", "mdns"}, "argv: serve on mdns");
    expect(off == std::vector<std::string>{"serve", "off"}, "argv: serve off (never mdns)");
  }
  expect(judgeText("ok\n", 0).ok, "\"ok\", exit 0 = open");
  expect(!judgeText("ok\n", 1).ok, "\"ok\" with exit 1 = failed");
  expect(!judgeText("ok serve\n", 0).ok && judgeText("ok \n", 0).reason == "failed", "anything but exactly \"ok\" = failed");
  expect(!judgeText("ok\nmore\n", 0).ok, "\"ok\" not last = failed");
  {
    const Result r = judgeText("error File Transfer needs a network with a password\n", 3);
    expect(!r.ok && r.reason == "File Transfer needs a network with a password", "\"error <reason>\" = that reason");
  }
  expect(judgeText("error x\n", 0).reason == "failed", "error with exit 0 = failed");
  expect(judgeText("error \x1b[2J\n", 2).reason == "failed", "error with control characters = failed");
  expect(judgeText("", 0).reason == "failed", "no output = failed");
  expect(judgeText("ok\n", -1, true).reason == "timed out", "timeout = timed out");

  // A real helper: records its argv and environment, answers per argument.
  const char* base = std::getenv("KST_DIR");
  if (!base) base = std::getenv("TMPDIR");
  std::string dir = std::string(base ? base : "/tmp") + "/kst-XXXXXX";
  if (!mkdtemp(&dir[0])) {
    std::perror("mkdtemp");
    return 2;
  }
  const std::string helper = dir + "/wifi.sh", log = dir + "/ran.log";
  writeFile(helper,
            "#!/bin/sh\n"
            "echo \"argc=$# argv=$* env=$(env | grep -v '^PWD=' | grep -v '^SHLVL=' | grep -v '^_=' | tr '\\n' ' ')\" >> " +
                log +
                "\n"
                "echo 'stderr noise' >&2\n"
                "case \"$1 $2\" in\n"
                "  'serve on') if [ -e " + dir + "/open-network ]; then echo 'error File Transfer needs a network with a password'; exit 3; fi; echo 'ok' ;;\n"
                "  'serve off') echo 'ok' ;;\n"
                "  *) echo 'error unknown'; exit 2 ;;\n"
                "esac\n",
            0755);
  {
    const Result r = kindle_serve::runHelper(helper, kindle_serve::serveArgs(true, true), 5000);
    expect(r.ok, "real helper: serve on mdns = open");
    const Result off = kindle_serve::runHelper(helper, kindle_serve::serveArgs(false, false), 5000);
    expect(off.ok, "real helper: serve off");
    writeFile(dir + "/open-network", "", 0644);
    const Result refusedRun = kindle_serve::runHelper(helper, kindle_serve::serveArgs(true, false), 5000);
    expect(!refusedRun.ok && refusedRun.reason == "File Transfer needs a network with a password", "real helper: refusal reason");
    const std::string ran = readFile(log);
    expect(ran.find("argc=3 argv=serve on mdns ") != std::string::npos, "real helper got exactly: serve on mdns");
    expect(ran.find("argc=2 argv=serve off ") != std::string::npos, "real helper got exactly: serve off");
    expect(ran.find("argc=2 argv=serve on ") != std::string::npos, "real helper got exactly: serve on");
    // The environment is PATH only (sh may add PWD, SHLVL, _ itself).
    bool envOk = true;
    for (size_t at = ran.find("env="); at != std::string::npos; at = ran.find("env=", at + 1)) {
      const std::string env = ran.substr(at + 4, ran.find('\n', at) - at - 4);
      if (env.rfind("PATH=/usr/sbin:/usr/bin:/sbin:/bin ", 0) != 0 || env.size() != 35) envOk = false;
    }
    expect(envOk, "real helper environment: PATH only");
    writeFile(dir + "/slow.sh", "#!/bin/sh\nsleep 30\n", 0755);
    const long t0 = kindle_maint::nowMs();
    const Result slow = kindle_serve::runHelper(dir + "/slow.sh", kindle_serve::serveArgs(true, false), 300);
    expect(!slow.ok && slow.reason == "timed out" && kindle_maint::nowMs() - t0 < 3000, "real helper: timeout kills it");
  }

  // --- the machine ---------------------------------------------------------------------
  {
    World w;
    w.machine.listenerUp(Listener::Http, 1000, false);
    expect(w.ops.empty() && w.machine.view().state == State::Opening, "one server bound: opening, no helper yet");
    w.machine.listenerUp(Listener::WebSocket, 1000, false);
    expect(w.seq() == "serve on" && w.machine.view().state == State::Open, "both bound: serve on, then open");
    w.ops.clear();
    w.machine.close("screen closed");
    expect(w.seq() == "serve off, stop http, stop ws, stop mdns", "leaving the screen: serve off before the servers stop");
    expect(w.machine.view().state == State::Closed, "closed");
    w.ops.clear();
    w.machine.close("sleep");
    expect(w.ops.empty(), "closing again does nothing");
  }
  {
    World w;
    w.open(true);
    expect(w.seq() == "serve on mdns", "with mDNS running: serve on mdns");
  }
  {
    World w;
    w.answers.push_back(refused("File Transfer needs a network with a password"));
    w.machine.listenerUp(Listener::Http, 1000, false);
    const bool ok = w.machine.listenerUp(Listener::WebSocket, 1000, false);
    expect(!ok, "helper refuses: listenerUp says no");
    expect(w.seq() == "serve on, serve off, stop http, stop ws, stop mdns",
           "helper refuses: serve off (cleanup), then both servers stop");
    expect(w.machine.view().state == State::Failed && w.machine.view().reason == "File Transfer needs a network with a password",
           "helper refuses: Failed with its reason (for the screen)");
    expect(!w.machine.view().failedWhileOpen, "refused at opening, not lost while open");
    expect(!w.logsContain("password") && !w.logsContain("Transfer needs"), "the helper's reason is not logged");
    expect(w.logsContain("serve on failed (helper refused)"), "log says what kind of failure");
    w.ops.clear();
    w.machine.close("screen closed");
    expect(w.ops.empty(), "after the cleanup, closing runs nothing more");
    // A new attempt (the screen opened again) starts over.
    w.open();
    expect(w.machine.view().state == State::Open && w.machine.view().reason.empty(), "a later attempt opens");
  }
  {
    World w;
    w.answers.push_back(refused("timed out"));
    w.answers.push_back(refused("failed"));  // serve off fails too
    w.open();
    expect(w.machine.view().state == State::Failed && w.machine.mayBeOpen(), "timed out and off failed: may still be open");
    w.ops.clear();
    w.machine.close("exit");
    expect(w.seq() == "serve off, stop mdns", "a later close tries serve off again");
    expect(!w.machine.mayBeOpen(), "then it is closed");
  }
  {
    World w;
    w.open();
    w.ops.clear();
    w.machine.listenerStopping(Listener::WebSocket);  // the firmware stops its WebSocket server first
    expect(w.seq() == "serve off, stop http, stop ws, stop mdns", "a server stopping: serve off before any server stops");
    w.ops.clear();
    w.machine.listenerStopping(Listener::Http);
    expect(w.ops.empty(), "the other server stopping later: nothing more");
  }
  {
    World w;
    w.machine.setIdleMs(600000);
    w.open();
    w.ops.clear();
    w.machine.poll(1000 + 599999, 0, true);
    expect(w.machine.view().state == State::Open, "idle: still open just before 10 minutes");
    w.machine.poll(1000 + 600000, 0, true);
    expect(w.seq() == "serve off, stop http, stop ws, stop mdns", "idle 10 minutes: serve off, then the servers");
    expect(w.machine.view().state == State::Closed && w.machine.view().idleClosed, "idle: closed, the screen leaves");
  }
  {
    World w;
    w.machine.setIdleMs(600000);
    w.open();
    w.machine.poll(500000, 400000, true);  // a request at 400 s
    w.machine.poll(1000 + 600000, 0, true);
    expect(w.machine.view().state == State::Open, "a request restarts the idle time");
    w.machine.poll(400000 + 600000, 0, true);
    expect(w.machine.view().state == State::Closed && w.machine.view().idleClosed, "10 minutes after the last request: closed");
  }
  {
    World w;
    w.open();
    w.ops.clear();
    w.machine.poll(2000, 0, false);
    expect(w.seq() == "serve off, stop http, stop ws, stop mdns", "link lost: serve off, then the servers");
    expect(w.machine.view().state == State::Failed && w.machine.view().reason == kindle_serve::kLostReason &&
               w.machine.view().failedWhileOpen,
           "link lost: Failed, \"Wi-Fi connection lost\"");
  }
  {
    World w;
    w.open();
    w.ops.clear();
    w.machine.poll(2000, 0, true, true);
    expect(w.seq() == "serve off, stop http, stop ws, stop mdns" && w.machine.view().state == State::Failed &&
               w.machine.view().reason == kindle_serve::kAddressReason,
           "Wi-Fi address changed: serve off, servers stop, Failed");
  }
  {
    World w;
    w.machine.close("sleep");
    expect(w.ops.empty(), "never opened: closing runs nothing");
    w.machine.listenerUp(Listener::Http, 1000, false);
    w.machine.close("exit");
    expect(w.seq() == "stop http, stop mdns", "only HTTP bound: no helper run, the server stops");
  }
  {
    World w;
    w.open();
    w.ops.clear();
    w.machine.listenerUp(Listener::WebSocket, 5000, false);  // the WebSocket server started again
    expect(w.ops.empty() && w.machine.view().state == State::Open, "a server starting again while open: no second serve on");
  }

  std::string cleanup = "rm -rf '" + dir + "'";
  if (std::system(cleanup.c_str()) != 0) std::puts("(could not remove the test folder)");
  if (failures) {
    std::printf("FAILED (%d)\n", failures);
    return 1;
  }
  std::puts("ALL PASS");
}
