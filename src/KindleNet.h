#pragma once
// Kindle networking helpers. The Kindle OS owns Wi-Fi (join networks from the
// Kindle's own settings); CrossPoint needs the address it got (ipv4) and
// switches the radio on and off around its network screens (setRadio; see
// RadioState below and kual/crosspoint/bin/crosspoint.sh).

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "KindleMaint.h"
#include "KindleSystem.h"

namespace kindle_net {

// Network features. Outgoing: OPDS, sync, every HTTP fetch (curl),
// NetworkClient::connect and WiFi.begin. Servers: the file transfer server
// (HTTP, WebSocket, WebDAV), softAP and the mDNS responder.
//
// Kindle framework (Amazon's wifid owns the link): both follow CPK_NETWORK,
// default on; CPK_NETWORK=0 turns them off. Unchanged.
//
// Bare system: servers (file transfer, Calibre, mDNS) are allowed when
// outgoing is on and CPK_WIFI_CMD names a trusted helper: they listen only
// while the File transfer or Calibre screen is open, and the helper opens
// the firewall for them (`serve on|off`, KindleServe.h); softAP never.
// Outgoing follows CPK_NETWORK in the environment when it is set
// (0 = off whatever else; 1 = on, the link then managed outside CrossPoint
// unless a helper exists), and otherwise is on exactly when CPK_WIFI_CMD
// names a trusted helper (KindleMaint.h rule): the reader brings the link
// up through it (KindleLink.h). crosspoint-bare.sh never sets CPK_NETWORK
// and refuses it from crosspoint.conf.
//
// Blocked: Wi-Fi never reports a connection, servers do not listen, clients
// do not connect. Both are decided once per process.

// The rules, without the environment (tests).
inline bool outgoingRule(bool bare, const char* cpkNetwork, bool wifiHelperTrusted) {
  return kindle_system::switchOn(cpkNetwork, bare ? wifiHelperTrusted : true);
}
inline bool serversRule(bool bare, bool outgoing, bool wifiHelperTrusted) {
  return bare ? outgoing && wifiHelperTrusted : outgoing;
}

// CPK_WIFI_CMD names a helper that passes the trust rule (bare only).
inline bool wifiHelperTrusted() {
  const char* cmd = std::getenv("CPK_WIFI_CMD");
  return cmd && *cmd && kindle_maint::commandTrusted(cmd);
}

inline bool networkAllowed() {
  static const bool allowed = [] {
    const bool bare = kindle_system::bare();
    const char* setting = std::getenv("CPK_NETWORK");
    const bool helper = bare && (!setting || !*setting) && wifiHelperTrusted();
    const bool on = outgoingRule(bare, setting, helper);
    if (!bare) {
      if (!on) std::fprintf(stderr, "[kindle] network features off (CPK_NETWORK=1 turns them on)\n");
    } else if (!on) {
      std::fprintf(stderr, "[kindle] network: off (%s)\n",
                   setting && *setting ? "CPK_NETWORK" : "no trusted CPK_WIFI_CMD");
    } else {
      std::fprintf(stderr, "[kindle] network: outgoing on (%s), servers %s\n",
                   setting && *setting ? "CPK_NETWORK" : "Wi-Fi helper",
                   wifiHelperTrusted() ? "while their screen is open" : "off (no trusted CPK_WIFI_CMD)");
    }
    return on;
  }();
  return allowed;
}

// File transfer server, WebSocket server, softAP (never when bare), mDNS
// responder. Decided once per process, like networkAllowed().
inline bool serversAllowed() {
  static const bool allowed = [] {
    const bool bare = kindle_system::bare();
    const bool outgoing = networkAllowed();
    return serversRule(bare, outgoing, bare && outgoing && wifiHelperTrusted());
  }();
  return allowed;
}

// IPv4 address of wlan0 (or, failing that, any other non-loopback interface
// that is up, e.g. usb0 with USBNetwork). Returns 0 when there is none.
// Host byte order.
inline uint32_t ipv4() {
  ifaddrs* list = nullptr;
  if (getifaddrs(&list) != 0) return 0;
  uint32_t wlan = 0, other = 0;
  for (ifaddrs* it = list; it; it = it->ifa_next) {
    if (!it->ifa_addr || it->ifa_addr->sa_family != AF_INET) continue;
    if (!(it->ifa_flags & IFF_UP) || (it->ifa_flags & IFF_LOOPBACK)) continue;
    const uint32_t addr = ntohl(reinterpret_cast<sockaddr_in*>(it->ifa_addr)->sin_addr.s_addr);
    if (std::strcmp(it->ifa_name, "wlan0") == 0) {
      wlan = addr;
    } else if (!other) {
      other = addr;
    }
  }
  freeifaddrs(list);
  return wlan ? wlan : other;
}

// Wi-Fi radio. The launcher turns the radio off while CrossPoint runs (it
// draws power even when idle) and restores it on exit. CrossPoint turns it
// on when a network screen needs it (WiFi.mode/begin) and off again when the
// firmware is done with it (WiFi.mode(WIFI_OFF), sleep). CPK_KEEP_WIFI=1
// leaves the radio alone, and so does a bare system (no lipc; Wi-Fi is
// managed outside CrossPoint there).
struct RadioState {
  bool managed = false;  // false: never touch the radio
  bool on = false;
  long long onAtMs = 0;
};

inline long long nowMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

inline RadioState& radio() {
  static RadioState state = [] {
    RadioState r;
    const char* keep = std::getenv("CPK_KEEP_WIFI");
    const char* off = std::getenv("CPK_WIFI_WAS_TURNED_OFF");  // set by the launcher
    r.managed = !(keep && *keep == '1') && off && *off == '1' && !kindle_system::bare();
    // Managed: the real state is unknown at start (a restart after a wake
    // may follow a network session), so treat it as on; HalGPIO::begin
    // turns it off.
    r.on = true;
    return r;
  }();
  return state;
}

inline void setRadio(bool on) {
  RadioState& r = radio();
  if (!r.managed || r.on == on) return;
  r.on = on;
  if (on) r.onAtMs = nowMs();
  const char* cmd = on ? "lipc-set-prop com.lab126.cmd wirelessEnable 1 >/dev/null 2>&1"
                       : "lipc-set-prop com.lab126.cmd wirelessEnable 0 >/dev/null 2>&1";
  const int rc = std::system(cmd);
  std::fprintf(stderr, "[kindle] Wi-Fi radio %s (%d)\n", on ? "on" : "off", rc);
}

inline bool radioOn() { return radio().on; }

// Address, or 0 while a test asks to pretend the Kindle is still rejoining
// (CPK_TEST_IP_DELAY_MS after the radio comes on).
inline uint32_t ipv4Now() {
  static const long delay = [] {
    const char* v = std::getenv("CPK_TEST_IP_DELAY_MS");
    return v && *v ? std::atol(v) : 0L;
  }();
  const RadioState& r = radio();
  if (delay > 0 && r.on && nowMs() - r.onAtMs < delay) return 0;
  return ipv4();
}

// The radio was just turned on and the Kindle has not joined a network yet.
// It rejoins a known network within a few seconds; give it up to 20.
inline bool radioWarmingUp() {
  const RadioState& r = radio();
  return r.managed && r.on && !ipv4Now() && nowMs() - r.onAtMs < 20000;
}

}  // namespace kindle_net
