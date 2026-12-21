// Host test for the bare system's Maintenance access helper (KindleMaint.h,
// CPK_MAINT_CMD): strict parsing of its first stdout line (valid answers,
// bad ports and addresses, missing fields, control characters, shell
// metacharacters, overlong output), what each exit status and answer means
// for "on", "off" and "status", the path and trust rules (on plain values and
// on real files), and running it: one fixed argument, stdin and stderr on
// /dev/null, PATH only, the time limit (whole process group killed), a
// daemon that keeps stdout open, and a flood of output.
// Runs /bin/sh scripts in a fresh folder under KMA_DIR (default: $TMPDIR or
// /tmp). Works on Linux and macOS.
//   g++ -std=c++17 -Isrc tests/kindle_maint_test.cpp -o /tmp/kma && /tmp/kma
#include "KindleMaint.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace kindle_maint;

static int failures = 0;
static void expect(bool ok, const std::string& what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok) ++failures;
}

static std::string show(const std::string& s) {
  std::string out;
  for (const unsigned char c : s) {
    if (c >= 0x20 && c < 0x7f) {
      out += static_cast<char>(c);
    } else {
      char hex[8];
      std::snprintf(hex, sizeof(hex), "\\x%02x", c);
      out += hex;
    }
  }
  return out.size() > 70 ? out.substr(0, 67) + "..." : out;
}

static void bad(const std::string& line) {
  expect(parseLine(line).kind == Reply::Kind::Bad, "refused: \"" + show(line) + "\"");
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

int main() {
  // --- one answer line ------------------------------------------------------
  {
    Reply r = parseLine("on 192.168.1.23 22");
    expect(r.kind == Reply::Kind::On && r.address == "192.168.1.23" && r.port == 22, "on with IPv4 and port 22");
    r = parseLine("on fe80::1:aB 2222");
    expect(r.kind == Reply::Kind::On && r.address == "fe80::1:aB" && r.port == 2222, "on with IPv6 and port 2222");
    expect(parseLine("on ::1 1").port == 1, "port 1");
    expect(parseLine("on ::1 65535").port == 65535, "port 65535");
    const std::string a45(45, '1');
    expect(parseLine("on " + a45 + " 22").kind == Reply::Kind::On, "45-character address");
    expect(parseLine("off").kind == Reply::Kind::Off, "off");
    r = parseLine("error no Wi-Fi network found");
    expect(r.kind == Reply::Kind::Error && r.reason == "no Wi-Fi network found", "error with its reason");
    r = parseLine("error " + std::string(100, 'x'));
    expect(r.kind == Reply::Kind::Error && r.reason == std::string(kMaxReason, 'x'), "reason cut to 60 characters");
    r = parseLine("error a;b|c$(d)`e`");
    expect(r.kind == Reply::Kind::Error && r.reason == "a;b|c$(d)`e`", "printable reason kept as text, never run");
  }
  // Ports.
  for (const char* p : {"0", "70000", "65536", "022", "-1", "+22", "22a", "2 2", "", "999999", "0x16"})
    bad(std::string("on 10.0.0.2 ") + p);
  // Addresses.
  bad("on 1 22");                                // too short
  bad("on " + std::string(46, '1') + " 22");     // too long
  bad("on 10.0.0.g 22");                         // not hex
  bad("on 10.0.0.2;reboot 22");                  // shell metacharacters
  bad("on $(reboot) 22");
  bad("on `id` 22");
  bad("on 10.0.0.2/24 22");
  bad("on host.local 22");
  // Missing or extra fields, wrong spacing or case.
  for (const char* l : {"", "on", "on ", "on 10.0.0.2", "on 10.0.0.2 ", "on  10.0.0.2 22", "on 10.0.0.2  22",
                        "on 10.0.0.2 22 ", "on 10.0.0.2 22 extra", " on 10.0.0.2 22", "ON 10.0.0.2 22", "off ",
                        " off", "OFF", "off now", "error", "error ", "error    ", "Error x", "status", "on\t10.0.0.2\t22"})
    bad(l);
  // Control characters and non-ASCII anywhere.
  bad("on 10.0.0.2 22\r");
  bad("off\r");
  bad(std::string("on 10.0.0.2 2\0002", 15));
  bad(std::string("off\0", 4));
  bad("error disk \x1b[2Jfull");
  bad("error caf\xc3\xa9");
  bad("error \x7f");

  // --- first line of the output -----------------------------------------------
  {
    std::string line;
    expect(firstLine("off\n", false, line) && line == "off", "line with its newline");
    expect(firstLine("off", false, line) && line == "off", "line ended by the end of output");
    expect(firstLine("on 10.0.0.2 22\nnoise\nmore", true, line) && line == "on 10.0.0.2 22",
           "only the first line counts");
    expect(firstLine(std::string(127, 'x') + "\n", false, line) && line.size() == 127,
           "127 bytes and the newline fit");
    expect(!firstLine(std::string(128, 'x'), true, line), "128 bytes with no newline and more: overlong");
    expect(!firstLine(std::string(128, 'x'), false, line), "128 bytes with no newline: overlong");
    expect(firstLine("", false, line) && line.empty(), "no output: empty line (then refused)");
  }

  // --- what a run means -------------------------------------------------------
  {
    Outcome o = judge(Op::On, false, 0, "on 10.0.0.2 22\n", false);
    expect(o.kind == Outcome::Kind::On && o.address == "10.0.0.2" && o.port == 22, "on: exit 0 + on = on");
    expect(judge(Op::Off, false, 0, "off\n", false).kind == Outcome::Kind::Off, "off: exit 0 + off = off");
    expect(judge(Op::Status, false, 0, "off\n", false).kind == Outcome::Kind::Off, "status: off");
    expect(judge(Op::Status, false, 0, "on ::1 22\n", false).kind == Outcome::Kind::On, "status: on");
    expect(judge(Op::On, false, 0, "off\n", false).kind == Outcome::Kind::Failed, "on answered off: failed");
    expect(judge(Op::Off, false, 0, "on ::1 22\n", false).kind == Outcome::Kind::Failed, "off answered on: failed");
    o = judge(Op::On, false, 1, "on 10.0.0.2 22\n", false);
    expect(o.kind == Outcome::Kind::Failed && o.reason == "failed", "on with exit 1: failed");
    o = judge(Op::On, false, 0, "error no network\n", false);
    expect(o.kind == Outcome::Kind::Failed && o.reason == "failed", "error with exit 0: plain failed");
    o = judge(Op::On, false, 3, "error no network\n", false);
    expect(o.kind == Outcome::Kind::Failed && o.reason == "no network", "error with exit 3: its reason");
    o = judge(Op::On, false, 2, "garbage\n", false);
    expect(o.kind == Outcome::Kind::Failed && o.reason == "failed", "garbage: plain failed");
    o = judge(Op::On, false, 0, std::string(kMaxOutput, 'a'), true);
    expect(o.kind == Outcome::Kind::Failed && o.reason == "failed", "overlong output: plain failed");
    o = judge(Op::On, true, -1, "on 10.0.0.2 22\n", false);
    expect(o.kind == Outcome::Kind::Failed && o.reason == "timed out", "timed out: failed whatever it printed");
    o = judge(Op::Off, false, -1, "", false);
    expect(o.kind == Outcome::Kind::Failed, "killed or not started: failed");
  }

  // --- the path and the trust rule ---------------------------------------------
  expect(!pathTextOk(nullptr), "unset path refused");
  expect(!pathTextOk(""), "empty path refused");
  expect(!pathTextOk("maint.sh"), "relative path refused");
  expect(!pathTextOk("./maint.sh"), "./ path refused");
  expect(!pathTextOk("/opt/maint\n.sh"), "newline in the path refused");
  expect(!pathTextOk(("/" + std::string(kMaxPath, 'a')).c_str()), "path longer than 4095 refused");
  expect(pathTextOk("/opt/cpk/maint.sh"), "absolute path accepted");
  expect(trusted(S_IFREG | 0755, 0), "root 0755 trusted");
  expect(trusted(S_IFREG | 0700, 0), "root 0700 trusted");
  expect(trusted(S_IFREG | 0500, 0), "root 0500 trusted");
  expect(!trusted(S_IFREG | 0775, 0), "group-writable refused");
  expect(!trusted(S_IFREG | 0757, 0), "world-writable refused");
  expect(!trusted(S_IFREG | 0777, 0), "0777 (any FAT file) refused");
  expect(!trusted(S_IFREG | 0755, 1000), "owned by another user refused");
  expect(!trusted(S_IFREG | 0644, 0), "not executable refused");
  expect(!trusted(S_IFREG | 0655, 0), "executable by others but not the owner refused");
  expect(!trusted(S_IFREG | 04755, 0), "setuid refused");
  expect(!trusted(S_IFREG | 02755, 0), "setgid refused");
  expect(!trusted(S_IFLNK | 0755, 0), "symlink refused");
  expect(!trusted(S_IFDIR | 0755, 0), "folder refused");
  expect(!trusted(S_IFCHR | 0755, 0), "device refused");

  // --- real files and runs -------------------------------------------------------
  const char* base = std::getenv("KMA_DIR");
  if (!base || !*base) base = std::getenv("TMPDIR");
  if (!base || !*base) base = "/tmp";
  std::string templ = std::string(base) + "/kma-XXXXXX";
  if (!mkdtemp(&templ[0])) {
    std::perror("mkdtemp");
    return 2;
  }
  const std::string dir = templ;

  const std::string ok = dir + "/ok.sh";
  writeFile(ok,
            "#!/bin/sh\n"
            "if read x; then in=data; else in=eof; fi\n"
            "echo \"$# $1 ${KMA_SENTINEL:-unset} ${HOME:-unset} $PATH $in\" > \"" + dir + "/seen\"\n"
            "echo 'secret 192.168.1.23 MyHomeWiFi' >&2\n"
            "case \"$1\" in on) echo 'on 10.0.0.2 2222' ;; off) echo off ;; *) echo off ;; esac\n",
            0755);
  if (geteuid() == 0) {
    chown(ok.c_str(), 0, 0);
    expect(commandTrusted(ok.c_str()), "(root) root-owned 0755 file trusted");
    chmod(ok.c_str(), 0775);
    expect(!commandTrusted(ok.c_str()), "(root) group-writable file refused");
    chmod(ok.c_str(), 0755);
  } else {
    expect(!commandTrusted(ok.c_str()), "file not owned by root refused");
  }
  const std::string link = dir + "/link.sh";
  symlink(ok.c_str(), link.c_str());
  expect(!commandTrusted(link.c_str()), "symlink to the helper refused");
  expect(!commandTrusted((dir + "/missing").c_str()), "missing file refused");
  expect(!commandTrusted(dir.c_str()), "folder refused");

  {
    // The helper's stderr must not reach ours (crosspoint.log).
    const std::string errPath = dir + "/stderr";
    std::fflush(stderr);
    const int saved = dup(STDERR_FILENO);
    const int errFd = open(errPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    dup2(errFd, STDERR_FILENO);
    close(errFd);
    setenv("KMA_SENTINEL", "leaked", 1);
    const Outcome o = run(ok.c_str(), Op::On, 5000);
    std::fflush(stderr);
    dup2(saved, STDERR_FILENO);
    close(saved);
    expect(o.kind == Outcome::Kind::On && o.address == "10.0.0.2" && o.port == 2222, "run on: on 10.0.0.2 2222");
    const std::string seen = readFile(dir + "/seen");
    std::printf("helper saw: %s", seen.empty() ? "(nothing)\n" : seen.c_str());
    expect(seen == "1 on unset unset /usr/sbin:/usr/bin:/sbin:/bin eof\n",
           "one argument, fixed PATH, nothing else inherited, stdin at its end");
    expect(readFile(errPath).empty(), "helper's stderr dropped");
    expect(run(ok.c_str(), Op::Off, 5000).kind == Outcome::Kind::Off, "run off: off");
    expect(readFile(dir + "/seen").compare(0, 6, "1 off ") == 0, "off passed as the one argument");
  }
  {
    const std::string failing = dir + "/fail.sh";
    writeFile(failing, "#!/bin/sh\necho 'error no Wi-Fi network found'\nexit 4\n", 0755);
    const Outcome o = run(failing.c_str(), Op::On, 5000);
    expect(o.kind == Outcome::Kind::Failed && o.reason == "no Wi-Fi network found", "exit 4 with error: its reason");
  }
  {
    const std::string slow = dir + "/slow.sh";
    writeFile(slow, "#!/bin/sh\nsleep 30 &\necho $! > \"" + dir + "/slow.pid\"\nsleep 30\necho off\n", 0755);
    const long t0 = nowMs();
    const Outcome o = run(slow.c_str(), Op::On, 800);
    const long took = nowMs() - t0;
    expect(o.kind == Outcome::Kind::Failed && o.reason == "timed out", "past the limit: timed out");
    expect(took < 4000, "stopped soon after the limit (" + std::to_string(took) + " ms)");
    usleep(300 * 1000);
    const pid_t bg = static_cast<pid_t>(std::atol(readFile(dir + "/slow.pid").c_str()));
    // Its background child was in the same group: killed too (gone or a zombie).
    bool gone = bg > 0 && kill(bg, 0) != 0;
    if (!gone && bg > 0) {
      const std::string cmd = "ps -o stat= -p " + std::to_string(bg) + " 2>/dev/null | grep -q Z";
      gone = std::system(cmd.c_str()) == 0;
    }
    expect(gone, "the helper's own children were killed with it");
  }
  {
    // A daemon started by the helper keeps stdout open: the run must still end
    // when the helper exits.
    const std::string daemon = dir + "/daemon.sh";
    writeFile(daemon, "#!/bin/sh\nsleep 3 &\necho 'on 10.0.0.2 22'\nexit 0\n", 0755);
    const long t0 = nowMs();
    const Outcome o = run(daemon.c_str(), Op::On, 10000);
    const long took = nowMs() - t0;
    expect(o.kind == Outcome::Kind::On, "daemon holding stdout: on");
    expect(took < 2000, "not waiting for the daemon (" + std::to_string(took) + " ms)");
  }
  {
    const std::string flood = dir + "/flood.sh";
    writeFile(flood, "#!/bin/sh\ni=0\nwhile [ $i -lt 2000 ]; do echo xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx; i=$((i+1)); done\nexit 0\n", 0755);
    const Outcome o = run(flood.c_str(), Op::On, 10000);
    expect(o.kind == Outcome::Kind::Failed && o.reason == "failed", "300 KB of output: failed, not stuck");
    const std::string longLine = dir + "/long.sh";
    writeFile(longLine, "#!/bin/sh\nprintf 'on 10.0.0.2 22%0200d\\n' 0\nexit 0\n", 0755);
    expect(run(longLine.c_str(), Op::On, 5000).kind == Outcome::Kind::Failed, "overlong first line: failed");
  }
  {
    const std::string notExec = dir + "/plain.txt";
    writeFile(notExec, "not a program\n", 0644);
    expect(run(notExec.c_str(), Op::On, 5000).kind == Outcome::Kind::Failed, "cannot be run: failed");
    expect(run((dir + "/missing").c_str(), Op::Off, 5000).kind == Outcome::Kind::Failed, "missing: failed");
  }

  std::system(("rm -rf '" + dir + "'").c_str());
  std::printf("%s\n", failures ? "FAILED" : "all passed");
  return failures ? 1 : 0;
}
