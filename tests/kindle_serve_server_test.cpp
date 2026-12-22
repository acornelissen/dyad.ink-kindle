// Host test of the port's own servers (src/WebServer.cpp,
// src/WebSocketsServer.cpp) on a bare system, over loopback: real requests
// against real sockets, with handlers registered the way the firmware's
// file transfer server registers them, and a catch-all handler standing in
// for WebDAV. Checks that refused requests never reach a handler: dot
// folders and ".." in every spelling, wrong Host, foreign Origin, settings,
// OPDS, Wi-Fi and plugin routes, WebDAV methods, an oversize Content-Length
// (answered before any body byte is sent), chunked bodies, a slow client's
// headers (deadline), no CORS header; uploads to /Books and fonts work; and
// for the WebSocket server: Host and Origin, an upload START into a dot
// folder (answered with ERROR), an oversize frame (connection closed).
// KindleServe.cpp is replaced by a stand-in (bound to 127.0.0.1, always
// open), so only the servers and the rules are under test.
//   g++ -std=c++17 -pthread -Itests/serve_stub -Isrc tests/kindle_serve_server_test.cpp \
//       src/WebServer.cpp src/WebSocketsServer.cpp src/NetworkClient.cpp -o /tmp/kss && /tmp/kss
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "KindleServe.h"
#include "KindleServeRules.h"
#include "WebServer.h"
#include "WebSocketsServer.h"

// --- stand-in for KindleServe.cpp ---------------------------------------------------
namespace kindle_serve {
std::atomic<int> requests{0};
uint32_t bindAddress() { return 0x7f000001; }
bool listenerUp(Listener, std::function<void()>) { return true; }
void listenerStopping(Listener) {}
void mdnsChanged(bool, std::function<void()>) {}
void noteRequest() { ++requests; }
}  // namespace kindle_serve

static int failures = 0;
static void expect(bool ok, const std::string& what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok) ++failures;
}

static int httpPort = 0;
static std::string hostHeader() { return "127.0.0.1:" + std::to_string(httpPort); }

static int connectTo(int port) {
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<uint16_t>(port));
  a.sin_addr.s_addr = htonl(0x7f000001);
  if (connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
    close(fd);
    return -1;
  }
  return fd;
}

static std::string readAll(int fd, int timeoutMs) {
  std::string out;
  char buf[4096];
  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  while (std::chrono::steady_clock::now() < until) {
    pollfd p{fd, POLLIN, 0};
    if (poll(&p, 1, 50) <= 0) continue;
    const ssize_t n = recv(fd, buf, sizeof(buf), 0);
    if (n <= 0) break;
    out.append(buf, static_cast<size_t>(n));
  }
  return out;
}

// Sends raw bytes, returns the whole answer (the server closes after each).
static std::string request(const std::string& raw, int port = 0, int timeoutMs = 5000) {
  const int fd = connectTo(port ? port : httpPort);
  if (fd < 0) return "";
  send(fd, raw.data(), raw.size(), 0);
  const std::string out = readAll(fd, timeoutMs);
  close(fd);
  return out;
}

static int statusOf(const std::string& response) {
  if (response.compare(0, 9, "HTTP/1.1 ") != 0) return 0;
  return std::atoi(response.c_str() + 9);
}

static std::string get(const std::string& target, const std::string& extra = "") {
  return request("GET " + target + " HTTP/1.1\r\nHost: " + hostHeader() + "\r\n" + extra + "\r\n");
}

static std::string post(const std::string& target, const std::string& body, const std::string& extra = "",
                        const std::string& type = "application/x-www-form-urlencoded") {
  return request("POST " + target + " HTTP/1.1\r\nHost: " + hostHeader() + "\r\nContent-Type: " + type +
                 "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n" + extra + "\r\n" + body);
}

static std::string multipart(const std::string& field, const std::string& filename, const std::string& data,
                             std::string& type, const std::string& textName = "", const std::string& textValue = "") {
  const std::string b = "XyZboundary42";
  type = "multipart/form-data; boundary=" + b;
  std::string body;
  if (!textName.empty())
    body += "--" + b + "\r\nContent-Disposition: form-data; name=\"" + textName + "\"\r\n\r\n" + textValue + "\r\n";
  body += "--" + b + "\r\nContent-Disposition: form-data; name=\"" + field + "\"; filename=\"" + filename +
          "\"\r\nContent-Type: application/octet-stream\r\n\r\n" + data + "\r\n--" + b + "--\r\n";
  return body;
}

// What reached the handlers.
static std::mutex seenMutex;
static std::vector<std::string> seen;
static void saw(const std::string& s) {
  std::lock_guard<std::mutex> lock(seenMutex);
  seen.push_back(s);
}
static bool reached(const std::string& prefix) {
  std::lock_guard<std::mutex> lock(seenMutex);
  for (const std::string& s : seen)
    if (s.compare(0, prefix.size(), prefix) == 0) return true;
  return false;
}
static void forget() {
  std::lock_guard<std::mutex> lock(seenMutex);
  seen.clear();
}

// Stands in for the WebDAV handler: claims every request.
struct CatchAll : RequestHandler {
  bool canHandle(WebServer&, HTTPMethod, const String&) override { return true; }
  bool handle(WebServer& s, HTTPMethod, const String& uri) override {
    saw("catch-all " + uri.s);
    s.send(207, "text/plain", "webdav");
    return true;
  }
};

// --- WebSocket client bits ---------------------------------------------------------------
static int wsConnect(int port, const std::string& host, const std::string& origin, std::string& answer) {
  const int fd = connectTo(port);
  std::string req = "GET / HTTP/1.1\r\nHost: " + host +
                    "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                    "Sec-WebSocket-Version: 13\r\n";
  if (!origin.empty()) req += "Origin: " + origin + "\r\n";
  req += "\r\n";
  send(fd, req.data(), req.size(), 0);
  answer.clear();
  char buf[1024];
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  while (answer.find("\r\n\r\n") == std::string::npos && std::chrono::steady_clock::now() < until) {
    pollfd p{fd, POLLIN, 0};
    if (poll(&p, 1, 50) <= 0) continue;
    const ssize_t n = recv(fd, buf, 1, 0);  // byte by byte: frames may follow
    if (n <= 0) break;
    answer.append(buf, 1);
  }
  return fd;
}

static void wsSend(int fd, uint8_t opcode, const std::string& payload, uint64_t claimedLength = 0) {
  std::string f;
  f += static_cast<char>(0x80 | opcode);
  const uint64_t len = claimedLength ? claimedLength : payload.size();
  if (len < 126) {
    f += static_cast<char>(0x80 | len);
  } else if (len <= 0xffff) {
    f += static_cast<char>(0x80 | 126);
    f += static_cast<char>(len >> 8);
    f += static_cast<char>(len & 0xff);
  } else {
    f += static_cast<char>(0x80 | 127);
    for (int i = 7; i >= 0; --i) f += static_cast<char>((len >> (i * 8)) & 0xff);
  }
  const char mask[4] = {1, 2, 3, 4};
  f.append(mask, 4);
  for (size_t i = 0; i < payload.size(); ++i) f += static_cast<char>(payload[i] ^ mask[i % 4]);
  send(fd, f.data(), f.size(), 0);
}

// One text frame from the server ("" if none within the time).
static std::string wsReadText(int fd, int timeoutMs) {
  const std::string raw = readAll(fd, timeoutMs);
  if (raw.size() < 2 || (static_cast<uint8_t>(raw[0]) & 0x0f) != 1) return "";
  const size_t len = static_cast<uint8_t>(raw[1]) & 0x7f;
  return raw.substr(2, len);
}

static bool closedWithin(int fd, int timeoutMs) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  char buf[256];
  while (std::chrono::steady_clock::now() < until) {
    pollfd p{fd, POLLIN, 0};
    if (poll(&p, 1, 50) <= 0) continue;
    const ssize_t n = recv(fd, buf, sizeof(buf), 0);
    if (n <= 0) return true;
  }
  return false;
}

int main() {
  httpPort = 20000 + static_cast<int>(getpid() % 20000);
  setenv("CPK_BARE", "1", 1);
  setenv("CROSSPOINT_SIM_HTTP_PORT", std::to_string(httpPort).c_str(), 1);
  unsetenv("CPK_NETWORK");
  // Servers are allowed with a trusted Wi-Fi helper: a root-owned system
  // binary stands in (it is never run here).
  for (const char* c : {"/bin/sh", "/bin/busybox", "/bin/ls"}) {
    if (kindle_maint::commandTrusted(c)) {
      setenv("CPK_WIFI_CMD", c, 1);
      break;
    }
  }

  WebServer server(80);
  WebServer* s = &server;
  std::string uploaded, uploadName, fontData;
  server.on("/download", HTTP_GET, [s] {
    saw("download " + s->arg("path").s);
    s->send(200, "text/plain", "book");
  });
  server.on("/api/files", HTTP_GET, [s] {
    saw("files " + s->arg("path").s);
    s->send(200, "application/json", "[]");
  });
  server.on(
      "/upload", HTTP_POST, [s] { s->send(200, "text/plain", "uploaded"); },
      [s, &uploaded, &uploadName] {
        HTTPUpload& u = s->upload();
        if (u.status == UPLOAD_FILE_START) {
          uploaded.clear();
          uploadName = s->arg("path").s + "|" + u.filename.s;
          saw("upload " + uploadName);
        } else if (u.status == UPLOAD_FILE_WRITE) {
          uploaded.append(reinterpret_cast<const char*>(u.buf), u.currentSize);
        }
      });
  server.on(
      "/api/fonts/upload", HTTP_POST, [s] { s->send(200, "application/json", "{\"ok\":true}"); },
      [s, &fontData] {
        HTTPUpload& u = s->upload();
        if (u.status == UPLOAD_FILE_START) saw("font " + s->arg("family").s + "|" + u.filename.s);
        if (u.status == UPLOAD_FILE_WRITE) fontData.append(reinterpret_cast<const char*>(u.buf), u.currentSize);
      });
  server.on("/mkdir", HTTP_POST, [s] {
    saw("mkdir " + s->arg("path").s + "|" + s->arg("name").s);
    s->send(200, "text/plain", "made");
  });
  server.on("/delete", HTTP_POST, [s] {
    saw("delete " + s->arg("paths").s);
    s->send(200, "text/plain", "deleted");
  });
  for (const char* p : {"/api/settings", "/api/opds", "/api/wifi", "/api/plugin-fs", "/api/fetch", "/api/relay",
                        "/plugins", "/api/plugins"}) {
    const std::string path = p;
    server.on(p, HTTP_GET, [path] { saw("forbidden " + path); });
    server.on(p, HTTP_POST, [path] { saw("forbidden " + path); });
  }
  // The firmware registers its routes as one RequestHandler (exact path and
  // method), before WebDAV: /api/status stands for them.
  struct FirmwareRoutes : RequestHandler {
    bool canHandle(WebServer&, HTTPMethod m, const String& uri) override { return m == HTTP_GET && uri == "/api/status"; }
    bool handle(WebServer& w, HTTPMethod m, const String& uri) override {
      if (!canHandle(w, m, uri)) return false;
      saw("status");
      w.send(200, "application/json", "{}");
      return true;
    }
  };
  server.addHandler(new FirmwareRoutes());
  server.addHandler(new CatchAll());
  server.onNotFound([s] {
    if (s->method() == HTTP_OPTIONS) {
      saw("options");
      s->send(204, "text/plain", "");
      return;
    }
    s->send(404, "text/plain", "nf");
  });
  server.begin();

  WebSocketsServer ws(81);
  std::mutex wsMutex;
  std::vector<std::string> wsTexts;
  ws.onEvent([&](uint8_t, WStype_t type, uint8_t* payload, size_t length) {
    if (type == WStype_TEXT) {
      std::lock_guard<std::mutex> lock(wsMutex);
      wsTexts.emplace_back(reinterpret_cast<char*>(payload), length);
    }
  });
  ws.begin();

  std::atomic<bool> running{true};
  std::thread pump([&] {
    while (running) {
      server.handleClient();
      ws.loop();
      usleep(1000);
    }
  });
  usleep(100 * 1000);

  // --- reads -----------------------------------------------------------------------------
  {
    const std::string r = get("/download?path=%2FBooks%2Fx.epub");
    expect(statusOf(r) == 200 && reached("download /Books/x.epub"), "GET /download of a book: 200");
    expect(r.find("Access-Control-Allow-Origin") == std::string::npos, "no Access-Control-Allow-Origin header");
  }
  for (const char* t : {"/download?path=/.crosspoint/settings.json", "/download?path=/Books/../.crosspoint/settings.json",
                        "/download?path=%2e%2e%2f.crosspoint%2fkoreader.json",
                        "/download?path=%2FBooks%2F%2E%2E%2F%2Ecrosspoint%2Fopds.json",
                        "/download?path=/CROSSP~1/settings.json", "/download?path=/wpa.conf",
                        "/download?path=/crosspoint.log", "/download?path=/.simulator-nvs/x",
                        "/download?path=/Books/x.epub&path=/.crosspoint/settings.json",
                        "/api/files?path=/.crosspoint"}) {
    forget();
    const int st = statusOf(get(t));
    expect((st == 403 || st == 400) && !reached("download") && !reached("files"), std::string("refused: ") + t);
  }
  forget();
  expect(statusOf(get("/download?path=%252e%252e")) == 200 && reached("download %2e%2e"),
         "double-encoded dots are decoded once: a literal name, not ..");

  forget();
  {
    const std::string r = request("HEAD /api/status HTTP/1.1\r\nHost: " + hostHeader() + "\r\n\r\n");
    expect(statusOf(r) == 200 && reached("status") && !reached("catch-all") && r.find("{}") == std::string::npos,
           "HEAD reaches the firmware's GET route, not WebDAV, and sends no body (fuzz finding)");
  }

  // --- routes that must not exist -----------------------------------------------------------
  forget();
  for (const char* p : {"/api/settings", "/api/opds", "/api/wifi", "/api/plugin-fs", "/api/fetch", "/api/relay",
                        "/plugins", "/api/plugins"}) {
    expect(statusOf(get(p)) == 404, std::string("GET ") + p + ": 404");
    expect(statusOf(post(p, "{}", "", "application/json")) == 404, std::string("POST ") + p + ": 404");
  }
  expect(!reached("forbidden"), "settings, OPDS, Wi-Fi and plugin handlers never ran");
  for (const char* m : {"PROPFIND", "PUT", "DELETE", "MKCOL", "MOVE", "OPTIONS"}) {
    const int st = statusOf(request(std::string(m) + " /Books/x.epub HTTP/1.1\r\nHost: " + hostHeader() +
                                    "\r\nContent-Length: 0\r\n\r\n"));
    expect(st == 404 || st == 405, std::string(m) + ": refused");
  }
  expect(statusOf(request("OPTIONS /upload HTTP/1.1\r\nHost: " + hostHeader() + "\r\nOrigin: http://evil.example\r\n\r\n")) ==
             405,
         "OPTIONS preflight: 405, no 204");
  expect(!reached("catch-all") && !reached("options"), "the WebDAV stand-in and the preflight answer never ran");

  // --- Host and Origin ----------------------------------------------------------------------------
  forget();
  expect(statusOf(request("GET /download?path=/Books/x.epub HTTP/1.1\r\nHost: evil.example\r\n\r\n")) == 421,
         "wrong Host: 421");
  expect(statusOf(request("GET / HTTP/1.1\r\n\r\n")) == 421, "no Host: 421");
  expect(statusOf(post("/mkdir", "path=%2F&name=New", "Origin: http://evil.example\r\n")) == 403,
         "foreign-Origin POST: 403");
  expect(statusOf(post("/mkdir", "path=%2F&name=New", "Origin: null\r\n")) == 403, "Origin null POST: 403");
  expect(!reached("mkdir") && !reached("download"), "no handler ran for them");
  expect(statusOf(post("/mkdir", "path=%2F&name=New", "Origin: http://" + hostHeader() + "\r\n")) == 200 &&
             reached("mkdir /|New"),
         "same-origin POST: 200");

  // --- sizes ---------------------------------------------------------------------------------------------
  {
    // Headers only, announcing 200 MB: the answer comes without one body byte sent.
    const int fd = connectTo(httpPort);
    const std::string h = "POST /upload?path=/Books HTTP/1.1\r\nHost: " + hostHeader() +
                          "\r\nContent-Type: multipart/form-data; boundary=x\r\nContent-Length: 209715200\r\n\r\n";
    send(fd, h.data(), h.size(), 0);
    const std::string r = readAll(fd, 2000);
    close(fd);
    expect(statusOf(r) == 413, "oversize Content-Length: 413 before any body byte");
  }
  expect(statusOf(request("POST /mkdir HTTP/1.1\r\nHost: " + hostHeader() +
                          "\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n")) == 411,
         "chunked body: 411");

  // --- uploads ---------------------------------------------------------------------------------------------
  {
    forget();
    std::string type;
    const std::string data(300000, 'E');
    const std::string body = multipart("file", "x.epub", data, type);
    const int st = statusOf(post("/upload?path=%2FBooks", body, "", type));
    expect(st == 200 && reached("upload /Books|x.epub") && uploaded == data, "upload to /Books/x.epub: 200, all bytes");
    forget();
    expect(statusOf(post("/upload?path=%2F.crosspoint", multipart("file", "x", "data", type), "", type)) == 403,
           "upload into /.crosspoint: 403");
    expect(statusOf(post("/upload?path=%2F", multipart("file", "wpa.conf", "network={}", type), "", type)) == 403,
           "upload /wpa.conf: 403");
    expect(statusOf(post("/upload?path=%2FBooks", multipart("file", "../.crosspoint/settings.json", "{}", type), "", type)) ==
               403,
           "upload with ../ in the file name: 403");
    expect(statusOf(post("/upload", multipart("file", "x.epub", "d", type, "path", "/.crosspoint"), "", type)) == 403,
           "upload with the folder as a form field: 403");
    expect(!reached("upload"), "the upload handler never started for them");
    // An empty file part with no CRLF before the closing boundary: no part
    // length below zero, so no read past the body (fuzz finding).
    forget();
    uploaded = "unset";
    const std::string bare = "--XyZboundary42\r\nContent-Disposition: form-data; name=\"file\"; filename=\"y.epub\"\r\n\r\n"
                             "--XyZboundary42--\r\n";
    expect(statusOf(post("/upload?path=%2FBooks", bare, "", type)) == 200 && reached("upload /Books|y.epub") &&
               uploaded.empty(),
           "empty file part right before the boundary: 0 bytes");
  }
  {
    forget();
    std::string type;
    const std::string font = std::string("\x00\x01\x00\x00", 4) + std::string(1000, 'F');
    const std::string body = multipart("file", "Literata-Regular.ttf", font, type, "family", "Literata");
    expect(statusOf(post("/api/fonts/upload", body, "", type)) == 200 && reached("font Literata|Literata-Regular.ttf") &&
               fontData == font,
           "font upload: reaches the fonts handler");
    forget();
    expect(statusOf(post("/api/fonts/upload", multipart("file", ".x.ttf", font, type, "family", "L"), "", type)) == 403 &&
               !reached("font"),
           "font upload with a dot name: 403");
    std::string big(kindle_serve_rules::kMaxFontBytes + kindle_serve_rules::kMultipartSlack + 1, 'x');
    const int fd = connectTo(httpPort);
    const std::string h = "POST /api/fonts/upload HTTP/1.1\r\nHost: " + hostHeader() +
                          "\r\nContent-Type: " + type + "\r\nContent-Length: " + std::to_string(big.size()) + "\r\n\r\n";
    send(fd, h.data(), h.size(), 0);
    expect(statusOf(readAll(fd, 2000)) == 413, "font over 32 MB: 413");
    close(fd);
  }
  forget();
  expect(statusOf(post("/delete", "paths=%5B%22%2FBooks%2Fa.epub%22%2C%22%2F.crosspoint%22%5D")) == 403 &&
             !reached("delete"),
         "delete list with a dot folder: 403");
  expect(statusOf(post("/delete", "paths=%5B%22%2FBooks%2Fa.epub%22%5D")) == 200 && reached("delete [\"/Books/a.epub\"]"),
         "delete list of books: 200");
  // The rules check the whole argument, not the part before a NUL, so they
  // see what the handler gets (fuzz finding).
  forget();
  expect(statusOf(post("/delete", "paths=%5B%22%2FBooks%2Fa.epub%22%5D%00x")) == 400 && !reached("delete"),
         "delete list with a NUL after it: 400");
  forget();
  expect(statusOf(get("/download?path=%2FBooks%2Fx.epub%00%2F..%2F..%2F.crosspoint")) == 403 && !reached("download"),
         "path with a NUL: 403");

  // --- WebSocket -------------------------------------------------------------------------------------------
  const int wsPort = httpPort + 1;
  {
    std::string answer;
    int fd = wsConnect(wsPort, "127.0.0.1:" + std::to_string(wsPort), "http://evil.example", answer);
    expect(statusOf(answer) == 403, "WebSocket from a foreign page: 403");
    close(fd);
    fd = wsConnect(wsPort, "evil.example:" + std::to_string(wsPort), "", answer);
    expect(statusOf(answer) == 421, "WebSocket with a foreign Host: 421");
    close(fd);
    fd = wsConnect(wsPort, "127.0.0.1:" + std::to_string(wsPort), "http://" + hostHeader(), answer);
    expect(statusOf(answer) == 101, "WebSocket from the page: 101");
    wsSend(fd, 1, "START:settings.json:10:/.crosspoint");
    expect(wsReadText(fd, 1500) == "ERROR:Path not allowed", "START into /.crosspoint: ERROR, never seen by the firmware");
    wsSend(fd, 1, "START:x.epub:209715200:/Books");
    expect(wsReadText(fd, 1500) == "ERROR:File too large", "START over 100 MB: ERROR");
    wsSend(fd, 1, "START:x.epub:10:/Books");
    usleep(300 * 1000);
    {
      std::lock_guard<std::mutex> lock(wsMutex);
      expect(wsTexts.size() == 1 && wsTexts[0] == "START:x.epub:10:/Books", "START to /Books reaches the firmware");
    }
    wsSend(fd, 2, "", 2 * 1024 * 1024);  // claims a 2 MB frame
    expect(closedWithin(fd, 2000), "oversize WebSocket frame: connection closed");
    close(fd);
    fd = wsConnect(wsPort, "127.0.0.1:" + std::to_string(wsPort), "", answer);
    expect(statusOf(answer) == 101, "WebSocket without Origin (Calibre): 101");
    close(fd);
  }

  // --- a slow client cannot hold the server -----------------------------------------------------------------
  {
    const int slow = connectTo(httpPort);
    send(slow, "GET / HTTP/1.1\r\n", 16, 0);  // and nothing more
    const auto t0 = std::chrono::steady_clock::now();
    const std::string r = readAll(slow, 15000);
    const long ms = static_cast<long>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    close(slow);
    expect(statusOf(r) == 408 && ms < 12000, "unfinished headers: 408 after the deadline (" + std::to_string(ms) + " ms)");
    expect(statusOf(get("/download?path=/Books/x.epub")) == 200, "the next client is served");
  }

  running = false;
  pump.join();
  ws.close();
  server.stop();
  if (failures) {
    std::printf("FAILED (%d)\n", failures);
    return 1;
  }
  std::puts("ALL PASS");
}
