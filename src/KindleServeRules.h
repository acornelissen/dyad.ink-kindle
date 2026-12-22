#pragma once
// Kindle, bare system: what the file transfer server answers while its
// screen is open (KindleServe.h). The firmware's server, as upstream, lets
// any client on the network, or any web page through the browser of someone
// on it, read and write every file (dot folders included), change settings,
// read and repoint the sync and catalogue logins, and use the plugin relay.
// On a bare system the port's servers (WebServer.cpp, WebSocketsServer.cpp)
// apply these rules before the firmware sees a request; framework mode is
// unchanged.
//
//   Routes   only the file manager and fonts: static pages and assets, /,
//            /files, /fonts, /api/status, /api/files, /api/fonts, /download,
//            /upload, /mkdir, /rename, /move, /delete, /api/fonts/upload,
//            /api/fonts/delete, and the WebSocket upload. Everything else
//            (settings, OPDS, Wi-Fi, plugins, WebDAV methods, OPTIONS)
//            is 404, or 405 for a known path with another method.
//   Host     the Wi-Fi address or crosspoint.local, with no port or the
//            server's own (421 otherwise): no DNS rebinding.
//   Origin   a request that changes something (not GET/HEAD) with an Origin
//            other than this server's, or Sec-Fetch-Site cross-site, is
//            refused (403); no Access-Control-Allow-Origin, no preflight.
//            WebSocket: the same Origin rule, an absent Origin is allowed
//            (Calibre and other programs send none; browsers always do).
//   Paths    one rule for every path a request names (pathAllowed): each
//            segment is checked like WebDAV's: no ".", "..", hidden (".")
//            names, FAT short aliases (CROSSP~1), the firmware's hidden
//            items, empty segments, backslashes, control characters, or
//            leading/trailing spaces or trailing dots (FAT drops those);
//            plus device files at the top: wpa.conf, *.log,
//            alpine-minirootfs.tar.gz, the Kindle system and app folders,
//            and *.sh anywhere. Arguments are percent-decoded once (as the
//            handlers see them) before the check; a name given twice is
//            refused.
//   Sizes    request body 100 MB (font upload 32 MB, other requests 1 MB),
//            refused by Content-Length before anything is read; no chunked
//            bodies; at most kMaxQueued requests waiting; WebSocket frames
//            1 MB; an upload START over 100 MB is refused.
//
// Pure functions, host-tested in tests/kindle_serve_rules_test.cpp.

#include <strings.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace kindle_serve_rules {

constexpr size_t kMaxUploadBytes = 100UL * 1024UL * 1024UL;  // book upload (HTTP or WebSocket)
constexpr size_t kMaxFontBytes = 32UL * 1024UL * 1024UL;     // one font file
constexpr size_t kMaxOtherBytes = 1024UL * 1024UL;           // every other request body
constexpr size_t kMultipartSlack = 64UL * 1024UL;            // multipart headers around a file
constexpr size_t kMaxQueued = 4;                             // requests read and waiting
constexpr size_t kMaxWsFrameBytes = 1024UL * 1024UL;
constexpr size_t kMaxHeaderBytes = 64UL * 1024UL;
constexpr long kHeaderDeadlineMs = 10 * 1000;  // the whole header block, per request
constexpr const char* kHostName = "crosspoint.local";

struct Verdict {
  int status = 0;  // 0 = allowed
  std::string reason;
  bool ok() const { return status == 0; }
};

inline Verdict refuse(int status, const char* reason) {
  Verdict v;
  v.status = status;
  v.reason = reason;
  return v;
}

namespace detail {

inline bool iequals(const std::string& a, const char* b) { return strcasecmp(a.c_str(), b) == 0; }

inline bool iendsWith(const std::string& s, const char* suffix) {
  const size_t n = std::char_traits<char>::length(suffix);
  return s.size() >= n && strcasecmp(s.c_str() + s.size() - n, suffix) == 0;
}

// The firmware's hidden items (lib/FsHelpers/HiddenItems.h).
inline bool hiddenItem(const std::string& seg) {
  return iequals(seg, "System Volume Information") || iequals(seg, "XTCache");
}

// A FAT 8.3 alias such as CROSSP~1 or CROSSP~1.JSO opens the long name it
// stands for, which no spelling check can map back (ProtectedPaths.h).
inline bool shortAlias(const std::string& seg) {
  const size_t tilde = seg.find('~');
  if (tilde == std::string::npos || tilde + 1 >= seg.size()) return false;
  if (seg[tilde + 1] < '0' || seg[tilde + 1] > '9') return false;
  const size_t dot = seg.find('.');
  const size_t base = dot == std::string::npos ? seg.size() : dot;
  const size_t ext = dot == std::string::npos ? 0 : seg.size() - dot - 1;
  return base <= 8 && ext <= 3;
}

// Top-level names that belong to the device, not the reader's files.
inline bool deviceTopLevel(const std::string& seg) {
  if (iequals(seg, "wpa.conf") || iequals(seg, "alpine-minirootfs.tar.gz") || iendsWith(seg, ".log")) return true;
  // Kindle system, jailbreak and app folders (also hidden in Browse Files),
  // and CrossPoint's own data folder when the storage is all of /mnt/us.
  for (const char* f : {"audible", "screenshots", "system", "voice", "extensions", "koreader", "apps",
                        "mrpackages", "mesquito", "libkh", "crosspoint"}) {
    if (iequals(seg, f)) return true;
  }
  return false;
}

}  // namespace detail

// One segment (a file or folder name) on its own.
inline bool segmentAllowed(const std::string& seg) {
  if (seg.empty()) return false;
  for (const char c : seg) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20 || u == 0x7f || c == '/' || c == '\\') return false;
  }
  if (seg[0] == '.' || seg[0] == ' ') return false;  // hidden, ".", "..", " .x"
  if (seg.back() == '.' || seg.back() == ' ') return false;  // FAT drops them: "wpa.conf." = wpa.conf
  if (detail::hiddenItem(seg) || detail::shortAlias(seg)) return false;
  if (detail::iendsWith(seg, ".sh")) return false;  // scripts: a jailbreak may run them
  return true;
}

// A path as a handler gets it (decoded once): "/" or "/a/b", a leading
// slash optional, one trailing slash allowed. Every segment must pass
// segmentAllowed, and the first must not be a device item.
inline bool pathAllowed(const std::string& path) {
  if (path.empty() || path == "/") return true;
  std::string p = path;
  if (p[0] == '/') p.erase(0, 1);
  if (!p.empty() && p.back() == '/') p.pop_back();
  if (p.empty()) return false;  // "//"
  size_t start = 0;
  bool first = true;
  while (true) {
    const size_t slash = p.find('/', start);
    const std::string seg = p.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
    if (!segmentAllowed(seg)) return false;
    if (first && detail::deviceTopLevel(seg)) return false;
    first = false;
    if (slash == std::string::npos) return true;
    start = slash + 1;
  }
}

// "<folder>/<name>" as the handlers build it.
inline std::string join(const std::string& folder, const std::string& name) {
  std::string out = folder.empty() ? "/" : folder;
  if (out.back() != '/') out += '/';
  return out + name;
}

inline std::string parentOf(const std::string& path) {
  std::string p = path;
  while (p.size() > 1 && p.back() == '/') p.pop_back();
  const size_t slash = p.rfind('/');
  return slash == std::string::npos || slash == 0 ? std::string("/") : p.substr(0, slash);
}

inline std::string baseName(const std::string& path) {
  std::string p = path;
  while (p.size() > 1 && p.back() == '/') p.pop_back();
  const size_t slash = p.rfind('/');
  return slash == std::string::npos ? p : p.substr(slash + 1);
}

// --- routes ----------------------------------------------------------------------

enum class Route {
  None,
  Static,       // pages and assets: no arguments used
  Status,       // GET /api/status
  ListFiles,    // GET /api/files?path
  Download,     // GET /download?path
  Upload,       // POST /upload?path + a file part
  Mkdir,        // POST /mkdir path, name
  Rename,       // POST /rename path, name
  Move,         // POST /move path, dest
  Delete,       // POST /delete path | paths (JSON array)
  FontList,     // GET /api/fonts
  FontUpload,   // POST /api/fonts/upload?family + a font part
  FontDelete,   // POST /api/fonts/delete {"family": ...}
};

inline bool readMethod(const std::string& m) { return m == "GET" || m == "HEAD"; }

// The route for a method and a decoded path, or a refusal (404/405).
inline Route route(const std::string& method, const std::string& path, Verdict& v) {
  static const char* const kStatic[] = {"/",
                                        "/files",
                                        "/fonts",
                                        "/js/jszip.min.js",
                                        "/js/epub-optimizer.js",
                                        "/js/plugin-host.js",
                                        "/assets/web.css",
                                        "/assets/icons.svg",
                                        "/assets/crosspoint-icon.svg"};
  struct Entry {
    const char* path;
    bool post;
    Route route;
  };
  static const Entry kRoutes[] = {
      {"/api/status", false, Route::Status},     {"/api/files", false, Route::ListFiles},
      {"/download", false, Route::Download},     {"/api/fonts", false, Route::FontList},
      {"/upload", true, Route::Upload},          {"/mkdir", true, Route::Mkdir},
      {"/rename", true, Route::Rename},          {"/move", true, Route::Move},
      {"/delete", true, Route::Delete},          {"/api/fonts/upload", true, Route::FontUpload},
      {"/api/fonts/delete", true, Route::FontDelete},
  };
  v = Verdict{};
  bool knownPath = false;
  for (const char* s : kStatic) {
    if (path != s) continue;
    if (readMethod(method)) return Route::Static;
    knownPath = true;
  }
  for (const Entry& e : kRoutes) {
    if (path != e.path) continue;
    if (e.post ? method == "POST" : readMethod(method)) return e.route;
    knownPath = true;
  }
  v = knownPath ? refuse(405, "Method Not Allowed") : refuse(404, "Not Found");
  return Route::None;
}

// The body a route may carry (Content-Length).
inline size_t bodyLimit(Route r) {
  switch (r) {
    case Route::Upload:
      return kMaxUploadBytes + kMultipartSlack;
    case Route::FontUpload:
      return kMaxFontBytes + kMultipartSlack;
    default:
      return kMaxOtherBytes;
  }
}

// --- headers -------------------------------------------------------------------------

inline std::string dotted(uint32_t addr) {
  return std::to_string(addr >> 24) + "." + std::to_string((addr >> 16) & 255) + "." +
         std::to_string((addr >> 8) & 255) + "." + std::to_string(addr & 255);
}

// "host" or "host:port": the Wi-Fi address or crosspoint.local (case and a
// trailing dot ignored), no port or the server's own.
inline bool hostAllowed(const std::string& value, uint32_t addr, int port) {
  if (value.empty() || addr == 0) return false;
  std::string host = value;
  const size_t colon = host.rfind(':');
  if (colon != std::string::npos) {
    const std::string p = host.substr(colon + 1);
    host.resize(colon);
    if (p.empty() || p.size() > 5 || p.find_first_not_of("0123456789") != std::string::npos) return false;
    if (std::atoi(p.c_str()) != port) return false;
  }
  if (!host.empty() && host.back() == '.') host.pop_back();
  return host == dotted(addr) || detail::iequals(host, kHostName);
}

// An Origin header naming this server: "http://<host>[:<port>]".
inline bool sameOrigin(const std::string& origin, uint32_t addr, int pagePort) {
  const std::string scheme = "http://";
  if (origin.compare(0, scheme.size(), scheme) != 0) return false;
  const std::string rest = origin.substr(scheme.size());
  if (rest.empty() || rest.find('/') != std::string::npos) return false;
  // The page is served from the HTTP port; "host" alone means port 80.
  if (rest.find(':') == std::string::npos) return pagePort == 80 && hostAllowed(rest, addr, 80);
  return hostAllowed(rest, addr, pagePort);
}

struct Head {
  std::string method;
  std::string path;  // decoded once
  // Lower-case names; `count` = how many times the name came (duplicates
  // of Host, Origin, Content-Length or Transfer-Encoding are refused).
  std::vector<std::pair<std::string, std::string>> headers;
  uint32_t addr = 0;     // the Wi-Fi address the server is bound to
  int port = 80;         // this server's port
  int pagePort = 80;     // the HTTP server's port (Origin of the web page)
  size_t queued = 0;     // requests already waiting
};

inline const std::string* header(const Head& h, const char* name, int* count = nullptr) {
  const std::string* found = nullptr;
  int n = 0;
  for (const auto& kv : h.headers) {
    if (kv.first == name) {
      if (!found) found = &kv.second;
      ++n;
    }
  }
  if (count) *count = n;
  return found;
}

// Content-Length: plain decimal digits; absent = 0. False if malformed.
inline bool contentLength(const std::string& v, size_t& out) {
  if (v.empty() || v.size() > 12 || v.find_first_not_of("0123456789") != std::string::npos) return false;
  out = static_cast<size_t>(std::strtoull(v.c_str(), nullptr, 10));
  return true;
}

// Everything decided by the request line and headers, before the body is
// read. `r` = the route; `length` = the body length to read.
inline Verdict checkHead(const Head& h, Route& r, size_t& length) {
  length = 0;
  Verdict v;
  int hosts = 0, origins = 0, lengths = 0, encodings = 0;
  const std::string* host = header(h, "host", &hosts);
  const std::string* origin = header(h, "origin", &origins);
  const std::string* cl = header(h, "content-length", &lengths);
  header(h, "transfer-encoding", &encodings);
  if (hosts != 1 || !hostAllowed(*host, h.addr, h.port)) return refuse(421, "Misdirected Request");
  r = route(h.method, h.path, v);
  if (!v.ok()) return v;
  if (!readMethod(h.method)) {
    if (origins > 1 || (origin && !sameOrigin(*origin, h.addr, h.pagePort))) return refuse(403, "Cross-origin request refused");
    const std::string* site = header(h, "sec-fetch-site");
    if (site && detail::iequals(*site, "cross-site")) return refuse(403, "Cross-origin request refused");
  }
  if (encodings) return refuse(411, "Length Required");
  if (lengths > 1) return refuse(400, "Bad Content-Length");
  if (cl && !contentLength(*cl, length)) return refuse(400, "Bad Content-Length");
  if (length > bodyLimit(r)) return refuse(413, "Payload Too Large");
  if (h.queued >= kMaxQueued) return refuse(503, "Busy");
  return v;
}

// --- arguments --------------------------------------------------------------------

// A JSON array of strings, strictly: ["a", "b"] with standard escapes
// (\uXXXX decoded to UTF-8, surrogate pairs joined). Anything else = false.
inline bool parseStringArray(const std::string& s, std::vector<std::string>& out) {
  out.clear();
  size_t i = 0;
  auto ws = [&] {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
  };
  auto hex4 = [&](uint32_t& cp) {
    if (i + 4 > s.size()) return false;
    cp = 0;
    for (int k = 0; k < 4; ++k) {
      const char c = s[i++];
      cp <<= 4;
      if (c >= '0' && c <= '9') cp |= static_cast<uint32_t>(c - '0');
      else if (c >= 'a' && c <= 'f') cp |= static_cast<uint32_t>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') cp |= static_cast<uint32_t>(c - 'A' + 10);
      else return false;
    }
    return true;
  };
  auto utf8 = [](std::string& o, uint32_t cp) {
    if (cp < 0x80) {
      o += static_cast<char>(cp);
    } else if (cp < 0x800) {
      o += static_cast<char>(0xc0 | (cp >> 6));
      o += static_cast<char>(0x80 | (cp & 0x3f));
    } else if (cp < 0x10000) {
      o += static_cast<char>(0xe0 | (cp >> 12));
      o += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
      o += static_cast<char>(0x80 | (cp & 0x3f));
    } else {
      o += static_cast<char>(0xf0 | (cp >> 18));
      o += static_cast<char>(0x80 | ((cp >> 12) & 0x3f));
      o += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
      o += static_cast<char>(0x80 | (cp & 0x3f));
    }
  };
  ws();
  if (i >= s.size() || s[i++] != '[') return false;
  ws();
  if (i < s.size() && s[i] == ']') {
    ++i;
    ws();
    return i == s.size();
  }
  while (true) {
    ws();
    if (i >= s.size() || s[i++] != '"') return false;
    std::string item;
    while (true) {
      if (i >= s.size()) return false;
      const char c = s[i++];
      if (c == '"') break;
      if (static_cast<unsigned char>(c) < 0x20) return false;
      if (c != '\\') {
        item += c;
        continue;
      }
      if (i >= s.size()) return false;
      const char e = s[i++];
      switch (e) {
        case '"': item += '"'; break;
        case '\\': item += '\\'; break;
        case '/': item += '/'; break;
        case 'b': item += '\b'; break;
        case 'f': item += '\f'; break;
        case 'n': item += '\n'; break;
        case 'r': item += '\r'; break;
        case 't': item += '\t'; break;
        case 'u': {
          uint32_t cp = 0;
          if (!hex4(cp)) return false;
          if (cp >= 0xd800 && cp <= 0xdbff) {
            uint32_t lo = 0;
            if (i + 2 > s.size() || s[i] != '\\' || s[i + 1] != 'u') return false;
            i += 2;
            if (!hex4(lo) || lo < 0xdc00 || lo > 0xdfff) return false;
            cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
          } else if (cp >= 0xdc00 && cp <= 0xdfff) {
            return false;
          }
          utf8(item, cp);
          break;
        }
        default:
          return false;
      }
    }
    out.push_back(item);
    ws();
    if (i >= s.size()) return false;
    const char c = s[i++];
    if (c == ']') break;
    if (c != ',') return false;
  }
  ws();
  return i == s.size();
}

// The request's arguments (query and form fields, decoded once, every
// occurrence) and the file names of its file parts. Checks every path the
// route touches, including the names it builds from them.
inline Verdict checkArgs(Route r, const std::vector<std::pair<std::string, std::string>>& args,
                         const std::vector<std::string>& uploadNames) {
  const Verdict bad = refuse(403, "Path not allowed");
  auto one = [&](const char* name, std::string& value, bool& present) {
    int n = 0;
    for (const auto& kv : args) {
      if (kv.first == name) {
        value = kv.second;
        ++n;
      }
    }
    present = n > 0;
    return n <= 1;
  };
  std::string path = "/", dest, name, paths;
  bool hasPath = false, hasDest = false, hasName = false, hasPaths = false;
  if (!one("path", path, hasPath) || !one("dest", dest, hasDest) || !one("name", name, hasName) ||
      !one("paths", paths, hasPaths))
    return refuse(400, "Repeated argument");
  if (!hasPath) path = "/";
  switch (r) {
    case Route::ListFiles:
    case Route::Download:
      return pathAllowed(path) ? Verdict{} : bad;
    case Route::Upload:
      if (!pathAllowed(path)) return bad;
      for (const std::string& f : uploadNames) {
        if (!segmentAllowed(f) || !pathAllowed(join(path, f))) return bad;
      }
      return Verdict{};
    case Route::Mkdir:
      if (!pathAllowed(path)) return bad;
      if (hasName && (!segmentAllowed(name) || !pathAllowed(join(path, name)))) return bad;
      return Verdict{};
    case Route::Rename:
      if (!pathAllowed(path)) return bad;
      // The handler trims the new name; a name it would trim is refused here.
      if (hasName && (!segmentAllowed(name) || !pathAllowed(join(parentOf(path), name)))) return bad;
      return Verdict{};
    case Route::Move:
      if (!pathAllowed(path)) return bad;
      if (hasDest && (!pathAllowed(dest) || !pathAllowed(join(dest, baseName(path))))) return bad;
      return Verdict{};
    case Route::Delete: {
      if (!pathAllowed(path)) return bad;
      if (!hasPaths) return Verdict{};
      std::vector<std::string> list;
      if (!parseStringArray(paths, list)) return refuse(400, "Invalid paths format");
      for (const std::string& p : list) {
        if (!pathAllowed(p)) return bad;
      }
      return Verdict{};
    }
    case Route::FontUpload:
      // The family and file name are checked strictly by the firmware
      // (letters, digits, - and _; .ttf/.otf/.cpfont) and written only under
      // its fonts folders; the file names here only by the common rule.
      for (const std::string& f : uploadNames) {
        if (!segmentAllowed(f)) return bad;
      }
      return Verdict{};
    default:
      return Verdict{};
  }
}

// --- WebSocket -----------------------------------------------------------------------

// The upgrade request: Host as for HTTP (the WebSocket port), Origin absent
// or this server's page.
inline Verdict checkWsHandshake(const Head& h) {
  int hosts = 0, origins = 0;
  const std::string* host = header(h, "host", &hosts);
  const std::string* origin = header(h, "origin", &origins);
  if (hosts != 1 || !hostAllowed(*host, h.addr, h.port)) return refuse(421, "Misdirected Request");
  if (origins > 1 || (origin && !sameOrigin(*origin, h.addr, h.pagePort))) return refuse(403, "Cross-origin request refused");
  return Verdict{};
}

// --- framework: the cross-site guard -------------------------------------------------
//
// With Amazon's software running the servers listen on every address (Wi-Fi,
// USBNetwork) and their own address is not known, so only this guard applies
// there. A state-changing request and every WebSocket upgrade must name this
// Kindle: Host an IPv4 address, crosspoint.local or localhost (any other
// name is a DNS-rebinding page, 421), and an Origin, when sent, "http://" and
// the same host (403); Sec-Fetch-Site cross-site is refused. Clients that
// send no Origin (curl, scripts, Calibre) keep working. Reads pass as
// before, but responses no longer allow cross-origin reads (WebServer.cpp).

namespace detail {

inline bool ipv4(const std::string& s) {
  int parts = 0;
  size_t i = 0;
  while (true) {
    size_t digits = 0;
    int value = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9' && digits < 4) {
      value = value * 10 + (s[i] - '0');
      ++i;
      ++digits;
    }
    if (digits == 0 || digits > 3 || value > 255) return false;
    ++parts;
    if (i == s.size()) return parts == 4;
    if (s[i] != '.' || parts == 4) return false;
    ++i;
  }
}

// "host[:port]" -> the host, lower case, a trailing dot dropped; false if the
// port is malformed or the host is not one this Kindle answers to.
inline bool frameworkHost(const std::string& value, std::string& host) {
  host = value;
  const size_t colon = host.rfind(':');
  if (colon != std::string::npos) {
    const std::string p = host.substr(colon + 1);
    if (p.empty() || p.size() > 5 || p.find_first_not_of("0123456789") != std::string::npos) return false;
    host.resize(colon);
  }
  if (!host.empty() && host.back() == '.') host.pop_back();
  for (char& c : host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return ipv4(host) || host == kHostName || host == "localhost";
}

inline Verdict frameworkOrigin(const Head& h, bool checkFetchSite) {
  int hosts = 0, origins = 0;
  const std::string* host = header(h, "host", &hosts);
  const std::string* origin = header(h, "origin", &origins);
  std::string hostName;
  if (hosts != 1 || !frameworkHost(*host, hostName)) return refuse(421, "Misdirected Request");
  if (origins > 1) return refuse(403, "Cross-origin request refused");
  if (origin) {
    const std::string scheme = "http://";
    std::string originName;
    if (origin->compare(0, scheme.size(), scheme) != 0 || origin->find('/', scheme.size()) != std::string::npos ||
        !frameworkHost(origin->substr(scheme.size()), originName) || originName != hostName)
      return refuse(403, "Cross-origin request refused");
  }
  if (checkFetchSite) {
    const std::string* site = header(h, "sec-fetch-site");
    if (site && iequals(*site, "cross-site")) return refuse(403, "Cross-origin request refused");
  }
  return Verdict{};
}

}  // namespace detail

inline Verdict checkFrameworkHead(const Head& h) {
  if (readMethod(h.method)) return Verdict{};
  return detail::frameworkOrigin(h, true);
}

// The WebSocket's Host carries its own port and the page's Origin the HTTP
// port, so only the host names are compared.
inline Verdict checkFrameworkWsHandshake(const Head& h) { return detail::frameworkOrigin(h, false); }

// A text frame as the firmware reads it: "START:<name>:<size>:<path>"
// (CrossPointWebServer::onWebSocketEvent). Other text passes (the firmware
// ignores it). Refused: a bad name or path, a size over the upload cap,
// any NUL (the firmware's String would stop there).
inline Verdict checkWsText(const std::string& msg) {
  if (msg.compare(0, 6, "START:") != 0) return Verdict{};
  if (msg.find('\0') != std::string::npos) return refuse(400, "Invalid START format");
  const size_t first = msg.find(':', 6);
  const size_t second = first == std::string::npos ? std::string::npos : msg.find(':', first + 1);
  if (first == std::string::npos || second == std::string::npos) return Verdict{};  // the firmware refuses it
  const std::string name = msg.substr(6, first - 6);
  std::string size = msg.substr(first + 1, second - first - 1);
  const std::string path = msg.substr(second + 1);
  // The firmware's size: an optional '+', then digits, any number of them.
  if (!size.empty() && size[0] == '+') size.erase(0, 1);
  if (size.empty() || size.find_first_not_of("0123456789") != std::string::npos)
    return Verdict{};  // the firmware refuses it
  size.erase(0, std::min(size.find_first_not_of('0'), size.size() - 1));  // leading zeros
  if (size.size() > 12 || std::strtoull(size.c_str(), nullptr, 10) > kMaxUploadBytes)
    return refuse(413, "File too large");
  if (!segmentAllowed(name) || !pathAllowed(path) || !pathAllowed(join(path, name)))
    return refuse(403, "Path not allowed");
  return Verdict{};
}

}  // namespace kindle_serve_rules
