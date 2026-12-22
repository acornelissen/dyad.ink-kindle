// libFuzzer harness: one whole HTTP request through the port's own server
// (src/WebServer.cpp), as the accept thread and the main loop handle it:
// readClient() reads it off a socketpair (request line, headers, the rules'
// head check, Content-Length, the body), handleClient() parses the query,
// urlencoded and multipart arguments, applies the rules' argument check and
// runs the handlers, registered as the firmware's file transfer server
// registers them. The first input byte picks the mode (bare system: 3 in 4),
// the rest is the byte stream the client sends.
//
// Bare-system properties (abort = finding): no handler outside the route
// allowlist runs; every path a handler would open passes fuzz::requireSafe;
// every uploaded byte lies inside the body; the body budget and the queue
// are empty after each request; the connection is closed (else timeout).
#include "fuzz_common.h"

#include "WebServer.cpp"  // its parsers live in an anonymous namespace

struct WebServerFuzz {
  static void configure(WebServer& s, bool bare) {
    s.impl_->bare = bare;
    s.impl_->bareAddr = 0x7f000001;  // Host: 127.0.0.1 or crosspoint.local
    s.impl_->port = 80;
  }
  static void readClient(WebServer& s, int fd) { s.readClient(fd); }
  static size_t buffered(WebServer& s) { return s.impl_->bareBuffered.load(); }
  static size_t queued(WebServer& s) {
    std::lock_guard<std::mutex> lock(s.impl_->queueMutex);
    return s.impl_->queue.size();
  }
};

namespace {
WebServer* server = nullptr;
bool bare = false;
size_t bodyBytes = 0;  // the request body's size, for the upload bounds

void requireBare(const char* what) {
  if (bare) fuzz::fail("handler outside the allowlist ran", what);
}

// The firmware's handlers: what each one would open, checked. Registered
// as the firmware registers them (CrossPointWebServer.cpp RouteHandler: one
// RequestHandler, exact path and method; then WebDAV), not with on().
struct Route {
  const char* path;
  HTTPMethod method;
  std::function<void()> handle;
  std::function<void()> upload;  // file parts, or empty
};
std::vector<Route> routes;

struct FirmwareRoutes : RequestHandler {
  const Route* find(HTTPMethod method, const String& uri) {
    for (const Route& r : routes)
      if (r.method == method && uri == r.path) return &r;
    return nullptr;
  }
  bool canHandle(WebServer&, HTTPMethod method, const String& uri) override { return find(method, uri); }
  bool canUpload(WebServer&, const String& uri) override {
    const Route* r = find(HTTP_POST, uri);
    return r && r->upload;
  }
  void upload(WebServer&, const String& uri, HTTPUpload&) override {
    const Route* r = find(HTTP_POST, uri);
    if (r && r->upload) r->upload();
  }
  bool handle(WebServer&, HTTPMethod method, const String& uri) override {
    const Route* r = find(method, uri);
    if (!r) return false;
    r->handle();
    return true;
  }
};

// Stands in for WebDAVHandler: the methods it claims, a raw body for PUT,
// no multipart uploads. Never reached on a bare system.
struct WebDav : RequestHandler {
  bool canHandle(WebServer&, HTTPMethod method, const String&) override {
    return method != HTTP_POST && method != HTTP_PATCH && method != HTTP_ANY;
  }
  bool canRaw(WebServer& w, const String&) override { return w.method() == HTTP_PUT; }
  void raw(WebServer&, const String&, HTTPRaw& r) override {
    requireBare("WebDAV raw");
    volatile uint8_t sum = 0;
    for (size_t i = 0; r.buf && i < r.currentSize; ++i) sum += r.buf[i];
  }
  bool handle(WebServer& w, HTTPMethod, const String&) override {
    requireBare("WebDAV");
    w.send(207, "text/plain", "webdav");
    return true;
  }
};

void checkUploadChunk(HTTPUpload& u) {
  if (u.status != UPLOAD_FILE_WRITE) return;
  // Every chunk lies inside the body (ASan checks the bytes too).
  if (u.currentSize > bodyBytes || u.totalSize > bodyBytes) fuzz::fail("upload past the body", "");
  volatile uint8_t sum = 0;
  for (size_t i = 0; i < u.currentSize; ++i) sum += u.buf[i];
}

void registerHandlers(WebServer& s) {
  WebServer* p = &s;
  const auto page = [p] { p->send(200, "text/plain", "page"); };
  for (const char* uri : {"/", "/files", "/fonts", "/js/jszip.min.js", "/js/epub-optimizer.js", "/js/plugin-host.js",
                          "/assets/web.css", "/assets/icons.svg", "/assets/crosspoint-icon.svg", "/api/status",
                          "/api/fonts"}) {
    routes.push_back({uri, HTTP_GET, page, {}});
  }
  routes.push_back({"/api/files", HTTP_GET, [p] {
                      if (bare) fuzz::requireSafe("files path", fuzz::normalizeWebPath(p->arg("path").s));
                      p->send(200, "application/json", "[]");
                    }, {}});
  routes.push_back({"/download", HTTP_GET, [p] {
                      if (bare) fuzz::requireSafe("download path", fuzz::normalizeWebPath(p->arg("path").s));
                      p->send(200, "text/plain", "book");
                    }, {}});
  routes.push_back({"/upload", HTTP_POST, [p] { p->send(200, "text/plain", "uploaded"); }, [p] {
                      HTTPUpload& u = p->upload();
                      if (u.status == UPLOAD_FILE_START && bare) {
                        fuzz::requireSafeName("upload name", u.filename.s);
                        fuzz::requireSafe("upload file", fuzz::normalizeWebPath(p->arg("path").s) + "/" + u.filename.s);
                      }
                      checkUploadChunk(u);
                    }});
  routes.push_back({"/api/fonts/upload", HTTP_POST, [p] { p->send(200, "application/json", "{}"); }, [p] {
                      HTTPUpload& u = p->upload();
                      if (u.status == UPLOAD_FILE_START && bare) fuzz::requireSafeName("font name", u.filename.s);
                      checkUploadChunk(u);
                    }});
  routes.push_back({"/mkdir", HTTP_POST, [p] {
                      if (bare && p->hasArg("name")) {
                        fuzz::requireSafeName("mkdir name", p->arg("name").s);
                        fuzz::requireSafe("mkdir", fuzz::normalizeWebPath(p->arg("path").s) + "/" + p->arg("name").s);
                      }
                      p->send(200, "text/plain", "made");
                    }, {}});
  routes.push_back({"/rename", HTTP_POST, [p] {
                      if (bare) {
                        const std::string from = fuzz::normalizeWebPath(p->arg("path").s);
                        fuzz::requireSafe("rename from", from);
                        if (p->hasArg("name")) {
                          fuzz::requireSafeName("rename name", p->arg("name").s);
                          fuzz::requireSafe("rename to", kindle_serve_rules::parentOf(from) + "/" + p->arg("name").s);
                        }
                      }
                      p->send(200, "text/plain", "renamed");
                    }, {}});
  routes.push_back({"/move", HTTP_POST, [p] {
                      if (bare) {
                        const std::string from = fuzz::normalizeWebPath(p->arg("path").s);
                        fuzz::requireSafe("move from", from);
                        if (p->hasArg("dest")) {
                          const std::string dest = fuzz::normalizeWebPath(p->arg("dest").s);
                          fuzz::requireSafe("move dest", dest);
                          fuzz::requireSafe("move to", dest + "/" + kindle_serve_rules::baseName(from));
                        }
                      }
                      p->send(200, "text/plain", "moved");
                    }, {}});
  routes.push_back({"/delete", HTTP_POST, [p] {
                      if (bare) {
                        if (p->hasArg("paths")) {
                          // The rules parse the list strictly (fuzz_serve_rules
                          // compares with the firmware's ArduinoJson).
                          std::vector<std::string> list;
                          if (!kindle_serve_rules::parseStringArray(p->arg("paths").s, list))
                            fuzz::fail("delete list not parsed", "");
                          for (const std::string& item : list)
                            fuzz::requireSafe("delete item", fuzz::normalizeWebPath(item));
                        } else {
                          fuzz::requireSafe("delete path", fuzz::normalizeWebPath(p->arg("path").s));
                        }
                      }
                      p->send(200, "text/plain", "deleted");
                    }, {}});
  routes.push_back({"/api/fonts/delete", HTTP_POST, [p] { p->send(200, "application/json", "{}"); }, {}});
  // Routes the bare system must never reach.
  for (const char* uri : {"/settings", "/api/settings", "/api/opds", "/api/wifi", "/api/plugins", "/api/relay",
                          "/api/fetch", "/api/plugin-fs"}) {
    routes.push_back({uri, HTTP_GET, [uri] { requireBare(uri); }, {}});
    routes.push_back({uri, HTTP_POST, [uri] { requireBare(uri); }, [uri] { requireBare(uri); }});
  }
  s.addHandler(new FirmwareRoutes());
  s.onNotFound([p] {
    requireBare("not found handler");
    p->send(404, "text/plain", "nf");
  });
  s.addHandler(new WebDav());
}
}  // namespace

extern "C" int LLVMFuzzerInitialize(int*, char***) {
  unsetenv("CROSSPOINT_SIM_HTTP_PORT");  // the page's port is 80
  server = new WebServer(80);
  registerHandlers(*server);
  return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1 || size > (1u << 20)) return 0;
  bare = (data[0] & 3) != 0;
  WebServerFuzz::configure(*server, bare);
  fuzz::Peer peer(data + 1, size - 1);
  setSocketTimeouts(peer.serverFd());
  bodyBytes = size;
  WebServerFuzz::readClient(*server, peer.serverFd());
  server->handleClient();
  peer.finish();
  if (WebServerFuzz::queued(*server) != 0) fuzz::fail("request left in the queue", "");
  if (WebServerFuzz::buffered(*server) != 0) fuzz::fail("body budget not released", "");
  return 0;
}
