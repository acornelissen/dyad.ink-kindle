// Host test for the bare system's file transfer request rules
// (KindleServeRules.h): the path rule (dot folders, "..", FAT aliases and
// trailing dots, device files at the top), routes (only the file manager and
// fonts), Host and Origin, body sizes and the queue, the arguments every
// route touches (including the names it builds), the delete list's JSON,
// and the WebSocket handshake and upload START.
//   g++ -std=c++17 -Isrc tests/kindle_serve_rules_test.cpp -o /tmp/ksr && /tmp/ksr
#include "KindleServeRules.h"
#include "WString.h"

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace r = kindle_serve_rules;

static int failures = 0;
static void expect(bool ok, const std::string& what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok) ++failures;
}

static const uint32_t kAddr = (192u << 24) | (168u << 16) | (1u << 8) | 23u;  // 192.168.1.23

static r::Head head(const std::string& method, const std::string& path,
                    std::vector<std::pair<std::string, std::string>> headers, int port = 80) {
  r::Head h;
  h.method = method;
  h.path = path;
  h.headers = std::move(headers);
  h.addr = kAddr;
  h.port = port;
  h.pagePort = 80;
  return h;
}

static int status(const r::Head& h) {
  r::Route route = r::Route::None;
  size_t length = 0;
  return r::checkHead(h, route, length).status;
}

using Args = std::vector<std::pair<std::string, std::string>>;
static int args(r::Route route, const Args& a, const std::vector<std::string>& files = {}) {
  return r::checkArgs(route, a, files).status;
}

int main() {
  // --- the path rule -----------------------------------------------------------
  for (const char* ok : {"/", "", "/Books", "/Books/", "Books/x.epub", "/Books/Sub folder/My Book.epub",
                         "/fonts/Literata/x.ttf", "/%2e%2e", "/Books/caf\xc3\xa9.epub", "/a.b.epub",
                         "/Books/version~", "/LONGFILENAME~1.EPUB"}) {
    expect(r::pathAllowed(ok), std::string("path allowed: ") + ok);
  }
  for (const char* bad : {"/.crosspoint", "/.crosspoint/settings.json", "/Books/../.crosspoint/x", "/..",
                          "/Books/..", "/./Books", "//", "/Books//x", "/Books\\..\\x", "/.simulator-nvs",
                          "/Books/.hidden", "/CROSSP~1/settings.json", "/CROSSP~1.JSO", "/wpa.conf",
                          "/WPA.CONF", "/wpa.conf.", "/wpa.conf ", "/ .crosspoint", "/crosspoint.log",
                          "/Debug.LOG", "/alpine-minirootfs.tar.gz", "/System Volume Information",
                          "/Books/XTCache", "/extensions/crosspoint/bin/crosspoint", "/koreader",
                          "/crosspoint/crosspoint.log", "/Books/run.sh", "/Books/a\nb", "/Books/a\x01",
                          "/Books/a\x7f"}) {
    std::string shown = bad;
    for (char& c : shown)
      if (static_cast<unsigned char>(c) < 0x20) c = '?';
    expect(!r::pathAllowed(bad), "path refused: " + shown);
  }
  expect(r::pathAllowed("/Books/wpa.conf") && r::pathAllowed("/Books/notes.log"),
         "device names are refused only at the top");
  expect(r::join("/", "a") == "/a" && r::join("/B", "a") == "/B/a" && r::join("/B/", "a") == "/B/a", "join");
  expect(r::parentOf("/B/a") == "/B" && r::parentOf("/a") == "/" && r::baseName("/B/a") == "a", "parent and name");

  // --- routes ----------------------------------------------------------------------
  const std::vector<std::pair<std::string, std::string>> host = {{"host", "192.168.1.23"}};
  for (const char* p : {"/", "/files", "/fonts", "/api/status", "/api/files", "/download", "/api/fonts",
                        "/assets/web.css", "/js/jszip.min.js"}) {
    expect(status(head("GET", p, host)) == 0, std::string("GET allowed: ") + p);
  }
  expect(status(head("HEAD", "/download", host)) == 0, "HEAD as GET");
  for (const char* p : {"/upload", "/mkdir", "/rename", "/move", "/delete", "/api/fonts/upload", "/api/fonts/delete"}) {
    expect(status(head("POST", p, host)) == 0, std::string("POST allowed: ") + p);
  }
  for (const char* p : {"/api/settings", "/settings", "/api/opds", "/api/opds/delete", "/api/wifi",
                        "/api/wifi/delete", "/api/plugins", "/plugin", "/plugins", "/plugins-run",
                        "/api/plugin-jobs", "/api/relay", "/api/crypto", "/api/fetch", "/api/book-key",
                        "/api/plugin-fs", "/Books/x.epub", "/.crosspoint/settings.json"}) {
    const int g = status(head("GET", p, host)), q = status(head("POST", p, host));
    expect(g == 404 && q == 404, std::string("refused (404): ") + p);
  }
  expect(status(head("POST", "/download", host)) == 405 && status(head("GET", "/upload", host)) == 405,
         "known path, wrong method: 405");
  for (const char* m : {"PROPFIND", "PUT", "DELETE", "MKCOL", "MOVE", "COPY", "LOCK", "UNLOCK", "OPTIONS", "PATCH"}) {
    const int s1 = status(head(m, "/", host)), s2 = status(head(m, "/Books/x.epub", host));
    expect((s1 == 405 || s1 == 404) && s2 == 404, std::string("WebDAV/other method refused: ") + m);
  }

  // --- Host ---------------------------------------------------------------------------
  expect(status(head("GET", "/", {{"host", "192.168.1.23:80"}})) == 0, "Host with :80");
  expect(status(head("GET", "/", {{"host", "crosspoint.local"}})) == 0, "Host crosspoint.local");
  expect(status(head("GET", "/", {{"host", "CrossPoint.Local.:80"}})) == 0, "Host name: case, trailing dot");
  expect(status(head("GET", "/", {{"host", "evil.example"}})) == 421, "foreign Host: 421 (DNS rebinding)");
  expect(status(head("GET", "/", {{"host", "192.168.1.23:8080"}})) == 421, "Host with another port: 421");
  expect(status(head("GET", "/", {{"host", "192.168.1.230"}})) == 421, "Host: another address");
  expect(status(head("GET", "/", {})) == 421, "no Host: 421");
  expect(status(head("GET", "/", {{"host", "192.168.1.23"}, {"host", "evil.example"}})) == 421, "two Hosts: 421");
  expect(r::hostAllowed("192.168.1.23:81", kAddr, 81) && !r::hostAllowed("192.168.1.23:80", kAddr, 81),
         "the WebSocket port");

  // --- Origin --------------------------------------------------------------------------
  auto withOrigin = [&](const char* method, const char* origin) {
    auto h = host;
    h.emplace_back("origin", origin);
    return status(head(method, "/upload", h));
  };
  expect(withOrigin("POST", "http://192.168.1.23") == 0, "POST from the page itself");
  expect(withOrigin("POST", "http://crosspoint.local") == 0, "POST from crosspoint.local");
  expect(withOrigin("POST", "http://evil.example") == 403, "POST with a foreign Origin: 403");
  expect(withOrigin("POST", "null") == 403, "POST with Origin null: 403");
  expect(withOrigin("POST", "https://192.168.1.23") == 403, "POST with an https Origin: 403");
  expect(withOrigin("POST", "http://192.168.1.23:81") == 403, "POST from another port: 403");
  expect(status(head("POST", "/upload", {{"host", "192.168.1.23"}, {"sec-fetch-site", "cross-site"}})) == 403,
         "Sec-Fetch-Site cross-site: 403");
  expect(status(head("POST", "/upload", host)) == 0, "POST without Origin (curl, scripts)");
  {
    auto h = host;
    h.emplace_back("origin", "http://evil.example");
    expect(status(head("GET", "/download", h)) == 0, "GET with a foreign Origin (no CORS header to read it)");
  }

  // --- sizes and the queue ------------------------------------------------------------------
  auto len = [&](const char* path, const std::string& cl) {
    auto h = host;
    h.emplace_back("content-length", cl);
    return status(head("POST", path, h));
  };
  expect(len("/upload", std::to_string(r::kMaxUploadBytes)) == 0, "upload of 100 MB");
  expect(len("/upload", std::to_string(r::kMaxUploadBytes + r::kMultipartSlack + 1)) == 413, "upload over the cap: 413");
  expect(len("/upload", "999999999999") == 413, "huge Content-Length: 413");
  expect(len("/api/fonts/upload", std::to_string(r::kMaxFontBytes + r::kMultipartSlack + 1)) == 413, "font over 32 MB: 413");
  expect(len("/mkdir", std::to_string(r::kMaxOtherBytes + 1)) == 413, "other request over 1 MB: 413");
  expect(len("/upload", "-1") == 400 && len("/upload", "12abc") == 400 && len("/upload", "") == 400,
         "malformed Content-Length: 400");
  {
    auto h = host;
    h.emplace_back("content-length", "10");
    h.emplace_back("content-length", "20");
    expect(status(head("POST", "/upload", h)) == 400, "two Content-Lengths: 400");
    auto c = host;
    c.emplace_back("transfer-encoding", "chunked");
    expect(status(head("POST", "/upload", c)) == 411, "chunked body: 411");
    r::Head q = head("GET", "/", host);
    q.queued = r::kMaxQueued;
    expect(status(q) == 503, "queue full: 503");
    q.queued = r::kMaxQueued - 1;
    expect(status(q) == 0, "queue below the cap");
  }

  // --- arguments ------------------------------------------------------------------------------
  expect(args(r::Route::Download, {{"path", "/Books/x.epub"}}) == 0, "download a book");
  expect(args(r::Route::Download, {{"path", "/.crosspoint/settings.json"}}) == 403, "download from a dot folder: 403");
  expect(args(r::Route::Download, {{"path", "/Books/../.crosspoint/koreader.json"}}) == 403, "download through ..: 403");
  expect(args(r::Route::Download, {{"path", "/wpa.conf"}}) == 403, "download wpa.conf: 403");
  expect(args(r::Route::Download, {{"path", "/Books/x.epub"}, {"path", "/.crosspoint/x"}}) == 400,
         "a path given twice: 400");
  expect(args(r::Route::ListFiles, {{"path", "/.crosspoint"}}) == 403, "list a dot folder: 403");
  expect(args(r::Route::ListFiles, {}) == 0, "list the top");
  expect(args(r::Route::Upload, {{"path", "/Books"}}, {"x.epub"}) == 0, "upload to /Books");
  expect(args(r::Route::Upload, {}, {"x.epub"}) == 0, "upload to the top");
  expect(args(r::Route::Upload, {{"path", "/.crosspoint"}}, {"settings.json"}) == 403, "upload into a dot folder: 403");
  expect(args(r::Route::Upload, {{"path", "/"}}, {"wpa.conf"}) == 403, "upload wpa.conf: 403");
  expect(args(r::Route::Upload, {{"path", "/"}}, {".profile"}) == 403, "upload a dot file: 403");
  expect(args(r::Route::Upload, {{"path", "/"}}, {"../x"}) == 403, "upload name with a slash: 403");
  expect(args(r::Route::Upload, {{"path", "/Books"}}, {"x.sh"}) == 403, "upload a script: 403");
  expect(args(r::Route::Mkdir, {{"path", "/"}, {"name", ".crosspoint"}}) == 403, "mkdir a dot folder: 403");
  expect(args(r::Route::Mkdir, {{"path", "/"}, {"name", "Books2"}}) == 0, "mkdir a folder");
  expect(args(r::Route::Rename, {{"path", "/Books/x.epub"}, {"name", "y.epub"}}) == 0, "rename a book");
  expect(args(r::Route::Rename, {{"path", "/Books/x.epub"}, {"name", ".x"}}) == 403, "rename to a dot name: 403");
  expect(args(r::Route::Rename, {{"path", "/x.txt"}, {"name", "wpa.conf"}}) == 403, "rename to /wpa.conf: 403");
  expect(args(r::Route::Rename, {{"path", "/x.txt"}, {"name", " .x"}}) == 403, "rename to a name it would trim: 403");
  expect(args(r::Route::Rename, {{"path", "/.crosspoint/settings.json"}, {"name", "s.json"}}) == 403,
         "rename out of a dot folder: 403");
  expect(args(r::Route::Move, {{"path", "/Books/x.epub"}, {"dest", "/Other"}}) == 0, "move a book");
  expect(args(r::Route::Move, {{"path", "/Books/x.epub"}, {"dest", "/.crosspoint"}}) == 403, "move into a dot folder: 403");
  expect(args(r::Route::Move, {{"path", "/Books/wpa.conf"}, {"dest", "/"}}) == 403, "move wpa.conf to the top: 403");
  expect(args(r::Route::Delete, {{"path", "/Books/x.epub"}}) == 0, "delete a book");
  expect(args(r::Route::Delete, {{"path", "/.crosspoint"}}) == 403, "delete a dot folder: 403");
  expect(args(r::Route::Delete, {{"paths", "[\"/Books/a.epub\",\"/Books/b.epub\"]"}}) == 0, "delete a list");
  expect(args(r::Route::Delete, {{"paths", "[\"/Books/a.epub\",\"/.crosspoint/settings.json\"]"}}) == 403,
         "a list with a dot folder: 403");
  expect(args(r::Route::Delete, {{"paths", "[\"/\\u002ecrosspoint\"]"}}) == 403, "\\u-escaped dot: 403");
  expect(args(r::Route::Delete, {{"paths", "[\"\\/.crosspoint\"]"}}) == 403, "escaped slash: 403");
  expect(args(r::Route::Delete, {{"paths", "['/.crosspoint']"}}) == 400, "single quotes (not strict JSON): 400");
  expect(args(r::Route::Delete, {{"paths", "[1]"}}) == 400, "a number: 400");
  expect(args(r::Route::Delete, {{"paths", "[\"/a\"] x"}}) == 400, "trailing garbage: 400");
  expect(args(r::Route::Delete, {{"paths", "[\"/a\\u0000b\"]"}}) == 403, "\\u0000 in a path: 403");
  {
    std::vector<std::string> out;
    expect(r::parseStringArray(" [ \"a\" , \"\\u00e9\\ud83d\\ude00\" ] ", out) && out.size() == 2 && out[0] == "a" &&
               out[1] == "\xc3\xa9\xf0\x9f\x98\x80",
           "JSON string array: escapes and surrogate pairs");
    expect(r::parseStringArray("[]", out) && out.empty(), "JSON: empty array");
    expect(!r::parseStringArray("[\"\\ud83d\"]", out), "JSON: lone surrogate refused");
  }
  expect(args(r::Route::FontUpload, {{"family", "Literata"}}, {"Literata-Regular.ttf"}) == 0, "font upload");
  expect(args(r::Route::FontUpload, {{"family", "Literata"}}, {".x.ttf"}) == 403, "font file with a dot name: 403");

  // --- WebSocket ------------------------------------------------------------------------------------
  {
    r::Head h = head("GET", "/", {{"host", "192.168.1.23:81"}}, 81);
    expect(r::checkWsHandshake(h).ok(), "WebSocket from Calibre (no Origin)");
    h.headers.emplace_back("origin", "http://192.168.1.23");
    expect(r::checkWsHandshake(h).ok(), "WebSocket from the page");
    h.headers.back().second = "http://evil.example";
    expect(r::checkWsHandshake(h).status == 403, "WebSocket from a foreign page: 403");
    r::Head w = head("GET", "/", {{"host", "evil.example:81"}}, 81);
    expect(r::checkWsHandshake(w).status == 421, "WebSocket with a foreign Host: 421");
  }
  expect(r::checkWsText("START:x.epub:1000:/Books").ok(), "START to /Books");
  expect(r::checkWsText("START:settings.json:10:/.crosspoint").status == 403, "START into a dot folder: 403");
  expect(r::checkWsText("START:wpa.conf:10:/").status == 403, "START wpa.conf: 403");
  expect(r::checkWsText("START:x.epub:10:/Books/../.crosspoint").status == 403, "START through ..: 403");
  expect(r::checkWsText("START:x.epub:104857601:/Books").status == 413, "START over 100 MB: 413");
  expect(r::checkWsText("START:x.epub:+10:/Books").ok(), "START with a + size");
  expect(r::checkWsText(std::string("START:x.epub:10:/Books\0/../.crosspoint", 37)).status == 400, "START with a NUL: 400");
  expect(r::checkWsText("hello").ok(), "other text passes");
  // The firmware takes a size of any length (digits, an optional +) and
  // reads it with String::toInt: a long one is still checked (fuzz finding).
  expect(r::checkWsText("START:settings.json:0000000000010:/.crosspoint").status == 403,
         "START with a 13-digit size into a dot folder: 403");
  expect(r::checkWsText("START:x.sh:+00000000000000000000001:/Books").status == 403, "START, long + size, a script: 403");
  expect(r::checkWsText("START:x.epub:00000000000000104857601:/Books").status == 413, "START, long size over 100 MB: 413");
  expect(r::checkWsText("START:x.epub:99999999999999999999999:/Books").status == 413, "START, size past 64 bits: 413");
  expect(r::checkWsText("START:x.epub:0000000000000000000010:/Books").ok(), "START, leading zeros, to /Books");
  expect(String("99999999999").toInt() > 0 && String("+10").toInt() == 10 && String("x").toInt() == 0,
         "String::toInt reads like Arduino's (no exception)");

  // --- framework: the cross-site guard --------------------------------------------------------------
  {
    auto fw = [](const std::string& method, std::vector<std::pair<std::string, std::string>> hs) {
      r::Head h;
      h.method = method;
      h.headers = std::move(hs);
      return r::checkFrameworkHead(h).status;
    };
    expect(fw("GET", {{"host", "evil.example"}, {"origin", "http://evil.example"}}) == 0,
           "framework: a read passes whatever its Host and Origin");
    expect(fw("POST", {{"host", "192.168.1.23"}}) == 0, "framework: POST with no Origin (curl, scripts)");
    expect(fw("POST", {{"host", "192.168.1.23"}, {"origin", "http://192.168.1.23"}}) == 0,
           "framework: POST from the page");
    expect(fw("POST", {{"host", "192.168.15.244:8080"}, {"origin", "http://192.168.15.244:8080"}}) == 0,
           "framework: POST from the page on another port (USBNetwork)");
    expect(fw("POST", {{"host", "CrossPoint.Local."}, {"origin", "http://crosspoint.local"}}) == 0,
           "framework: crosspoint.local, case and trailing dot ignored");
    expect(fw("POST", {{"host", "localhost:8080"}, {"origin", "http://localhost:8080"}}) == 0,
           "framework: localhost (an SSH tunnel)");
    expect(fw("POST", {{"host", "192.168.1.23"}, {"origin", "http://evil.example"}}) == 403,
           "framework: POST from a foreign page: 403");
    expect(fw("POST", {{"host", "192.168.1.23"}, {"origin", "http://192.168.1.99"}}) == 403,
           "framework: POST from another address: 403");
    expect(fw("POST", {{"host", "192.168.1.23"}, {"origin", "null"}}) == 403,
           "framework: Origin null (sandboxed frame): 403");
    expect(fw("POST", {{"host", "192.168.1.23"}, {"origin", "https://192.168.1.23"}}) == 403,
           "framework: an https Origin: 403");
    expect(fw("POST", {{"host", "192.168.1.23"}, {"origin", "http://192.168.1.23"}, {"origin", "http://evil.example"}}) ==
               403,
           "framework: two Origin headers: 403");
    expect(fw("POST", {{"host", "evil.example"}}) == 421, "framework: POST to a foreign name (DNS rebinding): 421");
    expect(fw("POST", {{"host", "evil.example"}, {"origin", "http://evil.example"}}) == 421,
           "framework: rebinding page with a matching Origin: 421");
    expect(fw("POST", {}) == 421, "framework: POST with no Host: 421");
    expect(fw("POST", {{"host", "192.168.1.23"}, {"host", "192.168.1.24"}}) == 421, "framework: two Host headers: 421");
    expect(fw("POST", {{"host", "192.168.1.256"}}) == 421, "framework: not an address: 421");
    expect(fw("POST", {{"host", "1.2.3"}}) == 421, "framework: three parts: 421");
    expect(fw("POST", {{"host", "192.168.1.23:"}}) == 421, "framework: empty port: 421");
    expect(fw("DELETE", {{"host", "192.168.1.23"}, {"sec-fetch-site", "cross-site"}}) == 403,
           "framework: Sec-Fetch-Site cross-site: 403");
    expect(fw("PUT", {{"host", "192.168.1.23"}, {"sec-fetch-site", "same-origin"}}) == 0,
           "framework: Sec-Fetch-Site same-origin passes");

    r::Head w;
    w.method = "GET";
    w.headers = {{"host", "192.168.1.23:81"}};
    expect(r::checkFrameworkWsHandshake(w).ok(), "framework: WebSocket with no Origin (Calibre)");
    w.headers.emplace_back("origin", "http://192.168.1.23");
    expect(r::checkFrameworkWsHandshake(w).ok(), "framework: WebSocket from the page (port 80)");
    w.headers.back().second = "http://evil.example";
    expect(r::checkFrameworkWsHandshake(w).status == 403, "framework: WebSocket from a foreign page: 403");
    w.headers = {{"host", "evil.example:81"}};
    expect(r::checkFrameworkWsHandshake(w).status == 421, "framework: WebSocket to a foreign name: 421");
  }

  if (failures) {
    std::printf("FAILED (%d)\n", failures);
    return 1;
  }
  std::puts("ALL PASS");
}
