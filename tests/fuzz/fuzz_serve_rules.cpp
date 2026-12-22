// libFuzzer harness: the bare system's request rules (src/KindleServeRules.h)
// against the firmware's own reading of the same input. Byte 0 picks the
// check, the rest is its text:
//   0  a raw (percent-encoded) path: decoded as the server decodes it
//      (WebServer.cpp urlDecodeStd), then pathAllowed
//   1  a delete list: parseStringArray, and the firmware's ArduinoJson
//   2  a WebSocket text frame: checkWsText, and the firmware's START parsing
//   3  a request head: "METHOD path" then "name: value" lines -> checkHead
//   4  arguments: route number, then "key=value" lines, "@name" = an upload
//      file name -> checkArgs, then what each handler would open
//   5  Host and Origin values -> hostAllowed, sameOrigin
//
// The property (abort = finding): whatever the rules allow, the firmware's
// view of it (fuzz::requireSafe: after normalizeWebPath, no segment starting
// with '.', no "..", no control characters, nothing climbing out of the
// root or of the checked folder) holds.
#include "fuzz_common.h"

#include <ArduinoJson.h>  // after WString.h (fuzz_common.h): String support as in the firmware

#include "WebServer.cpp"  // urlDecodeStd, as the server decodes paths

namespace r = kindle_serve_rules;

namespace {
std::vector<std::string> lines(const std::string& s) {
  std::vector<std::string> out;
  size_t start = 0;
  while (start <= s.size()) {
    size_t nl = s.find('\n', start);
    if (nl == std::string::npos) nl = s.size();
    out.push_back(s.substr(start, nl - start));
    start = nl + 1;
  }
  return out;
}

// The firmware's /delete with a paths argument: ArduinoJson, then
// p.as<String>() and normalizeWebPath for each item.
void requireDeleteListSafe(const std::string& paths) {
  JsonDocument doc;
  if (deserializeJson(doc, String(paths))) return;  // the firmware answers 400
  JsonArray list = doc.as<JsonArray>();
  if (list.isNull()) return;
  for (const auto& p : list) fuzz::requireSafe("delete item (ArduinoJson)", fuzz::normalizeWebPath(p.as<String>().s));
}

void checkPath(const std::string& raw) {
  const std::string decoded = urlDecodeStd(raw);
  if (r::pathAllowed(decoded)) fuzz::requireSafe("pathAllowed", decoded);
  if (r::pathAllowed(raw)) fuzz::requireSafe("pathAllowed (raw)", raw);
  if (r::segmentAllowed(decoded)) fuzz::requireSafeName("segmentAllowed", decoded);
}

void checkDeleteList(const std::string& text) {
  std::vector<std::string> list;
  const bool parsed = r::parseStringArray(text, list);
  const r::Verdict v = r::checkArgs(r::Route::Delete, {{"paths", text}}, {});
  if (v.ok() != parsed) {
    bool allAllowed = true;
    for (const auto& p : list) allAllowed = allAllowed && r::pathAllowed(p);
    if (!parsed || allAllowed) fuzz::fail("checkArgs(Delete) and parseStringArray disagree", text);
  }
  if (v.ok()) requireDeleteListSafe(text);
}

void checkWsText(const std::string& text) {
  const r::Verdict v = r::checkWsText(text);
  if (!v.ok()) return;
  std::string payload = text;  // as the server delivers it: NUL-terminated
  std::string name, folder;
  long size = 0;
  if (!fuzz::firmwareStart(reinterpret_cast<const uint8_t*>(payload.c_str()), name, size, folder)) return;
  fuzz::requireSafeName("START name", name);
  fuzz::requireSafe("START folder", folder);
  fuzz::requireSafe("START file", folder + "/" + name);
  if (size < 0 || static_cast<unsigned long>(size) > r::kMaxUploadBytes) fuzz::fail("START over the upload cap", text);
}

void checkHead(const std::string& text) {
  const auto ls = lines(text);
  r::Head h;
  h.addr = (192u << 24) | (168u << 16) | (1u << 8) | 23u;
  h.port = 80;
  h.pagePort = 80;
  const size_t space = ls[0].find(' ');
  h.method = ls[0].substr(0, space);
  h.path = space == std::string::npos ? "" : urlDecodeStd(ls[0].substr(space + 1));
  for (size_t i = 1; i < ls.size(); ++i) {
    const size_t colon = ls[i].find(':');
    if (colon == std::string::npos) continue;
    h.headers.emplace_back(ls[i].substr(0, colon), ls[i].substr(colon + 1));
  }
  h.queued = ls.size() % (r::kMaxQueued + 2);
  // The framework guard: a state change it allows names one Host and at
  // most one Origin, an http:// one.
  if (r::checkFrameworkHead(h).ok() && !r::readMethod(h.method)) {
    int hosts = 0, origins = 0;
    r::header(h, "host", &hosts);
    const std::string* origin = r::header(h, "origin", &origins);
    if (hosts != 1 || origins > 1 || (origin && origin->compare(0, 7, "http://") != 0))
      fuzz::fail("framework guard allowed a foreign request", text);
  }
  r::checkFrameworkWsHandshake(h);
  r::Route route = r::Route::None;
  size_t length = 0;
  const r::Verdict v = r::checkHead(h, route, length);
  if (!v.ok()) return;
  if (route == r::Route::None) fuzz::fail("allowed without a route", text);
  if (length > r::bodyLimit(route)) fuzz::fail("body over the route's limit", text);
  if (h.queued >= r::kMaxQueued) fuzz::fail("queue over its cap", text);
  int hosts = 0;
  const std::string* host = r::header(h, "host", &hosts);
  if (hosts != 1 || !r::hostAllowed(*host, h.addr, h.port)) fuzz::fail("foreign Host allowed", text);
}

void checkArgs(const std::string& text) {
  if (text.empty()) return;
  const auto route = static_cast<r::Route>(static_cast<unsigned char>(text[0]) % 13);
  std::vector<std::pair<std::string, std::string>> args;
  std::vector<std::string> files;
  for (const std::string& l : lines(text.substr(1))) {
    if (!l.empty() && l[0] == '@') {
      files.push_back(l.substr(1));
      continue;
    }
    const size_t eq = l.find('=');
    if (eq == std::string::npos) continue;
    args.emplace_back(l.substr(0, eq), l.substr(eq + 1));
  }
  if (!r::checkArgs(route, args, files).ok()) return;
  // The firmware's arg(): the first of that name ("" if none).
  auto arg = [&](const char* key, bool& has) {
    for (const auto& kv : args)
      if (kv.first == key) return (has = true), kv.second;
    return (has = false), std::string();
  };
  bool hasPath = false, hasName = false, hasDest = false, hasPaths = false;
  const std::string path = fuzz::normalizeWebPath(arg("path", hasPath));
  const std::string name = arg("name", hasName);
  const std::string dest = fuzz::normalizeWebPath(arg("dest", hasDest));
  const std::string paths = arg("paths", hasPaths);
  switch (route) {
    case r::Route::ListFiles:
    case r::Route::Download:
      fuzz::requireSafe("path", path);
      break;
    case r::Route::Upload:
      fuzz::requireSafe("upload folder", path);
      for (const auto& f : files) {
        fuzz::requireSafeName("upload name", f);
        fuzz::requireSafe("upload file", path + "/" + f);
      }
      break;
    case r::Route::Mkdir:
      fuzz::requireSafe("mkdir folder", path);
      if (hasName) fuzz::requireSafe("mkdir", path + "/" + name), fuzz::requireSafeName("mkdir name", name);
      break;
    case r::Route::Rename:
      fuzz::requireSafe("rename from", path);
      if (hasName) fuzz::requireSafe("rename to", r::parentOf(path) + "/" + name), fuzz::requireSafeName("rename name", name);
      break;
    case r::Route::Move:
      fuzz::requireSafe("move from", path);
      if (hasDest) fuzz::requireSafe("move dest", dest), fuzz::requireSafe("move to", dest + "/" + r::baseName(path));
      break;
    case r::Route::Delete:
      if (hasPaths) requireDeleteListSafe(paths);
      else fuzz::requireSafe("delete path", path);
      break;
    case r::Route::FontUpload:
      for (const auto& f : files) fuzz::requireSafeName("font name", f);
      break;
    default:
      break;
  }
}

void checkHostOrigin(const std::string& text) {
  const uint32_t addr = (192u << 24) | (168u << 16) | (1u << 8) | 23u;
  const auto ls = lines(text);
  for (const std::string& l : ls) {
    if (r::hostAllowed(l, addr, 80)) {
      std::string host = l.substr(0, l.rfind(':'));
      if (!host.empty() && host.back() == '.') host.pop_back();
      if (host != "192.168.1.23" && strcasecmp(host.c_str(), "crosspoint.local") != 0) fuzz::fail("Host allowed", l);
    }
    if (r::sameOrigin(l, addr, 80) && l.compare(0, 7, "http://") != 0) fuzz::fail("Origin allowed", l);
  }
}
}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (size < 1 || size > 65536) return 0;
  const std::string text(reinterpret_cast<const char*>(data + 1), size - 1);
  switch (data[0] % 6) {
    case 0: checkPath(text); break;
    case 1: checkDeleteList(text); break;
    case 2: checkWsText(text); break;
    case 3: checkHead(text); break;
    case 4: checkArgs(text); break;
    default: checkHostOrigin(text); break;
  }
  return 0;
}
