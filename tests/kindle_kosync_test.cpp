// Host test for KOReader sync on a bare system (KindleKosync.h): the
// private credential file (location, 0700 folder, 0600 file, atomic write,
// symlink and oversized file refused), the storage copy wiped and never
// read, and the https-only URL rule (framework unchanged).
//   g++ -std=c++17 -Isrc tests/kindle_kosync_test.cpp -o /tmp/kko && /tmp/kko
#include "KindleKosync.h"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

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

static void put(const std::string& path, const std::string& data) {
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  f << data;
}

static mode_t modeOf(const std::string& path) {
  struct stat st{};
  return lstat(path.c_str(), &st) == 0 ? (st.st_mode & 07777) : 0;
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
  using namespace kindle_kosync;
  char tmpl[] = "/tmp/kko-XXXXXX";
  const std::string base = mkdtemp(tmpl);
  const std::string dir = base + "/cxpoint";
  const std::string file = dir + "/" + kCredFile;

  // Location: the compiled path, or the test override when absolute.
  unsetenv("CPK_TEST_CRED_DIR");
  expect(credDir() == "/etc/cxpoint", "credential folder is /etc/cxpoint by default");
  setenv("CPK_TEST_CRED_DIR", "relative/dir", 1);
  expect(credDir() == "/etc/cxpoint", "a relative CPK_TEST_CRED_DIR is ignored");
  setenv("CPK_TEST_CRED_DIR", dir.c_str(), 1);
  expect(credDir() == dir, "CPK_TEST_CRED_DIR (absolute) moves it");

  // Write: the folder is made 0700, the file is 0600, no temp file left.
  umask(0);  // the modes must not depend on the caller's umask
  const std::string json = R"({"username":"jane","password_obf":"c2VjcmV0"})";
  expect(writeFile(dir, kCredFile, json), "write succeeds");
  expect(modeOf(dir) == 0700, "folder is 0700");
  expect(modeOf(file) == 0600, "file is 0600");
  expect(slurp(file) == json, "file holds the data");
  expect(entries(dir) == 1, "no temp file left");
  std::string got;
  expect(readFile(dir, kCredFile, got) == Read::Ok && got == json, "read back");

  // Atomic replace: a new version replaces the old one whole.
  const std::string json2 = R"({"username":"jane2"})";
  expect(writeFile(dir, kCredFile, json2) && slurp(file) == json2 && modeOf(file) == 0600, "replaced, still 0600");
  // A leftover temp file (crash) or a symlink planted as the temp name.
  symlink((base + "/elsewhere").c_str(), (dir + "/.koreader.json.tmp").c_str());
  expect(writeFile(dir, kCredFile, json) && slurp(file) == json, "write past a planted temp symlink");
  expect(access((base + "/elsewhere").c_str(), F_OK) != 0, "the temp symlink was not followed");
  expect(entries(dir) == 1, "no temp file left after that");

  // A symlink at the target is refused for reading (not followed).
  const std::string outside = base + "/outside.json";
  put(outside, R"({"username":"mallory"})");
  unlink(file.c_str());
  symlink(outside.c_str(), file.c_str());
  expect(readFile(dir, kCredFile, got) == Read::Refused && got.empty(), "symlink at the target refused");
  // Writing replaces the symlink itself (rename), the outside file is untouched.
  expect(writeFile(dir, kCredFile, json) && modeOf(file) == 0600 && slurp(outside) == R"({"username":"mallory"})",
         "write replaces a symlink without writing through it");

  // Oversized file refused.
  put(file, std::string(kMaxFileBytes + 1, 'x'));
  expect(readFile(dir, kCredFile, got) == Read::Refused && got.empty(), "oversized file refused");
  expect(!writeFile(dir, kCredFile, std::string(kMaxFileBytes + 1, 'x')), "oversized write refused");
  put(file, std::string(kMaxFileBytes, 'x'));
  expect(readFile(dir, kCredFile, got) == Read::Ok && got.size() == kMaxFileBytes, "file at the cap read");

  // A FIFO at the target: refused, without hanging.
  unlink(file.c_str());
  mkfifo(file.c_str(), 0600);
  expect(readFile(dir, kCredFile, got) == Read::Refused, "FIFO refused without blocking");
  unlink(file.c_str());
  expect(readFile(dir, kCredFile, got) == Read::Missing, "no file = missing");

  // A folder others can enter is refused (read and write).
  chmod(dir.c_str(), 0755);
  put(file, json);
  expect(readFile(dir, kCredFile, got) == Read::Refused, "0755 folder refused for reading");
  expect(!writeFile(dir, kCredFile, json), "0755 folder refused for writing");
  chmod(dir.c_str(), 0700);
  // A symlink as the folder is refused.
  const std::string linkDir = base + "/linkdir";
  symlink(dir.c_str(), linkDir.c_str());
  expect(readFile(linkDir, kCredFile, got) == Read::Refused, "symlinked folder refused");
  expect(readFile(base + "/none", kCredFile, got) == Read::Missing, "missing folder = missing");

  // Start-up: the storage copy is wiped (zeros, then removed), never read.
  const std::string sd = base + "/sd";
  mkdir(sd.c_str(), 0755);
  mkdir((sd + "/.crosspoint").c_str(), 0755);
  const std::string shared = sd + kSharedFile;
  const std::string planted = R"({"username":"victim","serverUrl":"https://evil.example"})";
  put(shared, planted);
  // A hard link shows what the wipe wrote before the unlink.
  const std::string witness = base + "/witness";
  link(shared.c_str(), witness.c_str());
  std::string loaded;
  bool wiped = false;
  writeFile(dir, kCredFile, json);
  expect(loadBare(shared, dir, loaded, wiped) == Read::Ok && loaded == json, "private file loaded");
  expect(wiped && access(shared.c_str(), F_OK) != 0, "storage copy removed");
  expect(slurp(witness) == std::string(planted.size(), '\0'), "storage copy overwritten with zeros first");
  expect(loaded.find("evil") == std::string::npos, "storage copy not imported");
  // Planted with no private file: nothing is loaded.
  put(shared, planted);
  unlink(file.c_str());
  expect(loadBare(shared, dir, loaded, wiped) == Read::Missing && loaded.empty() && wiped,
         "storage copy not imported when there is no private file");
  // A symlink planted at the storage path: removed, its target untouched.
  symlink(outside.c_str(), shared.c_str());
  expect(wipeShared(shared) && access(shared.c_str(), F_OK) != 0 && slurp(outside) == R"({"username":"mallory"})",
         "storage symlink removed, target untouched");
  expect(!wipeShared(shared), "nothing to wipe = false");

  // The URL rule. Framework: as upstream.
  expect(baseUrl(false, "http://sync.local:7200", "http://sync.local:7200") == "http://sync.local:7200",
         "framework: http kept");
  expect(baseUrl(false, "sync.local", "http://sync.local") == "http://sync.local", "framework: no scheme = http");
  expect(baseUrl(false, "", "https://sync.crosspointreader.com") == "https://sync.crosspointreader.com",
         "framework: default kept");
  // Bare: https only, no scheme = https.
  expect(baseUrl(true, "http://sync.local:7200", "http://sync.local:7200").empty(), "bare: http refused");
  expect(baseUrl(true, "HTTP://sync.local", "HTTP://sync.local").empty(), "bare: HTTP refused");
  expect(baseUrl(true, "ftp://x", "ftp://x").empty(), "bare: other scheme refused");
  expect(baseUrl(true, "https://sync.example:8443/ks", "https://sync.example:8443/ks") ==
             "https://sync.example:8443/ks",
         "bare: https accepted");
  expect(baseUrl(true, "HTTPS://sync.example", "HTTPS://sync.example") == "HTTPS://sync.example",
         "bare: HTTPS accepted");
  expect(baseUrl(true, "sync.example:8443", "http://sync.example:8443") == "https://sync.example:8443",
         "bare: no scheme becomes https");
  expect(baseUrl(true, "", "https://sync.crosspointreader.com") == "https://sync.crosspointreader.com",
         "bare: default server accepted");
  expect(baseUrl(true, "https://", "https://").empty(), "bare: https:// alone refused");

  std::system(("rm -rf '" + base + "'").c_str());
  std::printf(failures ? "%d FAILED\n" : "ALL PASS\n", failures);
  return failures ? 1 : 0;
}
