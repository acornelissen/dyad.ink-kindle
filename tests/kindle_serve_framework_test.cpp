// Host test of the port's own servers (src/WebServer.cpp,
// src/WebSocketsServer.cpp) with Amazon's software running (CPK_BARE=0),
// over loopback: the cross-site guard (KindleServeRules.h
// checkFrameworkHead / checkFrameworkWsHandshake). A POST from a foreign
// page or to a foreign Host name never reaches its handler; a POST with no
// Origin or from the page does; reads pass; no reply allows cross-origin
// reads. kindle_system::bare() is read once per process, so the bare
// servers have their own test (kindle_serve_server_test.cpp).
//   g++ -std=c++17 -pthread -Itests/serve_stub -Isrc tests/kindle_serve_framework_test.cpp \
//       src/WebServer.cpp src/WebSocketsServer.cpp src/NetworkClient.cpp -o /tmp/ksf && /tmp/ksf
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#include "KindleServe.h"
#include "WebServer.h"
#include "WebSocketsServer.h"

// --- stand-in for KindleServe.cpp (bare only; never reached here) ------------------------
namespace kindle_serve {
uint32_t bindAddress() { return 0; }
bool listenerUp(Listener, std::function<void()>) { return true; }
void listenerStopping(Listener) {}
void mdnsChanged(bool, std::function<void()>) {}
void noteRequest() {}
}  // namespace kindle_serve

static int failures = 0;
static void expect(bool ok, const std::string& what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok) ++failures;
}

static int httpPort = 0;

static std::string request(int port, const std::string& raw) {
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<uint16_t>(port));
  a.sin_addr.s_addr = htonl(0x7f000001);
  if (connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
    close(fd);
    return "";
  }
  send(fd, raw.data(), raw.size(), 0);
  std::string out;
  char buf[4096];
  const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  while (std::chrono::steady_clock::now() < until) {
    pollfd p{fd, POLLIN, 0};
    if (poll(&p, 1, 50) <= 0) continue;
    const ssize_t n = recv(fd, buf, sizeof(buf), 0);
    if (n <= 0) break;
    out.append(buf, static_cast<size_t>(n));
    if (out.find("\r\n\r\n") != std::string::npos && out.compare(0, 12, "HTTP/1.1 101") == 0) break;
  }
  close(fd);
  return out;
}

static int statusOf(const std::string& r) {
  return r.compare(0, 9, "HTTP/1.1 ") == 0 ? std::atoi(r.c_str() + 9) : 0;
}

static std::string post(const std::string& host, const std::string& extra) {
  const std::string body = "path=%2F&name=New";
  return request(httpPort, "POST /mkdir HTTP/1.1\r\nHost: " + host +
                               "\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: " +
                               std::to_string(body.size()) + "\r\n" + extra + "\r\n" + body);
}

static std::string wsUpgrade(int port, const std::string& host, const std::string& origin) {
  std::string req = "GET / HTTP/1.1\r\nHost: " + host +
                    "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                    "Sec-WebSocket-Version: 13\r\n";
  if (!origin.empty()) req += "Origin: " + origin + "\r\n";
  return request(port, req + "\r\n");
}

int main() {
  httpPort = 20000 + static_cast<int>(getpid() % 20000);
  setenv("CPK_BARE", "0", 1);
  setenv("CROSSPOINT_SIM_HTTP_PORT", std::to_string(httpPort).c_str(), 1);
  unsetenv("CPK_NETWORK");

  WebServer server(80);
  WebServer* s = &server;
  std::atomic<int> made{0}, listed{0};
  server.on("/mkdir", HTTP_POST, [s, &made] {
    ++made;
    s->send(200, "text/plain", "made");
  });
  server.on("/api/files", HTTP_GET, [s, &listed] {
    ++listed;
    s->send(200, "application/json", "[]");
  });
  server.begin();
  WebSocketsServer ws(81);
  ws.onEvent([](uint8_t, WStype_t, uint8_t*, size_t) {});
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

  const std::string host = "127.0.0.1:" + std::to_string(httpPort);
  {
    const std::string r = request(httpPort, "GET /api/files?path=%2F HTTP/1.1\r\nHost: evil.example\r\n"
                                            "Origin: http://evil.example\r\n\r\n");
    expect(statusOf(r) == 200 && listed == 1, "a read passes (the guard is for state changes)");
    expect(r.find("Access-Control-Allow-Origin") == std::string::npos, "no Access-Control-Allow-Origin header");
  }
  expect(statusOf(post(host, "")) == 200 && made == 1, "POST with no Origin (curl): 200");
  expect(statusOf(post(host, "Origin: http://" + host + "\r\n")) == 200 && made == 2, "POST from the page: 200");
  expect(statusOf(post(host, "Origin: http://evil.example\r\n")) == 403 && made == 2,
         "POST from a foreign page: 403, handler not reached");
  expect(statusOf(post(host, "Sec-Fetch-Site: cross-site\r\n")) == 403 && made == 2, "Sec-Fetch-Site cross-site: 403");
  expect(statusOf(post("evil.example", "Origin: http://evil.example\r\n")) == 421 && made == 2,
         "POST to a foreign Host name (DNS rebinding): 421");

  const int wsPort = httpPort + 1;
  const std::string wsHost = "127.0.0.1:" + std::to_string(wsPort);
  expect(statusOf(wsUpgrade(wsPort, wsHost, "")) == 101, "WebSocket with no Origin (Calibre): 101");
  expect(statusOf(wsUpgrade(wsPort, wsHost, "http://" + host)) == 101, "WebSocket from the page: 101");
  expect(statusOf(wsUpgrade(wsPort, wsHost, "http://evil.example")) == 403, "WebSocket from a foreign page: 403");
  expect(statusOf(wsUpgrade(wsPort, "evil.example:" + std::to_string(wsPort), "")) == 421,
         "WebSocket to a foreign Host name: 421");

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
