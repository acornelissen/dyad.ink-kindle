#pragma once
// Kindle: kernel suspend through an outside program (bare system only).
//
// On the Oasis 3's bare system Wi-Fi must go down before "mem" is written to
// /sys/power/state and come back after, or it loses its address and route.
// That sequence lives in a root-owned program outside CrossPoint, named by
// CPK_SUSPEND_CMD (environment only: the bare launcher never takes it from
// crosspoint.conf). CrossPoint runs it and waits; it returns once the Kindle
// has woken. Exit 0 = slept and woke; anything else = could not suspend.
//
// The program runs as CrossPoint does (root), so it is run directly (no
// shell), with argv[0] only, stdin from /dev/null, no other inherited file
// descriptors and a fixed PATH as its whole environment.

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>

namespace kindle_suspend {

// Why `path` may not be run, or nullptr if it may: it must be an absolute
// path to an executable regular file, owned by root (or by this user) and
// writable by no one else.
inline const char* commandProblem(const char* path) {
  if (!path || path[0] != '/') return "not an absolute path";
  struct stat st{};
  if (stat(path, &st) != 0) return "not found";
  if (!S_ISREG(st.st_mode)) return "not a regular file";
  if (access(path, X_OK) != 0) return "not executable";
  if (st.st_uid != 0 && st.st_uid != geteuid()) return "not owned by root";
  if (st.st_mode & (S_IWGRP | S_IWOTH)) return "writable by group or others";
  return nullptr;
}

// Runs `path` and waits for it. Returns its exit status, 128 + the signal if
// a signal ended it, or -1 if it could not be started. Check it with
// commandProblem() first.
inline int runCommand(const char* path) {
  const pid_t pid = fork();
  if (pid < 0) return -1;
  if (pid == 0) {
    // Child of a threaded process: only async-signal-safe calls until exec.
    const int in = open("/dev/null", O_RDONLY);
    if (in < 0 || dup2(in, STDIN_FILENO) < 0) _exit(127);
    // stdout and stderr stay: the program's messages go to crosspoint.log.
    const long maxFd = sysconf(_SC_OPEN_MAX);
    for (int f = STDERR_FILENO + 1; f < (maxFd > 0 && maxFd < 65536 ? maxFd : 1024); ++f) close(f);
    char* const argv[] = {const_cast<char*>(path), nullptr};
    char* const envp[] = {const_cast<char*>("PATH=/usr/sbin:/usr/bin:/sbin:/bin"), nullptr};
    execve(path, argv, envp);
    _exit(127);
  }
  int status = 0;
  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR) return -1;
  }
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
  return -1;
}

}  // namespace kindle_suspend
