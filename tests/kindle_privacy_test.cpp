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
  // (Book file names in a URL path or a storage path go too: see below.)
  expect("[1] [DBG] [OPDS] Downloading: http://catalog.test/dl/book.epub -> /Books/A - B.epub",
         "[1] [DBG] [OPDS] Downloading: http://<host>/<path>.epub -> <path>.epub");
  expect("[1] [DBG] [KOSync] Authenticating: https://sync.koreader.rocks/users/auth (heap: 1048576)",
         "[1] [DBG] [KOSync] Authenticating: https://<host>/users/auth (heap: 1048576)");
  expect("[1] [DBG] [HTTP] Fetching: http://[fd00::1]:8080/opds", "[1] [DBG] [HTTP] Fetching: http://<host>/opds");
  expect("[1] [DBG] [HTTP] Fetching: http://catalog.test?page=2", "[1] [DBG] [HTTP] Fetching: http://<host>?page=2");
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
         "[1] [DBG] [OPDS] Resolved indirect acquisition -> https://<host>/<path>.epub?access_token=<redacted>&x=1 "
         "(epub=1)");
  expect("[1] [DBG] [HTTP] Fetching: https://auth.example.com/cb#access_token=abc123&token_type=bearer",
         "[1] [DBG] [HTTP] Fetching: https://<host>/cb#access_token=<redacted>&token_type=bearer");
  expect("[1] [DBG] [HTTP] Fetching: https://auth.example.com/cb?code=Zx9&refresh_token=r1&api_key=k",
         "[1] [DBG] [HTTP] Fetching: https://<host>/cb?code=<redacted>&refresh_token=<redacted>&api_key=<redacted>");
  // Books: no file name, folder, title, author or document id (each line is
  // a firmware format string with a realistic value).
  // Epub.cpp, ReaderActivity, BookKey, ZipFile: storage paths, also in
  // author folders, any case, with sidecar suffixes.
  expect("[132] [DBG] [EBP] Loading ePub: /Wilde, Oscar - The Picture of Dorian Gray.epub",
         "[132] [DBG] [EBP] Loading ePub: <path>.epub");
  expect("[1] [DBG] [EBP] Loaded ePub: /Books/Wilde, Oscar/The Picture of Dorian Gray.EPUB",
         "[1] [DBG] [EBP] Loaded ePub: <path>.EPUB");
  expect("[1] [ERR] [READER] File does not exist: /Books/Jane's diary (draft).txt",
         "[1] [ERR] [READER] File does not exist: <path>.txt");
  expect("[1] [ERR] [BKEY] Write failed: /Books/Dorian Gray.epub.key.tmp",
         "[1] [ERR] [BKEY] Write failed: <path>.epub.key.tmp");
  expect("[1] [ERR] [ZIP] Failed to read entry name for /Books/Dorian Gray.epub: expected 12 bytes, got 3",
         "[1] [ERR] [ZIP] Failed to read entry name for <path>.epub: expected 12 bytes, got 3");
  // Txt.cpp, XtcParser.cpp: paths before a tail with numbers; XTC metadata.
  expect("[1] [DBG] [TXT] Converting TXT/MD to HTML: /Notes/Dorian Gray (annotated).md (12345 bytes)",
         "[1] [DBG] [TXT] Converting TXT/MD to HTML: <path>.md (12345 bytes)");
  expect("[1] [DBG] [XTC] Opened file: /Comics/Asterix the Gaul.xtch (48 pages, 480x800)",
         "[1] [DBG] [XTC] Opened file: <path>.xtch (48 pages, 480x800)");
  expect("[1] [DBG] [XTC] Title: The Picture of Dorian Gray", "[1] [DBG] [XTC] Title: <book>");
  expect("[1] [DBG] [XTC] Author: Oscar Wilde", "[1] [DBG] [XTC] Author: <book>");
  // EpubReaderActivity: two paths in one line; the cache folders stay.
  expect("[1] [INF] [ERS] Moving finished epub: /Books/Wilde, Oscar - Dorian Gray.epub -> /read/Wilde, Oscar - Dorian "
         "Gray.epub",
         "[1] [INF] [ERS] Moving finished epub: <path>.epub -> <path>.epub");
  expect("[1] [ERR] [ERS] Failed to move sidecar /Books/Dorian Gray.epub.key -> /read/Dorian Gray.epub.key",
         "[1] [ERR] [ERS] Failed to move sidecar <path>.epub.key -> <path>.epub.key");
  // A line cut at 255 bytes by logPrintf loses the extension; folders have
  // none (NextBookFinder, FileBrowserActivity, LibraryBuilder, OPDS).
  expect("[1] [DBG] [EBP] Loading ePub: /Books/Wilde, Oscar/The Picture of Dor",
         "[1] [DBG] [EBP] Loading ePub: <path>");
  expect("[1] [ERR] [NBF] Cannot open folder: /Books/Wilde, Oscar", "[1] [ERR] [NBF] Cannot open folder: <path>");
  expect("[1] [ERR] [LIBIDX] cannot resume directory /Wilde, Oscar at 12",
         "[1] [ERR] [LIBIDX] cannot resume directory <path> at 12");
  expect("[1] [ERR] [OPDS] mkdir failed for /Oscar Wilde, using SD root",
         "[1] [ERR] [OPDS] mkdir failed for <path>, using SD root");
  // ScreenshotUtil names the folder and file after the book's title.
  expect("[1] [DBG] [SCR] Screenshot saved to /screenshots/The_Picture_of_Dorian_Gray/"
         "The_Picture_of_Dorian_Gray_ch3_p5_10pct_1234.bmp",
         "[1] [DBG] [SCR] Screenshot saved to <path>");
  // File transfer (web page, WebSocket, WebDAV): bare names, folders,
  // request targets.
  expect("[1] [DBG] [WEB] [UPLOAD] START: Wilde, Oscar - Dorian Gray.epub to path: /Books/Wilde, Oscar",
         "[1] [DBG] [WEB] [UPLOAD] START: <book>.epub to path: <path>");
  expect("[1] [DBG] [WEB] [UPLOAD] Complete: Wilde, Oscar - Dorian Gray.epub (301234 bytes in 812 ms, avg 362.3 KB/s)",
         "[1] [DBG] [WEB] [UPLOAD] Complete: <book>.epub (301234 bytes in 812 ms, avg 362.3 KB/s)");
  expect("[1] [DBG] [WS] Text from client 0: START:Dorian Gray.epub:301234:/Books/Wilde, Oscar",
         "[1] [DBG] [WS] Text from client 0: <message>");
  expect("[1] [DBG] [WS] Starting upload: Dorian Gray.epub (301234 bytes) to /Books/Wilde, Oscar/Dorian Gray.epub",
         "[1] [DBG] [WS] Starting upload: <book>.epub (301234 bytes) to <path>.epub");
  expect("[1] [DBG] [WS] START rejected: invalid filename 'Dorian Gray'",
         "[1] [DBG] [WS] START rejected: invalid filename '<book>");
  expect("[1] [DBG] [WEB] Rejected unsafe folder name: Wilde, Oscar",
         "[1] [DBG] [WEB] Rejected unsafe folder name: <book>");
  expect("[1] [ERR] [FileBrowser] Invalid rename target: Dorian Gray",
         "[1] [ERR] [FileBrowser] Invalid rename target: <book>");
  expect("[1] [DBG] [DAV] PROPFIND /Books/Wilde, Oscar depth=1", "[1] [DBG] [DAV] PROPFIND <path> depth=1");
  expect("[1] [DBG] [DAV] MOVE /Books/A.epub -> /Books/Wilde, Oscar/A.epub (overwrite=0)",
         "[1] [DBG] [DAV] MOVE <path>.epub -> <path>.epub (overwrite=0)");
  expect("[1] [DBG] [DAV] LOCK /Books/Wilde, Oscar (dummy)", "[1] [DBG] [DAV] LOCK <path> (dummy)");
  expect("[1] [DBG] [WEB] [SIM] PROPFIND /Books/Wilde,%20Oscar/", "[1] [DBG] [WEB] [SIM] PROPFIND <path>");
  expect("[1] [DBG] [WEB] [SIM] GET /download?path=%2FBooks%2FWilde%2C%20Oscar%2FDorian.epub",
         "[1] [DBG] [WEB] [SIM] GET /download?path=<redacted>");
  // LibraryListActivity logs the titles of the rows it draws.
  expect("[1] [DBG] [LIB] page tab=0 top=0 full=5 loaded=5 body=120..1400 next=5 title=The Picture of Dorian Gray",
         "[1] [DBG] [LIB] page tab=0 top=0 full=5 loaded=5 body=120..1400 next=5 title=<book>");
  // KOReader sync: document ids (MD5 of the file name), the request body
  // with metadata, whole or cut at 255 bytes.
  expect("[1] [DBG] [KODoc] Filename hash: 5d41402abc4b2a76b9719d911017c592 (from 'Wilde, Oscar - The Picture of "
         "Dorian Gray.epub')",
         "[1] [DBG] [KODoc] Filename hash: <doc> (from '<book>.epub')");
  expect("[1] [DBG] [KOSync] Getting progress: https://sync.koreader.rocks/syncs/progress/"
         "ffe18e5b355d104879c32680eacf4e17 (heap: 1048576)",
         "[1] [DBG] [KOSync] Getting progress: https://<host>/syncs/progress/<doc> (heap: 1048576)");
  expect("[1] [DBG] [KOSync] Remote: result=0 doc=ffe18e5b355d104879c32680eacf4e17 local=0.716603 remote=0.000000 "
         "xpath=/body/DocFragment[3]/body/h1[1]/text()[1].0",
         "[1] [DBG] [KOSync] Remote: result=0 doc=<doc> local=0.716603 remote=0.000000 "
         "xpath=/body/DocFragment[3]/body/h1[1]/text()[1].0");
  expect("[14165] [DBG] [KOSync] Request body: {\"document\":\"ffe18e5b355d104879c32680eacf4e17\",\"metadata\":"
         "{\"filename\":\"Dorian.epub\",\"title\":\"Dorian \\\"Gray\\\"\",\"authors\":\"Oscar Wilde\",\"publisher\":"
         "\"Penguin\"},\"progress\":\"/body/DocFragment[3]/body/h1[1]/text()[1].0\",\"percentage\":0.716603}",
         "[14165] [DBG] [KOSync] Request body: {\"document\":\"<doc>\",\"metadata\":\"<book>\",\"progress\":"
         "\"/body/DocFragment[3]/body/h1[1]/text()[1].0\",\"percentage\":0.716603}");
  {
    std::string cut = "[14165] [DBG] [KOSync] Request body: {\"document\":\"ffe18e5b355d104879c32680eacf4e17\","
                      "\"metadata\":{\"filename\":\"Wilde, Oscar - The Picture of Dorian Gray.epub\",\"title\":\"The "
                      "Picture of Dorian Gray\",\"authors\":\"Oscar Wilde\"},\"progress\":\"/body/DocFragment[3]\"}";
    for (size_t len : {120, 150, 180, 255}) {
      std::string line = cut.substr(0, len);
      kindle_privacy::scrubLogLine(line);
      if (line.find("Wilde") != std::string::npos || line.find("Dorian") != std::string::npos ||
          line.find("ffe18e5b") != std::string::npos) {
        std::printf("FAIL cut at %zu: %s\n", len, line.c_str());
        ++failures;
      }
    }
  }
  // OPDS: a download URL that names the book, the destination, searches.
  expect("[1] [DBG] [OPDS] Downloading: https://standardebooks.org/ebooks/oscar-wilde/the-picture-of-dorian-gray/"
         "downloads/oscar-wilde_the-picture-of-dorian-gray.epub?source=feed -> /Books/Wilde, Oscar - The Picture of "
         "Dorian Gray.epub",
         "[1] [DBG] [OPDS] Downloading: https://<host>/<path>.epub?source=feed -> <path>.epub");
  expect("[1] [DBG] [HTTP] Fetching: http://catalog.test/opds/search?q=dorian+gray&page=2",
         "[1] [DBG] [HTTP] Fetching: http://<host>/opds/search?q=<redacted>&page=2");
  // Plugins: download names and destinations.
  expect("[1] [ERR] [PCAT] unsafe filename rejected: ../Dorian Gray.epub",
         "[1] [ERR] [PCAT] unsafe filename rejected: <book>");
  expect("[1] [ERR] [PEVT] unsafe download dest rejected: /Books/Wilde, Oscar/../x.epub",
         "[1] [ERR] [PEVT] unsafe download dest rejected: <path>.epub");
  // The simulator's storage layer, through the scrubber (HalStorage.cpp).
  expect("[SIM] open failed: /Books/Dorian Gray.epub.key (flags=0x0 errno=2 No such file or directory)",
         "[SIM] open failed: <path>.epub.key (flags=0x0 errno=2 No such file or directory)");
  // Not books: cache files keyed by a hash of the path, the firmware's own
  // files and folders, KOReader positions, paths inside the EPUB, timings.
  const char* const keptPaths[] = {
      "[SIM] open failed: /.crosspoint/epub_1670839035/book.bin (flags=0x0 errno=2 No such file or directory)",
      ("[1] [ERR] [ERS] Failed to rename cache dir /.crosspoint/epub_1670839035 -> /.crosspoint/epub_2203947712 "
       "(non-fatal)"),
      "[1] [ERR] [CLIP] Clipping file truncated at text, record 3: /.crosspoint/clippings/epub_1670839035.bin",
      "[1] [DBG] [SLP] Rendering sleep cover: /.crosspoint/epub_1670839035/cover.bmp",
      "[1] [DBG] [SLP] Loading: /sleep/beach.bmp",
      "[1] [ERR] [CLIP] Failed to open /My Clippings.txt for append",
      "[1] [DBG] [SDFS] Streaming TTF /fonts/Literata/Literata-Regular.ttf (412 KB) from SD",
      "[1] [ERR] [DICT] /dictionaries/oxford/oxford.idx missing (compressed .idx.gz is not supported)",
      "[1] [ERR] [PCAT] README unreadable, empty, or over 65536 bytes: /plugins/weather/README.md",
      "[1] [DBG] [KOSync] Got progress: 71.66% at /body/DocFragment[3]/body/h1[1]/text()[1].0",
      "[1] [DBG] [EBP] Parsing content.opf: OEBPS/content.opf",
      "[1] [DBG] [ERS] Loading file: OEBPS/Text/chapter01.xhtml, index: 3",
      "[1] [DBG] [WEB] Scanning files in: /",
      "[1] [DBG] [WEB] [SIM] GET /api/files",
      "[1] [DBG] [KOSync] Updating progress: https://<host>/syncs/progress (heap: 1)",
      "[1] [DBG] [IMG] Cache written: /.crosspoint/epub_1670839035/img_3_0.pxc (600x800, 120004 bytes)",
      "[1] [DBG] [ERS] Page 3/12 rendered in 412 ms (heap 1048576/2097152, 21 KB/s)",
  };
  for (const char* line : keptPaths) expect(line, line);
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
