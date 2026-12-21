// Unit test for KindlePrivacy.cpp: firmware log lines that carry personal
// data come out without it; other lines are unchanged.
//   g++ -std=c++17 -Isrc tests/kindle_privacy_test.cpp src/KindlePrivacy.cpp -o /tmp/kpt && /tmp/kpt
#include "KindlePrivacy.h"

#include <cstdio>
#include <cstring>
#include <string>

static int failures = 0;

static void expect(const char* in, const char* want) {
  std::string line = in;
  kindle_privacy::scrubLogLine(line);
  if (line != want) {
    std::printf("FAIL\n  in:   %s\n  got:  %s\n  want: %s\n", in, line.c_str(), want);
    ++failures;
  }
}

int main() {
  // Wi-Fi network names, addresses, host names (firmware log formats).
  expect("[1] [DBG] [WEB] Updated Wi-Fi network at index 2 (SSID: Smith Family 5G)",
         "[1] [DBG] [WEB] Updated Wi-Fi network at index 2 (SSID: <network>)");
  expect("[1] [DBG] [WEB] Added Wi-Fi network: Smith Family 5G", "[1] [DBG] [WEB] Added Wi-Fi network: <network>");
  expect("[1] [DBG] [WEBACT] SSID: Home Net", "[1] [DBG] [WEBACT] SSID: <network>");
  expect("[1] [DBG] [WEBACT] IP: 192.168.1.37", "[1] [DBG] [WEBACT] IP: <ip>");
  expect("[1] [DBG] [WEBACT] mDNS started: http://crosspoint-a1b2.local/",
         "[1] [DBG] [WEBACT] mDNS started: http://<host>.local/");
  expect("[1] [DBG] [WIFI] Connected BSSID: a4:2b:b0:12:34:56, channel: 6, RSSI: -50 dBm",
         "[1] [DBG] [WIFI] Connected BSSID: <mac>, channel: 6, RSSI: -50 dBm");
  expect("[1] [DBG] [WiFi] Using saved password for Smith Family 5G, length: 12",
         "[1] [DBG] [WiFi] Using saved password for <network>, length: 12");
  expect("[1] [DBG] [WiFi] Using saved password for hidden network Hidden Net",
         "[1] [DBG] [WiFi] Using saved password for hidden network <network>");
  expect("[1] [DBG] [WIFI] Attempting saved network: Home Net", "[1] [DBG] [WIFI] Attempting saved network: <network>");
  expect("[1] [DBG] [WIFI] Saved network failed: Home Net", "[1] [DBG] [WIFI] Saved network failed: <network>");
  expect("[1] [INF] [SLP] Joining Home Net", "[1] [INF] [SLP] Joining <network>");
  expect("[1] [INF] [SLP] Join of Home Net timed out (status 6)", "[1] [INF] [SLP] Join of <network> timed out (status 6)");
  expect("[1] [ERR] [WCS] Discarding corrupted password for Home Net (invalid length)",
         "[1] [ERR] [WCS] Discarding corrupted password for <network> (invalid length)");
  expect("[1] [ERR] [WCS] Discarding oversized password for Home Net",
         "[1] [ERR] [WCS] Discarding oversized password for <network>");
  expect("[1] [DBG] [WCS] Added credentials for: Home Net", "[1] [DBG] [WCS] Added credentials for: <network>");
  // Accounts, logins and tokens.
  expect("[1] [DBG] [KRS] Set credentials for user: jane.doe", "[1] [DBG] [KRS] Set credentials for user: <user>");
  // The sync server as typed: with or without a scheme, with a login.
  expect("[1] [DBG] [KRS] Set server URL: sync.smith-family.net:7200",
         "[1] [DBG] [KRS] Set server URL: <server>");
  expect("[1] [DBG] [KRS] Set server URL: https://jane:pw@sync.smith-family.net/",
         "[1] [DBG] [KRS] Set server URL: <server>");
  expect("[1] [DBG] [KOSync] Updating progress: https://sync.smith-family.net/syncs/progress (heap: 1)",
         "[1] [DBG] [KOSync] Updating progress: https://<host>/syncs/progress (heap: 1)");
  expect("[1] [DBG] [HTTP] Fetching: https://jane:s3cret@opds.example.com/catalog?token=abc123&page=2",
         "[1] [DBG] [HTTP] Fetching: https://<user>@<host>/catalog?token=<redacted>&page=2");
  // Host names in URLs (a catalogue or sync server may be someone's home
  // server; the address rule covers plain IPv4).
  expect("[1] [ERR] [HTTP] wolfSSL request failed: status 404: https://books.smith-family.net:8443/opds/new",
         "[1] [ERR] [HTTP] wolfSSL request failed: status 404: https://<host>/opds/new");
  expect("[1] [DBG] [OPDS] Downloading: http://catalog.test/dl/book.epub -> /Books/A - B.epub",
         "[1] [DBG] [OPDS] Downloading: http://<host>/dl/book.epub -> /Books/A - B.epub");
  expect("[1] [DBG] [KOSync] Authenticating: https://sync.koreader.rocks/users/auth (heap: 1048576)",
         "[1] [DBG] [KOSync] Authenticating: https://<host>/users/auth (heap: 1048576)");
  expect("[1] [DBG] [HTTP] Fetching: http://[fd00::1]:8080/opds", "[1] [DBG] [HTTP] Fetching: http://<host>/opds");
  expect("[1] [DBG] [HTTP] Fetching: http://catalog.test?q=x", "[1] [DBG] [HTTP] Fetching: http://<host>?q=x");
  expect("[1] [INF] [LCPDEV] Enrolled as 4f9a-device-77", "[1] [INF] [LCPDEV] Enrolled as <id>");
  expect("[1] [DBG] [OPS] Added server: Jane's library", "[1] [DBG] [OPS] Added server: <server>");
  expect("[1] [DBG] [OPS] Removed server: Jane's library", "[1] [DBG] [OPS] Removed server: <server>");
  expect("[1] [DBG] [WEB] Added new OPDS server: Jane's library", "[1] [DBG] [WEB] Added new OPDS server: <server>");
  expect("[1] [DBG] [OPS] Updated server: Jane's library", "[1] [DBG] [OPS] Updated server: <server>");
  // OPDS: the catalogue URL as typed, unparsable URLs, OAuth tokens and codes
  // in a query or fragment.
  expect("[1] [ERR] [OPDS] Failed to persist OPDS tokens for books.smith-family.net/opds",
         "[1] [ERR] [OPDS] Failed to persist OPDS tokens for <server>");
  expect("[1] [ERR] [OPDS] Failed to persist OPDS tokens for https://books.smith-family.net/opds",
         "[1] [ERR] [OPDS] Failed to persist OPDS tokens for <server>");
  expect("[1] [ERR] [HTTP] bad URL: books.smith-family.net:8443/opds", "[1] [ERR] [HTTP] bad URL: <url>");
  expect("[1] [DBG] [OPDS] Resolved indirect acquisition -> https://cdn.example.com/b.epub?access_token=eyJh.x-y&x=1 "
         "(epub=1)",
         "[1] [DBG] [OPDS] Resolved indirect acquisition -> https://<host>/b.epub?access_token=<redacted>&x=1 (epub=1)");
  expect("[1] [DBG] [HTTP] Fetching: https://auth.example.com/cb#access_token=abc123&token_type=bearer",
         "[1] [DBG] [HTTP] Fetching: https://<host>/cb#access_token=<redacted>&token_type=bearer");
  expect("[1] [DBG] [HTTP] Fetching: https://auth.example.com/cb?code=Zx9&refresh_token=r1&api_key=k",
         "[1] [DBG] [HTTP] Fetching: https://<host>/cb?code=<redacted>&refresh_token=<redacted>&api_key=<redacted>");
  // Sync and catalog log lines that carry no user name stay as they are.
  expect("[1] [DBG] [KOSync] Create user response: 201", "[1] [DBG] [KOSync] Create user response: 201");
  expect("[1] [ERR] [OPDS] Server requires login but no credentials are configured",
         "[1] [ERR] [OPDS] Server requires login but no credentials are configured");
  // Lines without personal data stay exactly as they are. (Public host names
  // such as sync.koreader.rocks are scrubbed too now: the rule cannot tell.)
  const char* const kept[] = {
      // The port's own Wi-Fi link and fetch lines carry no values.
      "[kindle] wifi link: coming up",
      "[kindle] wifi link: up failed (helper error)",
      "[kindle] wifi link: going down (screen closed)",
      "[kindle] wifi connect: failed",
      "[kindle] network: outgoing on (Wi-Fi helper), servers off (bare system)",
      "[kindle] fetch failed: TLS: certificate not trusted, refused",
      "[kindle] fetch failed: login with a line break refused",
      "[kindle] opds: removed opds.json from the storage (bare: not used)",
      "[kindle] opds: could not save the catalogue list",
      "[1] [INF] [OPDS] Using HTTP Basic authentication",
      "[1] [ERR] [OPDS] OAuth token request failed (status 401)",
      "[1] [DBG] [OPS] Loaded 2 OPDS servers from file",
      "[kindle] fetch failed: TLS: no CA certificates to verify with (bare system: apk add ca-certificates)",
      "[1] [DBG] [MAIN] Starting CrossPoint version kindle-0.3.0",
      "Linux version 4.9.77-lab126 (gcc version 4.9.4 (Linaro GCC 4.9-2017.01) ) #1 SMP",
      "[1] [DBG] [ERS] Page render (tiled): prewarm=5ms bw_render=149ms total=2001ms",
  };
  for (const char* line : kept) expect(line, line);
  // Whole buffers keep their newlines.
  const char buf[] = "[1] [DBG] [WEBACT] IP: 10.0.0.5\n[2] [DBG] [MAIN] ok\n";
  if (kindle_privacy::scrub(buf, std::strlen(buf)) != "[1] [DBG] [WEBACT] IP: <ip>\n[2] [DBG] [MAIN] ok\n") {
    std::printf("FAIL buffer\n");
    ++failures;
  }
  std::puts(failures ? "FAILED" : "ALL PASS");
  return failures ? 1 : 0;
}
