#pragma once
// Kindle, bare system: "Maintenance access" (Settings > System > Maintenance)
// switches Wi-Fi and an SSH server on and off through an outside helper.
//
// The helper is a root-owned program named by CPK_MAINT_CMD (environment
// only: the launchers never take it from crosspoint.conf;
// bin/crosspoint-bare.sh defaults it to bin/maint.sh when that file passes
// the same trust check as here). CrossPoint runs it directly (no shell, no
// PATH search) with one argument, "on", "off" or "status", stdin and stderr
// on /dev/null, no other inherited descriptors, PATH as its whole
// environment, in a process group of its own. Its first stdout line says
// what happened:
//   on <address> <port>   exit 0   (address [0-9A-Fa-f.:]{2,45}, port 1..65535)
//   off                   exit 0
//   error <reason>        exit != 0 (printable ASCII; shown cut to 60 chars)
// Anything else is a plain "failed". The output is untrusted: only the first
// kMaxOutput bytes are kept and every field is checked.
//
// This header holds the checks and the process plumbing; KindleMaintAccess.cpp
// keeps the state and the logging, KindleMaintenanceActivity.cpp the screen.

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace kindle_maint {

constexpr size_t kMaxOutput = 128;        // stdout bytes kept; the line must end within them
constexpr size_t kMaxReason = 60;         // shown and logged reason, cut to this
constexpr size_t kMaxPath = 4095;         // longer CPK_MAINT_CMD = refused
constexpr long kOnTimeoutMs = 90 * 1000;  // "on" loads the driver, joins, DHCP: up to ~70 s
constexpr long kOffTimeoutMs = 20 * 1000; // "off" and "status": ~10 s

enum class Op { On, Off, Status };

inline const char* opArg(Op op) {
  switch (op) {
    case Op::On:
      return "on";
    case Op::Off:
      return "off";
    case Op::Status:
      return "status";
  }
  return "status";
}

// --- the command path -------------------------------------------------------

// CPK_MAINT_CMD as text: set, absolute, not too long, no control characters.
inline bool pathTextOk(const char* path) {
  if (!path || path[0] != '/') return false;
  const size_t n = std::strlen(path);
  if (n > kMaxPath) return false;
  for (size_t i = 0; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(path[i]);
    if (c < 0x20 || c == 0x7f) return false;
  }
  return true;
}

// The trust rule on lstat()'s values: a regular file (not a symlink), owned by
// root, writable by neither group nor others, executable by its owner, no
// set-id bits. FAT shows every file as 0777, so nothing there passes.
// bin/crosspoint-bare.sh applies the same rule to its default (ls -ln).
inline bool trusted(mode_t mode, uid_t uid) {
  if (!S_ISREG(mode)) return false;  // also false for S_IFLNK
  if (uid != 0) return false;
  if (mode & (S_IWGRP | S_IWOTH)) return false;
  if (!(mode & S_IXUSR)) return false;
  if (mode & (S_ISUID | S_ISGID)) return false;
  return true;
}

// pathTextOk() and trusted() on the file itself. Checked again right before
// every run.
inline bool commandTrusted(const char* path) {
  if (!pathTextOk(path)) return false;
  struct stat st{};
  if (lstat(path, &st) != 0) return false;
  return trusted(st.st_mode, st.st_uid);
}

// --- the helper's answer ----------------------------------------------------

// The first line of `raw` (the first kMaxOutput bytes of stdout; `more` =
// output went on past them), without its newline. False when no line ended
// within kMaxOutput bytes.
inline bool firstLine(const std::string& raw, bool more, std::string& line) {
  const size_t nl = raw.find('\n');
  if (nl != std::string::npos && nl < kMaxOutput) {
    line = raw.substr(0, nl);
    return true;
  }
  if (more || raw.size() >= kMaxOutput) return false;
  line = raw;  // ended without a newline
  return true;
}

struct Reply {
  enum class Kind { Bad, On, Off, Error } kind = Kind::Bad;
  std::string address;  // On
  int port = 0;         // On
  std::string reason;   // Error, cut to kMaxReason
};

namespace detail {

inline bool addressChar(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == '.' ||
         c == ':';
}

// 1..65535, plain decimal, no sign or leading zero.
inline bool parsePort(const std::string& s, int& port) {
  if (s.empty() || s.size() > 5 || s[0] == '0') return false;
  long v = 0;
  for (const char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + (c - '0');
  }
  if (v < 1 || v > 65535) return false;
  port = static_cast<int>(v);
  return true;
}

}  // namespace detail

// One line, exactly as the contract says (single spaces, nothing extra).
inline Reply parseLine(const std::string& line) {
  Reply r;
  for (const char c : line) {
    if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7e) return r;
  }
  if (line == "off") {
    r.kind = Reply::Kind::Off;
    return r;
  }
  if (line.compare(0, 6, "error ") == 0) {
    std::string reason = line.substr(6);
    if (reason.empty() || reason.find_first_not_of(' ') == std::string::npos) return r;
    if (reason.size() > kMaxReason) reason.resize(kMaxReason);
    r.kind = Reply::Kind::Error;
    r.reason = reason;
    return r;
  }
  if (line.compare(0, 3, "on ") == 0) {
    const std::string rest = line.substr(3);
    const size_t sp = rest.find(' ');
    if (sp == std::string::npos) return r;
    const std::string address = rest.substr(0, sp);
    const std::string port = rest.substr(sp + 1);
    if (address.size() < 2 || address.size() > 45) return r;
    for (const char c : address) {
      if (!detail::addressChar(c)) return r;
    }
    int p = 0;
    if (!detail::parsePort(port, p)) return r;
    r.kind = Reply::Kind::On;
    r.address = address;
    r.port = p;
    return r;
  }
  return r;
}

// What one run of the helper means.
struct Outcome {
  enum class Kind { On, Off, Failed } kind = Kind::Failed;
  std::string address;
  int port = 0;
  std::string reason;  // Failed: shown on screen; "failed" when the helper gave none
};

// exitStatus: the helper's exit status (-1 = could not run or killed).
inline Outcome judge(Op op, bool timedOut, int exitStatus, const std::string& raw, bool more) {
  Outcome o;
  o.reason = "failed";
  if (timedOut) {
    o.reason = "timed out";
    return o;
  }
  std::string line;
  const Reply r = firstLine(raw, more, line) ? parseLine(line) : Reply{};
  if (exitStatus == 0) {
    if (r.kind == Reply::Kind::On && (op == Op::On || op == Op::Status)) {
      o.kind = Outcome::Kind::On;
      o.address = r.address;
      o.port = r.port;
      o.reason.clear();
    } else if (r.kind == Reply::Kind::Off && (op == Op::Off || op == Op::Status)) {
      o.kind = Outcome::Kind::Off;
      o.reason.clear();
    }
    return o;
  }
  if (r.kind == Reply::Kind::Error) o.reason = r.reason;
  return o;
}

// --- running the helper -----------------------------------------------------

inline long nowMs() {
  struct timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<long>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

struct Child {
  pid_t pid = -1;
  int fd = -1;          // read end of its stdout
  std::string raw;      // first kMaxOutput bytes
  bool more = false;    // output went on past kMaxOutput
  long startedMs = 0;
  bool running() const { return pid > 0; }
};

// Forks and runs `path arg` (no shell, PATH as the whole environment, a
// process group of its own, stderr on /dev/null, every other descriptor
// closed). stdin is `stdinFd` (-1 = /dev/null); the caller still owns and
// closes stdinFd. outFd = the read end of its stdout, non-blocking. -1 if it
// could not be started. Check the path's trust first. Also used by the Wi-Fi
// networks helper (KindleWifi.h).
// spawnArgs: the same with up to kMaxSpawnArgs arguments after argv[0]
// (`args` ends with nullptr), e.g. the Wi-Fi helper's `serve on mdns`.
constexpr int kMaxSpawnArgs = 4;
inline pid_t spawnArgs(const char* path, const char* const* args, int stdinFd, int& outFd);
inline pid_t spawn(const char* path, const char* arg, int stdinFd, int& outFd) {
  const char* const args[] = {arg, nullptr};
  return spawnArgs(path, args, stdinFd, outFd);
}
inline pid_t spawnArgs(const char* path, const char* const* args, int stdinFd, int& outFd) {
  outFd = -1;
  // argv is built before fork: the child may only make async-signal-safe calls.
  char* argv[kMaxSpawnArgs + 2] = {const_cast<char*>(path)};
  int argc = 1;
  for (; args && args[argc - 1]; ++argc) {
    if (argc > kMaxSpawnArgs) return -1;
    argv[argc] = const_cast<char*>(args[argc - 1]);
  }
  argv[argc] = nullptr;
  int fds[2];
  if (pipe(fds) != 0) return -1;
  const pid_t pid = fork();
  if (pid < 0) {
    close(fds[0]);
    close(fds[1]);
    return -1;
  }
  if (pid == 0) {
    // Child of a threaded process: only async-signal-safe calls until exec.
    setpgid(0, 0);  // its own group, so a timeout can stop all of it
    const int null = open("/dev/null", O_RDWR);
    if (null < 0 || dup2(stdinFd >= 0 ? stdinFd : null, STDIN_FILENO) < 0 ||
        dup2(fds[1], STDOUT_FILENO) < 0 || dup2(null, STDERR_FILENO) < 0)
      _exit(127);
    // stderr goes nowhere: a Wi-Fi helper's messages can carry addresses and
    // network names, which must not reach crosspoint.log.
    const long maxFd = sysconf(_SC_OPEN_MAX);
    for (int f = STDERR_FILENO + 1; f < (maxFd > 0 && maxFd < 65536 ? maxFd : 1024); ++f) close(f);
    char* const envp[] = {const_cast<char*>("PATH=/usr/sbin:/usr/bin:/sbin:/bin"), nullptr};
    execve(path, argv, envp);
    _exit(127);
  }
  setpgid(pid, pid);  // also from here, so the group exists before any kill
  close(fds[1]);
  fcntl(fds[0], F_SETFD, FD_CLOEXEC);
  fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL) | O_NONBLOCK);
  outFd = fds[0];
  return pid;
}

// Kills the whole process group of `pid` and reaps it (gives up waiting after
// 2 s: a process stuck in the kernel cannot be waited for).
inline void killGroup(pid_t pid) {
  if (pid <= 0) return;
  kill(-pid, SIGKILL);
  kill(pid, SIGKILL);
  const long until = nowMs() + 2000;
  int status = 0;
  while (waitpid(pid, &status, WNOHANG) == 0 && nowMs() < until) usleep(20 * 1000);
}

// Starts `path arg`. Check commandTrusted(path) first. False if it could not
// be started.
inline bool start(const char* path, Op op, Child& c) {
  c = Child{};
  int fd = -1;
  const pid_t pid = spawn(path, opArg(op), -1, fd);
  if (pid < 0) return false;
  c.pid = pid;
  c.fd = fd;
  c.startedMs = nowMs();
  return true;
}

// Reads what is there without waiting; keeps kMaxOutput bytes.
inline void drain(Child& c) {
  if (c.fd < 0) return;
  char buf[256];
  for (int reads = 0; reads < 64; ++reads) {  // bounded: a chatty writer cannot hold us here
    const ssize_t n = read(c.fd, buf, sizeof(buf));
    if (n > 0) {
      const size_t room = kMaxOutput - c.raw.size();
      const size_t keep = static_cast<size_t>(n) < room ? static_cast<size_t>(n) : room;
      c.raw.append(buf, keep);
      if (static_cast<size_t>(n) > keep) c.more = true;
      continue;
    }
    if (n < 0 && errno == EINTR) continue;
    if (n == 0) {  // every writer closed it
      close(c.fd);
      c.fd = -1;
    }
    return;  // EAGAIN: nothing more for now
  }
}

inline int statusOf(int status) {
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  return -1;
}

// Not waiting: true once the helper has exited (exitStatus set). Its stdout
// is not waited on to close: a daemon it started may still hold it.
inline bool poll(Child& c, int& exitStatus) {
  if (!c.running()) return true;
  drain(c);
  int status = 0;
  const pid_t r = waitpid(c.pid, &status, WNOHANG);
  if (r == 0) return false;
  exitStatus = r == c.pid ? statusOf(status) : -1;
  drain(c);
  if (c.fd >= 0) close(c.fd);
  c.fd = -1;
  c.pid = -1;
  return true;
}

// Kills the helper's whole process group and reaps it (gives up waiting after
// 2 s: a process stuck in the kernel cannot be waited for).
inline void stop(Child& c) {
  if (!c.running()) return;
  killGroup(c.pid);
  if (c.fd >= 0) close(c.fd);
  c.fd = -1;
  c.pid = -1;
}

// Runs `path op` to the end or `timeoutMs`, whichever first, and judges it.
inline Outcome run(const char* path, Op op, long timeoutMs) {
  Child c;
  if (!start(path, op, c)) return judge(op, false, -1, "", false);
  int exitStatus = -1;
  while (!poll(c, exitStatus)) {
    if (nowMs() - c.startedMs >= timeoutMs) {
      stop(c);
      return judge(op, true, -1, c.raw, c.more);
    }
    usleep(50 * 1000);
  }
  return judge(op, false, exitStatus, c.raw, c.more);
}

}  // namespace kindle_maint
