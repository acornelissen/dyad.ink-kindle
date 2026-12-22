#pragma once
// Shared by the fuzz harnesses (tests/fuzz/README.md): a stand-in for
// KindleServe.cpp, a socketpair peer that feeds the fuzz input to a server
// and drains its answers, and the firmware's view of a path (what
// CrossPointWebServer.cpp opens after normalizeWebPath), against which the
// bare system's rules are checked.
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include <FsHelpers.h>  // the firmware's normalisePath and isSafePathComponent

#include "KindleServe.h"
#include "KindleServeRules.h"
#include "WString.h"

// --- stand-in for KindleServe.cpp ---------------------------------------------------
namespace kindle_serve {
uint32_t bindAddress() { return 0x7f000001; }
bool listenerUp(Listener, std::function<void()>) { return true; }
void listenerStopping(Listener) {}
void mdnsChanged(bool, std::function<void()>) {}
void noteRequest() {}
}  // namespace kindle_serve

namespace fuzz {

// A broken property: print it and abort, so libFuzzer keeps the input.
[[noreturn]] inline void fail(const char* what, const std::string& detail) {
  std::fprintf(stderr, "PROPERTY FAILED: %s: ", what);
  for (const char c : detail) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20 || u >= 0x7f)
      std::fprintf(stderr, "\\x%02x", u);
    else
      std::fputc(c, stderr);
  }
  std::fputc('\n', stderr);
  std::abort();
}

// The client end of a socketpair, driven by its own thread: writes the
// input, then shuts down its write side (the server reads EOF), and reads
// whatever the server answers until the server closes its end. The server
// end stays blocking, as an accepted socket is. finish() returns only once
// the server closed its end, so a leaked descriptor shows as a timeout.
class Peer {
 public:
  Peer(const uint8_t* data, size_t size) : input_(data, data + size) {
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) fail("socketpair", "");
    server_ = sv[0];
    peer_ = sv[1];
    fcntl(peer_, F_SETFL, O_NONBLOCK);
    thread_ = std::thread([this] { run(); });
  }
  ~Peer() { finish(); }
  int serverFd() const { return server_; }
  void finish() {
    if (thread_.joinable()) thread_.join();
    if (peer_ >= 0) close(peer_);
    peer_ = -1;
  }
  const std::string& received() const { return received_; }

 private:
  void run() {
    size_t sent = 0;
    bool writing = !input_.empty();
    if (!writing) shutdown(peer_, SHUT_WR);
    char buf[16384];
    while (true) {
      pollfd p{peer_, static_cast<short>(POLLIN | (writing ? POLLOUT : 0)), 0};
      if (poll(&p, 1, -1) < 0) {
        if (errno == EINTR) continue;
        return;
      }
      if (p.revents & (POLLIN | POLLHUP | POLLERR)) {
        const ssize_t n = recv(peer_, buf, sizeof(buf), 0);
        if (n == 0) return;  // the server closed its end
        if (n > 0) {
          if (received_.size() < (1u << 20)) received_.append(buf, static_cast<size_t>(n));
        } else if (errno != EAGAIN && errno != EINTR) {
          return;  // reset: the server closed with input unread
        }
      }
      if (writing && (p.revents & POLLOUT)) {
        const ssize_t n = send(peer_, input_.data() + sent, input_.size() - sent, MSG_NOSIGNAL);
        if (n > 0) {
          sent += static_cast<size_t>(n);
        } else if (errno != EAGAIN && errno != EINTR) {
          writing = false;  // the server closed its end
        }
        if (sent == input_.size()) {
          shutdown(peer_, SHUT_WR);
          writing = false;
        }
      }
    }
  }

  std::vector<uint8_t> input_;
  std::string received_;
  int server_ = -1;
  int peer_ = -1;
  std::thread thread_;
};

// CrossPointWebServer.cpp normalizeWebPath (firmware 2.1.0rc), on the
// firmware's own FsHelpers::normalisePath. The firmware passes c_str(), so a
// NUL ends the path there.
inline std::string normalizeWebPath(const std::string& input) {
  const std::string in = input.c_str();
  if (in.empty() || in == "/") return "/";
  std::string out = FsHelpers::normalisePath(in.c_str());
  if (out.empty()) return "/";
  if (out[0] != '/') out = "/" + out;
  if (out.size() > 1 && out.back() == '/') out.pop_back();
  return out;
}

// The property every path the rules let through must have, in the
// firmware's view: no segment starting with '.' (hidden, ".", ".."), no
// control characters, and normalisation changes nothing but slashes (so
// nothing climbs out of the root or out of the folder that was checked).
inline void requireSafe(const char* what, const std::string& path) {
  const std::string cut = path.c_str();
  std::string canonical;
  size_t start = 0;
  while (start <= cut.size()) {
    size_t slash = cut.find('/', start);
    if (slash == std::string::npos) slash = cut.size();
    const std::string seg = cut.substr(start, slash - start);
    if (!seg.empty()) {
      if (seg[0] == '.') fail(what, path);
      for (const char c : seg) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7f) fail(what, path);
      }
      canonical += "/" + seg;
    }
    start = slash + 1;
  }
  if (canonical.empty()) canonical = "/";
  if (normalizeWebPath(cut) != canonical) fail(what, path);
}

// One file or folder name the firmware joins to a checked folder.
inline void requireSafeName(const char* what, const std::string& name) {
  const std::string cut = name.c_str();
  if (cut.empty() || cut.find('/') != std::string::npos || cut.find('\\') != std::string::npos) fail(what, name);
  requireSafe(what, "/" + cut);
}

// The firmware's reading of a WebSocket text frame
// (CrossPointWebServer::onWebSocketEvent): true for an upload START it
// would act on, with the name, the size as the port's String::toInt reads
// it, and the folder after normalizeWebPath.
inline bool firmwareStart(const uint8_t* payload, std::string& name, long& size, std::string& folder) {
  const String msg = String(reinterpret_cast<const char*>(payload));
  if (!msg.startsWith("START:")) return false;
  const int firstColon = msg.indexOf(':', 6);
  const int secondColon = msg.indexOf(':', firstColon + 1);
  if (!(firstColon > 0 && secondColon > 0)) return false;
  const String fileName = msg.substring(6, firstColon);
  if (!FsHelpers::isSafePathComponent(fileName)) return false;
  const String sizeToken = msg.substring(firstColon + 1, secondColon);
  bool sizeValid = sizeToken.length() > 0;
  const int digitStart = (sizeValid && sizeToken[0] == '+') ? 1 : 0;
  if (digitStart > 0 && sizeToken.length() < 2) sizeValid = false;
  for (int i = digitStart; i < static_cast<int>(sizeToken.length()) && sizeValid; i++) {
    if (!isdigit(static_cast<unsigned char>(sizeToken[i]))) sizeValid = false;
  }
  if (!sizeValid) return false;
  size = sizeToken.toInt();
  name = fileName.c_str();
  folder = normalizeWebPath(msg.substring(secondColon + 1).c_str());
  return true;
}

}  // namespace fuzz
