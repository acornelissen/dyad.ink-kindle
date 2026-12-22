// Host test for the port's storage writes (src/HalStorage.cpp): writeFile
// replaces a file atomically (settings and every PersistableStore go
// through it), so a short write (full storage, here RLIMIT_FSIZE) returns
// false and leaves the old file whole, with no temp file left; HalFile's
// close() reports a failed close.
//   g++ -std=c++17 -Isrc -Itests/serve_stub tests/kindle_storage_test.cpp src/HalStorage.cpp \
//       src/KindlePrivacy.cpp -o /tmp/kst2 && /tmp/kst2
#include <dirent.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include "HalStorage.h"

static int failures = 0;
static void expect(bool ok, const char* what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) ++failures;
}

static std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

static int entries(const std::string& dir) {
  int n = 0;
  if (DIR* d = opendir(dir.c_str())) {
    while (dirent* e = readdir(d))
      if (std::string(e->d_name) != "." && std::string(e->d_name) != "..") ++n;
    closedir(d);
  }
  return n;
}

int main() {
  char tmpl[] = "/tmp/kst2-XXXXXX";
  const std::string root = mkdtemp(tmpl);
  setenv("CROSSPOINT_SIM_SD", root.c_str(), 1);
  const std::string dir = root + "/.crosspoint";
  const std::string file = dir + "/settings.json";

  expect(Storage.writeFile("/.crosspoint/settings.json", String("{\"a\":1}")), "first write");
  expect(slurp(file) == "{\"a\":1}", "first write: content");
  struct stat before{};
  stat(file.c_str(), &before);
  expect(Storage.writeFile("/.crosspoint/settings.json", String("{\"a\":2}")), "second write");
  struct stat after{};
  stat(file.c_str(), &after);
  expect(slurp(file) == "{\"a\":2}", "second write: content");
  expect(before.st_ino != after.st_ino, "replaced by rename (a new file), not rewritten in place");
  expect(entries(dir) == 1, "no temp file left");

  // A short write: the file size limit stands in for full storage.
  signal(SIGXFSZ, SIG_IGN);
  rlimit small{16, 16};
  rlimit old{};
  getrlimit(RLIMIT_FSIZE, &old);
  setrlimit(RLIMIT_FSIZE, &small);
  const bool shortOk = Storage.writeFile("/.crosspoint/settings.json", String("{\"a\":3,\"padding\":\"0123456789\"}"));
  setrlimit(RLIMIT_FSIZE, &old);
  expect(!shortOk, "short write: writeFile returns false");
  expect(slurp(file) == "{\"a\":2}", "short write: the old file is whole");
  expect(entries(dir) == 1, "short write: no temp file left");

  HalFile f = Storage.open("/.crosspoint/x.bin", O_WRONLY | O_CREAT | O_TRUNC);
  expect(f.write("abc", 3) == 3, "HalFile write");
  expect(f.close(), "HalFile close: true");
  expect(f.close(), "HalFile close again: true (nothing open)");

  std::system(("rm -rf '" + root + "'").c_str());
  std::printf(failures ? "%d FAILED\n" : "ALL PASS\n", failures);
  return failures ? 1 : 0;
}
