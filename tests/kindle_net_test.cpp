// Host test for the network switch (KindleNet.h networkAllowed): which
// environments allow network features, and that the mDNS responder does not
// bind while they are off. Each case runs in a child process, since the
// answer is read once per process.
//   g++ -std=c++17 -pthread -Isrc tests/kindle_net_test.cpp src/KindleMdns.cpp -o /tmp/knt && /tmp/knt
#include "ESPmDNS.h"
#include "KindleNet.h"

#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>

MDNSClass MDNS;

static void setOrUnset(const char* name, const char* value) {
  if (value)
    setenv(name, value, 1);
  else
    unsetenv(name);
}

// Runs check() in a child with CPK_BARE and CPK_NETWORK set (nullptr =
// unset); true if it returned true.
template <typename Check>
static bool inChild(const char* bare, const char* network, Check check) {
  const pid_t pid = fork();
  if (pid == 0) {
    setOrUnset("CPK_BARE", bare);
    setOrUnset("CPK_NETWORK", network);
    _exit(check() ? 0 : 1);
  }
  int status = 0;
  waitpid(pid, &status, 0);
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int main() {
  int failures = 0;
  auto expect = [&](bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
  };
  auto allowed = [] { return kindle_net::networkAllowed(); };
  expect(!inChild("1", nullptr, allowed), "bare system: network off by default");
  expect(inChild("0", nullptr, allowed), "Kindle framework: network on by default");
  expect(inChild("1", "1", allowed), "bare system, CPK_NETWORK=1: on");
  expect(!inChild("0", "0", allowed), "Kindle framework, CPK_NETWORK=0: off");
  expect(!inChild("1", "", allowed), "bare system, CPK_NETWORK empty: off");
  expect(inChild("1", nullptr, [] { return !MDNS.begin("CrossPoint"); }),
         "mDNS does not start while the network is off");
  if (failures) {
    std::puts("FAILED");
    return 1;
  }
  std::puts("ALL PASS");
}
