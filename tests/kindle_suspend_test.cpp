// Host test for the bare system's suspend program (KindleSuspend.h,
// CPK_SUSPEND_CMD): which paths are refused, and that the program runs with
// argv[0] only, stdin from /dev/null, no inherited descriptors and PATH as
// its only environment, and that its exit status comes back. The test copies
// itself into a fresh folder and runs the copies as the program ("kst-ok"
// records what it saw and exits 0, "kst-fail" exits 1). Linux only
// (/proc/self/exe). The folder is made under KST_DIR (created if missing;
// use one on a file system that keeps owners, which some container bind
// mounts do not), default $TMPDIR, else /tmp, and removed at the end unless
// a check failed.
//   g++ -std=c++17 -Isrc tests/kindle_suspend_test.cpp -o /tmp/kst && /tmp/kst
#include "KindleSuspend.h"
#include "test_dir.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

extern char** environ;

static bool endsWith(const char* s, const char* tail) {
  const size_t n = std::strlen(s), m = std::strlen(tail);
  return n >= m && std::strcmp(s + n - m, tail) == 0;
}

// As the suspend program: write "argc stdin-is-null fd3-open env-count PATH"
// to kst-ran (in the inherited working directory).
static int stubMain(int argc) {
  struct stat in{}, null{};
  const bool stdinNull = fstat(STDIN_FILENO, &in) == 0 && stat("/dev/null", &null) == 0 &&
                         in.st_rdev == null.st_rdev && S_ISCHR(in.st_mode);
  const bool fd3Open = fcntl(3, F_GETFD) >= 0;
  int envCount = 0;
  for (char** e = environ; *e; ++e) ++envCount;
  const char* path = std::getenv("PATH");
  FILE* f = std::fopen("kst-ran", "w");
  if (!f) return 2;
  std::fprintf(f, "%d %d %d %d %s\n", argc, stdinNull ? 1 : 0, fd3Open ? 1 : 0, envCount,
               path ? path : "-");
  std::fclose(f);
  return 0;
}

static bool copyFile(const char* from, const std::string& to, mode_t mode) {
  FILE* in = std::fopen(from, "rb");
  FILE* out = std::fopen(to.c_str(), "wb");
  if (!in || !out) return false;
  char buf[65536];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof(buf), in)) > 0) std::fwrite(buf, 1, n, out);
  std::fclose(in);
  std::fclose(out);
  return chmod(to.c_str(), mode) == 0;
}

static bool writeFile(const std::string& path, const char* text, mode_t mode) {
  FILE* f = std::fopen(path.c_str(), "w");
  if (!f) return false;
  std::fputs(text, f);
  std::fclose(f);
  return chmod(path.c_str(), mode) == 0;
}

int main(int argc, char** argv) {
  if (endsWith(argv[0], "/kst-ok")) return stubMain(argc);
  if (endsWith(argv[0], "/kst-fail")) return 1;

  int failures = 0;
  auto expect = [&](bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
  };
  auto problem = [](const std::string& p) {
    const char* why = kindle_suspend::commandProblem(p.c_str());
    return std::string(why ? why : "");
  };

  if (const char* d = std::getenv("KST_DIR"); d && *d) mkdir(d, 0755);
  TestDir testDir("kst", "KST_DIR");
  if (testDir.path.empty() || chdir(testDir.path.c_str()) != 0) return 2;
  const std::string& dir = testDir.path;
  const std::string ok = dir + "/kst-ok", fail = dir + "/kst-fail";
  if (!copyFile("/proc/self/exe", ok, 0755) || !copyFile("/proc/self/exe", fail, 0755)) {
    std::puts("FAIL: cannot copy the test binary");
    return 2;
  }

  // Refused paths.
  expect(kindle_suspend::commandProblem(nullptr) != nullptr, "no path: refused");
  expect(problem("kst-ok") == "not an absolute path", "relative path: refused");
  expect(problem("./kst-ok") == "not an absolute path", "./ path: refused");
  expect(problem(dir + "/kst-missing") == "not found", "missing file: refused");
  mkdir((dir + "/kst-dir").c_str(), 0755);
  expect(problem(dir + "/kst-dir") == "not a regular file", "directory: refused");
  writeFile(dir + "/kst-plain", "#!/bin/sh\nexit 0\n", 0644);
  expect(problem(dir + "/kst-plain") == "not executable", "not executable: refused");
  writeFile(dir + "/kst-gw", "#!/bin/sh\nexit 0\n", 0777);
  expect(problem(dir + "/kst-gw") == "writable by group or others",
         "world-writable: refused");
  // Needs root to hand a file to another user, and a file system that keeps it.
  const std::string other = dir + "/kst-other";
  writeFile(other, "#!/bin/sh\nexit 0\n", 0755);
  struct stat st{};
  if (geteuid() == 0 && chown(other.c_str(), 1234, 1234) == 0 && stat(other.c_str(), &st) == 0 &&
      st.st_uid == 1234)
    expect(problem(other) == "not owned by root", "owned by another user: refused");
  else
    std::puts("skip: owned by another user (needs root and a file system that keeps owners)");
  expect(problem(ok).empty(), "absolute path to an executable file: accepted");

  // Running it: a descriptor without close-on-exec must not reach it.
  const int leak = open("/dev/null", O_RDONLY);
  if (leak != 3) dup2(leak, 3);
  unlink("kst-ran");
  const int rc = kindle_suspend::runCommand(ok.c_str());
  expect(rc == 0, "exit 0 comes back as 0");
  char seen[256] = "";
  if (FILE* f = std::fopen("kst-ran", "r")) {
    if (!std::fgets(seen, sizeof(seen), f)) seen[0] = 0;
    std::fclose(f);
  }
  std::printf("program saw: %s", seen[0] ? seen : "(nothing)\n");
  expect(std::strcmp(seen, "1 1 0 1 /usr/sbin:/usr/bin:/sbin:/bin\n") == 0,
         "argv[0] only, stdin /dev/null, fd 3 closed, PATH the only variable");
  expect(kindle_suspend::runCommand(fail.c_str()) == 1, "exit 1 comes back as 1");
  writeFile(dir + "/kst-garbage", "not a program\n", 0755);
  expect(kindle_suspend::runCommand((dir + "/kst-garbage").c_str()) == 127,
         "a file that cannot be executed: 127");

  if (failures) {
    testDir.keep = true;
    std::puts("FAILED");
    return 1;
  }
  std::puts("ALL PASS");
}
