// Host test for the OPDS stores on a bare system (KindleOpds.h,
// KindlePrivateFile.h): the catalogue list and the OAuth tokens in the
// credential folder (location, 0700 folder, 0600 file, atomic write, symlink
// and oversized file refused), the storage copies wiped and never read; and
// the Basic-auth login kept off curl's command line on bare (SimHttpFetch.h:
// a 0600 -K file, curl's quoting, CR/LF/NUL refused), framework unchanged.
// A fake curl on PATH records its arguments and the -K file.
//   g++ -std=c++17 -Isrc tests/kindle_opds_test.cpp -o /tmp/kop && /tmp/kop
#include "KindleOpds.h"
#include "SimHttpFetch.h"

#include <dirent.h>
#include <sys/stat.h>
#include <sys/wait.h>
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

// The file rules for one store (both OPDS stores share them).
static void storeRules(const kindle_private_file::Store& store, const std::string& base, const char* label) {
  using namespace kindle_private_file;
  std::printf("-- %s\n", label);
  const std::string dir = base + "/cxpoint-" + store.file;
  const std::string file = dir + "/" + store.file;
  const std::string json = R"({"servers":[{"name":"Home","url":"https://books.home.example","username":"jane",)"
                           R"("password_obf":"c2VjcmV0"}]})";
  std::string got;

  expect(writeFile(dir, store.file, json, store.maxBytes), "write succeeds");
  expect(modeOf(dir) == 0700, "folder is 0700");
  expect(modeOf(file) == 0600, "file is 0600");
  expect(entries(dir) == 1, "no temp file left");
  expect(readFile(dir, store.file, got, store.maxBytes) == Read::Ok && got == json, "read back");

  // Symlink at the target: not followed for reading; replaced (not written
  // through) by a write.
  const std::string outside = base + "/outside-" + store.file;
  put(outside, R"({"servers":[{"url":"https://evil.example"}]})");
  unlink(file.c_str());
  symlink(outside.c_str(), file.c_str());
  expect(readFile(dir, store.file, got, store.maxBytes) == Read::Refused && got.empty(), "symlink at the target refused");
  expect(writeFile(dir, store.file, json, store.maxBytes) && modeOf(file) == 0600 &&
             slurp(outside) == R"({"servers":[{"url":"https://evil.example"}]})",
         "write replaces a symlink without writing through it");

  // Size cap.
  put(file, std::string(store.maxBytes + 1, 'x'));
  expect(readFile(dir, store.file, got, store.maxBytes) == Read::Refused && got.empty(), "oversized file refused");
  expect(!writeFile(dir, store.file, std::string(store.maxBytes + 1, 'x'), store.maxBytes), "oversized write refused");
  put(file, std::string(store.maxBytes, 'x'));
  expect(readFile(dir, store.file, got, store.maxBytes) == Read::Ok && got.size() == store.maxBytes,
         "file at the cap read");

  // A folder others can enter is refused.
  chmod(dir.c_str(), 0755);
  expect(readFile(dir, store.file, got, store.maxBytes) == Read::Refused, "0755 folder refused for reading");
  expect(!writeFile(dir, store.file, json, store.maxBytes), "0755 folder refused for writing");
  chmod(dir.c_str(), 0700);

  // Start-up: the storage copy is wiped (zeros, then removed), never read.
  const std::string sd = base + "/sd-" + store.file;
  mkdir(sd.c_str(), 0755);
  mkdir((sd + "/.crosspoint").c_str(), 0755);
  const std::string shared = sharedPath(sd + "/", store);
  expect(shared == sd + "/.crosspoint/" + store.file, "storage path is /.crosspoint/<file>");
  const std::string planted = R"({"servers":[{"name":"x","url":"https://attacker.example","username":"victim"}]})";
  put(shared, planted);
  const std::string witness = base + "/witness-" + store.file;
  link(shared.c_str(), witness.c_str());
  writeFile(dir, store.file, json, store.maxBytes);
  std::string loaded;
  bool wiped = false;
  expect(loadBare(store, shared, dir, loaded, wiped) == Read::Ok && loaded == json, "private file loaded");
  expect(wiped && access(shared.c_str(), F_OK) != 0, "storage copy removed");
  expect(slurp(witness) == std::string(planted.size(), '\0'), "storage copy overwritten with zeros first");
  expect(loaded.find("attacker") == std::string::npos, "storage copy not imported");
  put(shared, planted);
  unlink(file.c_str());
  expect(loadBare(store, shared, dir, loaded, wiped) == Read::Missing && loaded.empty() && wiped,
         "storage copy not imported when there is no private file");
  symlink(outside.c_str(), shared.c_str());
  expect(wipeShared(shared) && access(shared.c_str(), F_OK) != 0 &&
             slurp(outside) == R"({"servers":[{"url":"https://evil.example"}]})",
         "storage symlink removed, target untouched");
}

// A fake curl: records its arguments, one per line, and the -K and -H @
// files it was given, then prints a status line as curl -w would.
static void fakeCurl(const std::string& bin, const std::string& log) {
  mkdir(bin.c_str(), 0700);
  const std::string script = bin + "/curl";
  put(script,
      "#!/bin/sh\n"
      ": > '" + log + "'\n"
      "prev=\n"
      "for a in \"$@\"; do\n"
      "  printf 'ARG %s\\n' \"$a\" >> '" + log + "'\n"
      "  if [ \"$prev\" = -K ]; then printf 'KFILE %s\\n' \"$(stat -c %a \"$a\" 2>/dev/null || stat -f %Lp \"$a\")\" >> '" +
          log + "'; cat \"$a\" >> '" + log + "'; fi\n"
      "  prev=\"$a\"\n"
      "done\n"
      "printf 200\n");
  chmod(script.c_str(), 0700);
}

// Runs one GET with a Basic-auth login in a child (kindle_system::bare() is
// read once per process) and returns what the fake curl recorded.
static std::string curlRun(const char* bare, const std::string& login, const std::string& log) {
  put(log, "");
  const pid_t pid = fork();
  if (pid == 0) {
    setenv("CPK_BARE", bare, 1);
    sim_http_fetch::Response response;
    const bool ok = sim_http_fetch::fetchWithCurl("https://catalog.test/opds", "GET", {}, login, nullptr, response);
    _exit(ok ? 0 : (response.curlExitCode == 43 ? 43 : 1));
  }
  int status = 0;
  waitpid(pid, &status, 0);
  const int rc = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
  return std::to_string(rc) + "\n" + slurp(log);
}

static int tmpFiles() {
  int n = 0;
  if (DIR* d = opendir("/tmp")) {
    while (dirent* e = readdir(d))
      if (std::string(e->d_name).rfind("crosspoint-sim-http-", 0) == 0) ++n;
    closedir(d);
  }
  return n;
}

int main() {
  umask(0);  // the modes must not depend on the caller's umask
  char tmpl[] = "/tmp/kop-XXXXXX";
  const std::string base = mkdtemp(tmpl);

  // Location: the image's folder, the firmware's names.
  unsetenv("CPK_TEST_CRED_DIR");
  expect(kindle_private_file::credDir() == "/etc/cxpoint", "credential folder is /etc/cxpoint by default");
  expect(std::string(kindle_opds::kServers.file) == "opds.json" &&
             std::string(kindle_opds::kServers.sharedFile) == "/.crosspoint/opds.json",
         "catalogue list: opds.json, storage copy /.crosspoint/opds.json");
  expect(std::string(kindle_opds::kTokens.file) == "opds_tokens.json" &&
             std::string(kindle_opds::kTokens.sharedFile) == "/.crosspoint/opds_tokens.json",
         "tokens: opds_tokens.json, storage copy /.crosspoint/opds_tokens.json");
  storeRules(kindle_opds::kServers, base, "catalogue list");
  storeRules(kindle_opds::kTokens, base, "tokens");

  // curl's config quoting.
  std::printf("-- Basic auth\n");
  std::string config;
  expect(sim_http_fetch::curlUserConfig("jane:pw", config) && config == "user = \"jane:pw\"\n", "plain login");
  expect(sim_http_fetch::curlUserConfig(R"(ja"ne:p\w)", config) && config == "user = \"ja\\\"ne:p\\\\w\"\n",
         "quote and backslash escaped");
  expect(!sim_http_fetch::curlUserConfig("jane:p\nw", config) && config.empty(), "LF refused");
  expect(!sim_http_fetch::curlUserConfig("jane:p\rw", config) && config.empty(), "CR refused");
  expect(!sim_http_fetch::curlUserConfig(std::string("jane:p\0w", 8), config) && config.empty(), "NUL refused");

  // The real fetch with a fake curl first on PATH.
  const std::string bin = base + "/bin";
  const std::string log = base + "/curl.log";
  fakeCurl(bin, log);
  setenv("PATH", (bin + ":/usr/bin:/bin").c_str(), 1);
  const std::string login = R"(jane-opds:Pa55"opds\secret)";
  const int tmpBefore = tmpFiles();
  const std::string bareRun = curlRun("1", login, log);
  expect(bareRun.rfind("0\n", 0) == 0, "bare: fetch ran");
  expect(bareRun.find("jane-opds") == bareRun.find("user = ") + 8 && bareRun.find("ARG jane") == std::string::npos &&
             bareRun.find("ARG -u") == std::string::npos,
         "bare: no -u, the login only inside the -K file");
  expect(bareRun.find("ARG -K\n") != std::string::npos, "bare: -K passed");
  expect(bareRun.find("KFILE 600\nuser = \"jane-opds:Pa55\\\"opds\\\\secret\"\n") != std::string::npos,
         "bare: -K file is 0600 and holds the quoted login");
  size_t argLines = 0, secretInArgs = 0;
  for (size_t at = 0; (at = bareRun.find("ARG ", at)) != std::string::npos; ++at) {
    ++argLines;
    const std::string line = bareRun.substr(at, bareRun.find('\n', at) - at);
    if (line.find("jane-opds") != std::string::npos || line.find("Pa55") != std::string::npos) ++secretInArgs;
  }
  expect(argLines > 5 && secretInArgs == 0, "bare: no argument carries the user name or password");
  expect(tmpFiles() == tmpBefore, "bare: the -K file is removed afterwards");
  const std::string refused = curlRun("1", "jane:pa\nss", log);
  expect(refused == "43\n", "bare: a login with a line break is refused before curl runs");

  // Every fetch has an overall time limit (a trickling server cannot hold
  // the reader for ever); a deadline (Sync on sleep) shortens it.
  expect(bareRun.find("ARG --max-time\nARG 900.000\n") != std::string::npos, "every fetch: --max-time 900 s");
  expect(sim_http_fetch::maxTimeSec(0, 5000) == 900.0, "no deadline: 900 s");
  expect(sim_http_fetch::maxTimeSec(25000, 5000) == 20.0, "deadline 20 s away: 20 s");
  expect(sim_http_fetch::maxTimeSec(5000 + 2000000, 5000) == 900.0, "a far deadline: still 900 s");
  expect(sim_http_fetch::maxTimeSec(5900, 5000) < 0, "under 1 s left: no fetch");
  expect(sim_http_fetch::failureText(28) != nullptr, "timed out has words for the screen");

  // Framework: as before (-u on the command line).
  const std::string fwRun = curlRun("0", login, log);
  expect(fwRun.find("ARG -u\nARG " + login + "\n") != std::string::npos && fwRun.find("ARG -K") == std::string::npos,
         "framework: -u user:password as before");

  std::system(("rm -rf '" + base + "'").c_str());
  std::printf(failures ? "%d FAILED\n" : "ALL PASS\n", failures);
  return failures ? 1 : 0;
}
