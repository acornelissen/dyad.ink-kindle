// Host test for the network switch (KindleNet.h networkAllowed,
// serversAllowed): which environments allow outgoing features and servers
// (framework unchanged; bare: outgoing with a trusted CPK_WIFI_CMD unless
// CPK_NETWORK=0, servers with a trusted helper too: File transfer opens them
// only while its screen is open, KindleServe.h), and that the mDNS responder
// does not bind while servers are off. Each case runs in a child process, since the
// answer is read once per process. A system binary (/bin/sh, ...) stands in
// for a trusted helper (a root-owned regular file nobody else can write).
//   g++ -std=c++17 -pthread -Isrc tests/kindle_net_test.cpp src/KindleMdns.cpp src/KindleServe.cpp src/KindleLink.cpp -o /tmp/knt && /tmp/knt
#include "ESPmDNS.h"
#include "KindleNet.h"
#include "WiFi.h"

#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <type_traits>

MDNSClass MDNS;

static void setOrUnset(const char* name, const char* value) {
  if (value)
    setenv(name, value, 1);
  else
    unsetenv(name);
}

// Runs check() in a child with CPK_BARE, CPK_NETWORK and CPK_WIFI_CMD set
// (nullptr = unset); true if it returned true.
template <typename Check>
static bool inChild(const char* bare, const char* network, Check check, const char* wifiCmd = nullptr) {
  const pid_t pid = fork();
  if (pid == 0) {
    setOrUnset("CPK_BARE", bare);
    setOrUnset("CPK_NETWORK", network);
    setOrUnset("CPK_WIFI_CMD", wifiCmd);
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
  // The rules themselves.
  using kindle_net::outgoingRule;
  using kindle_net::serversRule;
  expect(outgoingRule(false, nullptr, false) && outgoingRule(false, "", true), "rule: framework, unset = on");
  expect(!outgoingRule(false, "0", true), "rule: framework, 0 = off");
  expect(outgoingRule(false, "1", false), "rule: framework, 1 = on");
  expect(!outgoingRule(true, nullptr, false), "rule: bare, no helper = off");
  expect(outgoingRule(true, nullptr, true), "rule: bare, trusted helper = on");
  expect(!outgoingRule(true, "0", true), "rule: bare, CPK_NETWORK=0 = off even with a helper");
  expect(!outgoingRule(true, "off", true), "rule: bare, CPK_NETWORK=off = off");
  expect(outgoingRule(true, "1", false), "rule: bare, CPK_NETWORK=1 = on without a helper");
  expect(serversRule(false, true, false) && !serversRule(false, false, true), "rule: framework servers follow outgoing");
  expect(serversRule(true, true, true), "rule: bare, outgoing and a trusted helper = servers on");
  expect(!serversRule(true, true, false), "rule: bare, outgoing without a trusted helper (CPK_NETWORK=1) = off");
  expect(!serversRule(true, false, true), "rule: bare, outgoing off = servers off");

  // The Calibre discovery reply prints WiFi.getHostname() into a UDP answer:
  // a pointer into a String that is gone sent freed memory (log text) to
  // anyone on the network. ESP32's API returns a lasting const char*.
  static_assert(std::is_same<decltype(std::declval<WiFiClass&>().getHostname()), const char*>::value,
                "WiFi.getHostname() returns a lasting const char*");
  {
    WiFiClass wifi;
    const char* hostname = wifi.getHostname();
    std::string other(64, 'X');
    expect(std::strcmp(hostname, "crosspoint-simulator") == 0, "WiFi.getHostname() still valid after other allocations");
  }

  auto allowed = [] { return kindle_net::networkAllowed(); };
  auto servers = [] { return kindle_net::serversAllowed(); };
  // A root-owned regular file nobody else can write (/bin/sh is a symlink on
  // Alpine, so try a few).
  const char* trusted = nullptr;
  for (const char* c : {"/bin/sh", "/bin/busybox", "/bin/ls", "/usr/bin/env"}) {
    if (kindle_maint::commandTrusted(c)) {
      trusted = c;
      break;
    }
  }
  if (!trusted) {
    std::puts("FAIL: no root-owned executable to stand in for a trusted helper");
    return 1;
  }
  expect(!inChild("1", nullptr, allowed), "bare system: network off by default (no helper)");
  expect(inChild("0", nullptr, allowed), "Kindle framework: network on by default");
  expect(inChild("0", nullptr, servers), "Kindle framework: servers on by default");
  expect(!inChild("0", "0", servers), "Kindle framework, CPK_NETWORK=0: servers off");
  expect(inChild("1", "1", allowed), "bare system, CPK_NETWORK=1: outgoing on");
  expect(!inChild("1", "1", servers), "bare system, CPK_NETWORK=1: servers still off");
  expect(!inChild("0", "0", allowed), "Kindle framework, CPK_NETWORK=0: off");
  expect(!inChild("1", "", allowed), "bare system, CPK_NETWORK empty: off");
  expect(inChild("1", nullptr, allowed, trusted), "bare system, trusted CPK_WIFI_CMD: outgoing on");
  expect(inChild("1", nullptr, servers, trusted), "bare system, trusted CPK_WIFI_CMD: servers on (File transfer)");
  expect(!inChild("1", "0", servers, trusted), "bare system, CPK_NETWORK=0 with a trusted helper: servers off");
  expect(!inChild("1", "0", allowed, trusted), "bare system, CPK_NETWORK=0 with a trusted helper: off");
  expect(!inChild("1", nullptr, allowed, "relative/wifi.sh"), "bare system, relative CPK_WIFI_CMD: off");
  expect(!inChild("1", nullptr, allowed, "/nonexistent/wifi.sh"), "bare system, missing CPK_WIFI_CMD: off");
  expect(inChild("1", nullptr, [] { return !MDNS.begin("CrossPoint"); }),
         "mDNS does not start while the network is off");
  expect(inChild("1", "1", [] { return !MDNS.begin("CrossPoint"); }),
         "mDNS does not start on a bare system with CPK_NETWORK=1 and no helper (servers off)");
  if (failures) {
    std::puts("FAILED");
    return 1;
  }
  std::puts("ALL PASS");
}
