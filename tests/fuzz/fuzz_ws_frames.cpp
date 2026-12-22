// libFuzzer harness: one WebSocket connection through the port's own server
// (src/WebSocketsServer.cpp): serveClient() reads the upgrade request off a
// socketpair (Host and Origin rules on a bare system), answers it, then
// reads frames (masking, 7/16/64-bit lengths, the 1 MB cap, text, binary,
// ping, close, unknown opcodes) until the client closes; loop() then hands
// the events to a callback that reads them as the firmware does.
//
// Input: byte 0 picks the mode (bare system: 3 in 4) and, with bit 2 set,
// puts a valid upgrade request before the rest, so the fuzzer spends its
// time on frames; the rest is the byte stream the client sends.
//
// Properties (abort = finding): on a bare system, every upload START the
// firmware would act on names a safe file in a safe folder and at most
// 100 MB (fuzz::firmwareStart, the firmware's own parsing, including the
// port's String::toInt); events carry their whole payload; the connection is
// closed (else timeout).
#include "fuzz_common.h"

#include "WebSocketsServer.cpp"  // its frame reader lives in an anonymous namespace

struct WebSocketsServerFuzz {
  static void configure(WebSocketsServer& s, bool bare) {
    s.impl_->bare = bare;
    s.impl_->bareAddr = 0x7f000001;  // Host: 127.0.0.1:81 or crosspoint.local:81
    s.impl_->port = 81;
    s.impl_->active = true;
  }
  static void serveClient(WebSocketsServer& s, int fd) { s.serveClient(fd); }
  static size_t clients(WebSocketsServer& s) { return s.impl_->clientFds().size(); }
};

namespace {
WebSocketsServer* server = nullptr;
bool bare = false;

void onEvent(uint8_t, WStype_t type, uint8_t* payload, size_t length) {
  if (type != WStype_TEXT && type != WStype_BIN) return;
  if (length && !payload) fuzz::fail("event without its payload", "");
  volatile uint8_t sum = 0;
  for (size_t i = 0; i < length; ++i) sum += payload[i];
  if (type != WStype_TEXT) return;
  if (payload[length] != 0) fuzz::fail("text payload not terminated", "");
  std::string name, folder;
  long size = 0;
  if (!fuzz::firmwareStart(payload, name, size, folder) || !bare) return;
  const std::string msg(reinterpret_cast<const char*>(payload));
  fuzz::requireSafeName("START name", name);
  fuzz::requireSafe("START folder", folder);
  fuzz::requireSafe("START file", folder + "/" + name);
  if (size < 0 || static_cast<unsigned long>(size) > kindle_serve_rules::kMaxUploadBytes)
    fuzz::fail("START over the upload cap", msg);
}
}  // namespace

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  unsetenv("CROSSPOINT_SIM_HTTP_PORT");  // the page's port is 80
  server = new WebSocketsServer(81);
  server->onEvent(onEvent);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1 || size > (1u << 20)) return 0;
  bare = (data[0] & 3) != 0;
  std::string stream;
  if (data[0] & 4)
    stream = "GET / HTTP/1.1\r\nHost: 127.0.0.1:81\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
             "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
  stream.append(reinterpret_cast<const char*>(data + 1), size - 1);
  WebSocketsServerFuzz::configure(*server, bare);
  fuzz::Peer peer(reinterpret_cast<const uint8_t*>(stream.data()), stream.size());
  setSocketTimeouts(peer.serverFd());
  WebSocketsServerFuzz::serveClient(*server, peer.serverFd());
  peer.finish();
  server->loop();
  if (WebSocketsServerFuzz::clients(*server) != 0) fuzz::fail("client slot not freed", "");
  return 0;
}
