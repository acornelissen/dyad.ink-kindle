// Host test for the bare system's Wi-Fi link (KindleLink.h, the reader's
// side of `CPK_WIFI_CMD up|down|status`): what up, down and status answers
// mean (valid, hostile, wrong exit status), and the state machine against
// real /bin/sh helpers: up, release, a failed or timed-out up (cleaned up
// with down), release while coming up (the helper and its children killed),
// a request while going down, the owner closing, downNow, a lost link, an
// untrusted helper, and log lines that never carry the helper's reason.
// Runs scripts in a fresh folder under KLT_DIR (default: $TMPDIR or /tmp).
//   g++ -std=c++17 -Isrc tests/kindle_link_test.cpp -o /tmp/kli && /tmp/kli
#include "KindleLink.h"

#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

using kindle_link::Machine;
using kindle_link::State;
using kindle_wifi::Op;
using kindle_wifi::Result;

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

static Result judgeText(Op op, const std::string& text, int exitStatus = 0, bool timedOut = false) {
  kindle_wifi::LineReader r;
  r.feed(text.data(), text.size());
  r.finish();
  return kindle_wifi::judge(op, timedOut, exitStatus, r.lines, r.overflow);
}

static std::vector<std::string> logLines;
static void logTo(const char* line) { logLines.push_back(line); }
static bool trustAll(const char*) { return true; }
static bool trustNone(const char*) { return false; }

// Polls until done() or `ms` pass.
static bool pollUntil(Machine& m, const std::function<bool()>& done, long ms) {
  const long until = kindle_maint::nowMs() + ms;
  while (kindle_maint::nowMs() < until) {
    m.poll();
    if (done()) return true;
    usleep(20 * 1000);
  }
  return false;
}

static int count(const std::string& text, const std::string& word) {
  int n = 0;
  for (size_t p = text.find(word); p != std::string::npos; p = text.find(word, p + 1)) ++n;
  return n;
}

int main() {
  signal(SIGPIPE, SIG_IGN);

  // --- answers ----------------------------------------------------------------
  expect(judgeText(Op::Up, "ok\n").ok, "up: ok");
  {
    const Result r = judgeText(Op::Up, "joining\nok\n");
    expect(r.ok, "up: progress lines before ok are ignored");
  }
  {
    const Result r = judgeText(Op::Up, "error no saved network\n", 1);
    expect(!r.ok && r.reason == kindle_link::kNoSavedNetwork, "up: 'error no saved network' (exit 1)");
  }
  expect(judgeText(Op::Up, "error could not join\n", 0).reason == "failed", "up: error with exit 0 = failed");
  expect(judgeText(Op::Up, "ok\n", 3).reason == "failed", "up: ok with exit 3 = failed");
  expect(judgeText(Op::Up, "").reason == "failed", "up: no output = failed");
  expect(judgeText(Op::Up, "OK\n").reason == "failed", "up: 'OK' = failed");
  expect(judgeText(Op::Up, "ok \n").reason == "failed", "up: 'ok ' = failed");
  expect(judgeText(Op::Up, "error \x1b[2Jbad\n", 1).reason == "failed", "up: control bytes in the reason = failed");
  expect(judgeText(Op::Up, std::string(200, 'x') + "\nok\n").ok, "up: an overlong line before ok is ignored");
  expect(judgeText(Op::Up, "ok" + std::string(200, ' ') + "\n").reason == "failed", "up: overlong last line = failed");
  {
    std::string flood;
    for (int i = 0; i < 100; ++i) flood += "noise\n";
    expect(judgeText(Op::Up, flood + "ok\n").reason == "failed", "up: more than 64 lines = failed");
  }
  {
    const Result r = judgeText(Op::Up, "error " + std::string(100, 'r') + "\n", 1);
    expect(!r.ok && r.reason.size() == kindle_wifi::kMaxReason, "up: long reason cut to 60");
  }
  expect(judgeText(Op::Up, "ok\n", 0, true).reason == "timed out", "up: time limit = timed out");
  expect(judgeText(Op::Down, "ok\n").ok, "down: ok");
  expect(judgeText(Op::Down, "error broken\n", 2).reason == "broken", "down: error");

  {
    const Result r = judgeText(Op::Status, "link up\nok\n");
    expect(r.ok && r.linkUp, "status: link up");
  }
  {
    const Result r = judgeText(Op::Status, "link down\nok\n");
    expect(r.ok && !r.linkUp, "status: link down");
  }
  expect(!judgeText(Op::Status, "ok\n").ok, "status: ok alone = failed");
  expect(!judgeText(Op::Status, "link up\n").ok, "status: no ok = failed");
  expect(!judgeText(Op::Status, "link up\nlink down\nok\n").ok, "status: two answers = failed");
  expect(!judgeText(Op::Status, "link sideways\nok\n").ok, "status: unknown answer = failed");
  expect(!judgeText(Op::Status, "link up \nok\n").ok, "status: trailing space = failed");
  expect(!judgeText(Op::Status, "Link Up\nok\n").ok, "status: wrong case = failed");
  expect(!judgeText(Op::Status, "link up\nok\n", 1).ok, "status: exit 1 = failed");
  expect(!judgeText(Op::Status, std::string("link up\0x", 9) + "\nok\n").ok, "status: NUL in the line = failed");
  expect(!judgeText(Op::Status, "link up\nok\n", 0, true).ok, "status: timed out = failed");

  // --- the machine against real helpers ----------------------------------------
  const char* base = std::getenv("KLT_DIR");
  if (!base || !*base) base = std::getenv("TMPDIR");
  if (!base || !*base) base = "/tmp";
  char tmpl[512];
  std::snprintf(tmpl, sizeof(tmpl), "%s/klt-XXXXXX", base);
  if (!mkdtemp(tmpl)) {
    std::perror("mkdtemp");
    return 2;
  }
  const std::string dir = tmpl;
  const std::string calls = dir + "/calls";
  const std::string mode = dir + "/mode";  // up: ok | nonet | slow | hostile; status: up | down
  const std::string helper = dir + "/wifi.sh";
  writeFile(helper,
            "#!/bin/sh\n"
            "echo \"$# $1 $(env | grep -c .) $PATH\" >> '" + calls + "'\n"
            "echo 'HomeNet-7731 192.0.2.77 hunter22' >&2\n"
            "m=$(cat '" + mode + "' 2>/dev/null)\n"
            "case \"$1\" in\n"
            "  up)\n"
            "    case \"$m\" in\n"
            "      nonet) echo 'error no saved network'; exit 1 ;;\n"
            "      named) echo 'error could not join HomeNet-7731 at 192.0.2.77'; exit 1 ;;\n"
            "      slow) sleep 30 & echo $! > '" + dir + "/child.pid'; sleep 30; echo ok ;;\n"
            "      hostile) i=0; while [ $i -lt 300 ]; do echo 'link up'; i=$((i+1)); done; echo ok ;;\n"
            "      *) sleep 1; echo ok ;;\n"
            "    esac ;;\n"
            "  down) sleep 1; echo ok ;;\n"
            "  status) if [ \"$m\" = lost ]; then echo 'link down'; else echo 'link up'; fi; echo ok ;;\n"
            "  *) echo 'error unknown'; exit 2 ;;\n"
            "esac\n",
            0755);
  auto setMode = [&](const char* m) { writeFile(mode, std::string(m) + "\n", 0644); };
  auto callsOf = [&](const char* op) { return count(readFile(calls), std::string(" ") + op + " "); };
  auto fresh = [&]() {
    writeFile(calls, "", 0644);
    setMode("ok");
    logLines.clear();
  };
  Machine::Limits fast;
  fast.upMs = 3000;
  fast.downMs = 3000;
  fast.statusMs = 3000;
  fast.statusEveryMs = 500;
  const int a = 1, b = 2;  // two "screens"

  {
    fresh();
    Machine m(helper, trustAll, logTo);
    m.setLimits(fast);
    expect(m.view().state == State::Down && !m.mayBeUp(), "starts down");
    m.requestUp(&a);
    expect(m.view().state == State::ComingUp, "request: coming up at once");
    const bool up = pollUntil(m, [&] { return m.view().state == State::Up; }, 5000);
    expect(up && m.mayBeUp(), "up after the helper says ok");
    const std::string c = readFile(calls);
    expect(c.find("1 up ") != std::string::npos, "up: run as '<cmd> up', one argument");
    expect(c.find("/usr/sbin:/usr/bin:/sbin:/bin") != std::string::npos, "up: PATH only");
    m.requestUp(&a);
    m.poll();
    expect(callsOf("up") == 1, "a second request while up runs nothing");
    m.release("done");
    expect(m.view().state == State::Down && m.helperRunning(), "release: down at once, `down` running");
    pollUntil(m, [&] { return !m.helperRunning(); }, 5000);
    expect(callsOf("down") == 1 && !m.mayBeUp(), "release: `down` ran once, link no longer up");
    m.release("again");
    m.poll();
    expect(callsOf("down") == 1, "release when down runs nothing");
  }
  {
    fresh();
    setMode("nonet");
    Machine m(helper, trustAll, logTo);
    m.setLimits(fast);
    m.requestUp(&a);
    pollUntil(m, [&] { return m.view().state == State::Failed; }, 5000);
    expect(m.view().state == State::Failed && m.view().reason == kindle_link::kNoSavedNetwork,
           "no saved network: failed with the helper's reason");
    pollUntil(m, [&] { return !m.helperRunning(); }, 5000);
    expect(callsOf("down") == 1 && !m.mayBeUp(), "failed up: cleaned up with `down`");
    expect(m.view().state == State::Failed, "failed stays shown after the cleanup");
    setMode("ok");
    m.requestUp(nullptr);
    expect(m.view().state == State::ComingUp, "try again: coming up");
    pollUntil(m, [&] { return m.view().state == State::Up; }, 5000);
    expect(m.view().state == State::Up && m.owner() == &a, "try again: up, owner kept");
    m.downNow("exit");
    expect(callsOf("down") == 2 && !m.mayBeUp() && m.view().state == State::Down, "downNow: `down` ran, waited");
  }
  {
    fresh();
    setMode("named");
    Machine m(helper, trustAll, logTo);
    m.setLimits(fast);
    m.requestUp(&a);
    pollUntil(m, [&] { return m.view().state == State::Failed && !m.helperRunning(); }, 6000);
    expect(m.view().reason.find("HomeNet") != std::string::npos, "the reason is kept for the screen");
    bool clean = true;
    for (const std::string& l : logLines) {
      if (l.find("HomeNet") != std::string::npos || l.find("192.0.2") != std::string::npos ||
          l.find("hunter") != std::string::npos || l.find("[kindle] wifi link: ") != 0)
        clean = false;
    }
    expect(clean && !logLines.empty(), "log lines: no name, address or password, only the link's own words");
  }
  {
    fresh();
    setMode("slow");
    Machine m(helper, trustAll, logTo);
    m.setLimits(fast);
    const long t0 = kindle_maint::nowMs();
    m.requestUp(&a);
    pollUntil(m, [&] { return m.view().state == State::Failed; }, 8000);
    const long took = kindle_maint::nowMs() - t0;
    expect(m.view().state == State::Failed && m.view().reason == "timed out", "slow up: timed out");
    expect(took >= 2900 && took < 6000, "slow up: stopped at its limit (" + std::to_string(took) + " ms)");
    usleep(300 * 1000);
    const pid_t child = static_cast<pid_t>(std::atol(readFile(dir + "/child.pid").c_str()));
    bool gone = child > 0 && kill(child, 0) != 0;
    if (!gone && child > 0)
      gone = std::system(("ps -o stat= -p " + std::to_string(child) + " 2>/dev/null | grep -q Z").c_str()) == 0;
    expect(gone, "slow up: its children killed with it");
    pollUntil(m, [&] { return !m.helperRunning(); }, 5000);
    expect(callsOf("down") == 1, "timed-out up: cleaned up with `down`");
  }
  {
    fresh();
    setMode("slow");
    Machine m(helper, trustAll, logTo);
    m.setLimits(fast);
    m.requestUp(&a);
    pollUntil(m, [&] { return false; }, 400);
    m.release("back");
    expect(m.view().state == State::Down, "Back while coming up: down");
    pollUntil(m, [&] { return !m.helperRunning(); }, 5000);
    expect(callsOf("down") == 1 && !m.mayBeUp(), "Back while coming up: up killed, `down` ran");
  }
  {
    fresh();
    Machine m(helper, trustAll, logTo);
    m.setLimits(fast);
    m.requestUp(&a);
    pollUntil(m, [&] { return m.view().state == State::Up; }, 5000);
    m.release("left");
    m.requestUp(&b);  // straight into another network screen
    expect(m.view().state == State::ComingUp, "request while going down: coming up");
    pollUntil(m, [&] { return m.view().state == State::Up; }, 6000);
    const std::string c = readFile(calls);
    expect(m.view().state == State::Up && c.rfind(" up ") > c.find(" down "), "request while going down: up after down");
    m.ownerGone(&a);
    m.poll();
    expect(m.view().state == State::Up, "another screen closing keeps the link");
    m.ownerGone(&b);
    expect(m.view().state == State::Down, "its own screen closing releases it");
    pollUntil(m, [&] { return !m.helperRunning(); }, 5000);
    expect(!m.mayBeUp(), "owner gone: `down` ran");
  }
  {
    fresh();
    setMode("hostile");
    Machine m(helper, trustAll, logTo);
    m.setLimits(fast);
    m.requestUp(&a);
    pollUntil(m, [&] { return m.view().state == State::Failed; }, 5000);
    expect(m.view().state == State::Failed && m.view().reason == "failed", "300 lines from up: failed");
  }
  {
    fresh();
    Machine m(helper, trustAll, logTo);
    m.setLimits(fast);
    m.requestUp(&a);
    pollUntil(m, [&] { return m.view().state == State::Up; }, 5000);
    pollUntil(m, [&] { return callsOf("status") >= 1 && !m.helperRunning(); }, 3000);
    expect(m.view().state == State::Up, "status 'link up': stays up");
    setMode("lost");
    pollUntil(m, [&] { return m.view().state == State::Failed; }, 3000);
    expect(m.view().state == State::Failed && m.view().reason == kindle_link::kLostReason, "status 'link down': lost");
    expect(m.mayBeUp(), "lost: still to be taken down");
    m.release("lost");
    pollUntil(m, [&] { return !m.helperRunning(); }, 5000);
    expect(!m.mayBeUp(), "lost, then release: `down` ran");
  }
  {
    fresh();
    Machine m(helper, trustAll, logTo);
    m.downNow("exit");
    expect(callsOf("down") == 0, "downNow with no up ever: nothing runs");
  }
  {
    fresh();
    Machine m(helper, trustNone, logTo);
    m.requestUp(&a);
    expect(m.view().state == State::Failed && m.view().reason == "helper not trusted" && !m.mayBeUp(),
           "untrusted helper: failed at once");
    expect(readFile(calls).empty(), "untrusted helper: never run");
  }
  {
    fresh();
    Machine m(dir + "/missing", trustAll, logTo);
    m.setLimits(fast);
    m.requestUp(&a);
    pollUntil(m, [&] { return m.view().state == State::Failed; }, 5000);
    expect(m.view().state == State::Failed && m.view().reason == "failed", "missing helper: failed");
  }

  std::system(("rm -rf '" + dir + "'").c_str());
  std::printf("%s\n", failures ? "FAILED" : "all passed");
  return failures ? 1 : 0;
}
