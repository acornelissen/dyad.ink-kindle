#pragma once

#include <dirent.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "KindleNet.h"
#include "SimHttpRoutes.h"

namespace sim_http_fetch {

// Firmware HTTP timeouts. On the device each one limits a single wait (to
// connect, or for the next data), not the whole transfer. 5 s is the
// Arduino HTTPClient and ESP-IDF default.
struct Timeouts {
  unsigned long connectMs = 5000;
  unsigned long readMs = 5000;
};

struct Response {
  int statusCode = 0;
  int curlExitCode = 0;
  std::string body;
  std::map<std::string, std::string> headers;
};

inline bool startsWith(const std::string& value, const char* prefix) { return value.rfind(prefix, 0) == 0; }

inline std::string shellQuote(const std::string& value) {
  std::string out = "'";
  for (char c : value) {
    if (c == '\'')
      out += "'\\''";
    else
      out += c;
  }
  out += "'";
  return out;
}

inline int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

inline std::string urlDecode(std::string value) {
  std::string out;
  out.reserve(value.size());
  for (size_t i = 0; i < value.size(); ++i) {
    if (value[i] == '%' && i + 2 < value.size()) {
      int hi = hexValue(value[i + 1]);
      int lo = hexValue(value[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        continue;
      }
    }
    out.push_back(value[i]);
  }
  return out;
}

inline std::string basenameFromUrl(const std::string& url) {
  size_t end = url.find_first_of("?#");
  std::string path = url.substr(0, end == std::string::npos ? url.size() : end);
  size_t slash = path.find_last_of('/');
  return urlDecode(slash == std::string::npos ? path : path.substr(slash + 1));
}

inline bool readFile(const std::string& path, std::string& out) {
  FILE* file = std::fopen(path.c_str(), "rb");
  if (!file) return false;

  out.clear();
  std::array<char, 8192> buffer{};
  while (true) {
    size_t n = std::fread(buffer.data(), 1, buffer.size(), file);
    if (n > 0) out.append(buffer.data(), n);
    if (n < buffer.size()) {
      if (std::ferror(file)) {
        std::fclose(file);
        return false;
      }
      break;
    }
  }

  std::fclose(file);
  return true;
}

inline bool isDirectory(const std::string& path) {
  struct stat st{};
  return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

inline bool findFileByBasename(const std::string& dir, const std::string& name, std::string& outPath, int depth = 0) {
  if (depth > 5) return false;

  DIR* handle = opendir(dir.c_str());
  if (!handle) return false;

  while (dirent* entry = readdir(handle)) {
    std::string entryName = entry->d_name;
    if (entryName == "." || entryName == "..") continue;

    std::string path = dir;
    if (!path.empty() && path.back() != '/') path += '/';
    path += entryName;

    if (entryName == name) {
      outPath = path;
      closedir(handle);
      return true;
    }

    if (isDirectory(path) && findFileByBasename(path, name, outPath, depth + 1)) {
      closedir(handle);
      return true;
    }
  }

  closedir(handle);
  return false;
}

// Kindle: the fetch rules for untrusted catalogues (http and https only,
// no file:// outside test runs, no .curlrc, a size cap, curl's messages
// kept out of the log). On in both modes (owner's decision): under the
// Kindle framework too, a catalogue link must not copy a local file.
inline bool hardened() { return true; }

// Kindle (hardened): file:// URLs only in test runs
// (CROSSPOINT_SIM_HTTP_MOCK_ROOT set): a catalogue is untrusted and must not
// make the reader copy local files into the books folder.
inline bool fetchFromFileUrl(const std::string& url, Response& out) {
  if (!startsWith(url, "file://")) return false;
  const char* testRoot = std::getenv("CROSSPOINT_SIM_HTTP_MOCK_ROOT");
  if (hardened() && (!testRoot || !*testRoot)) return false;

  std::string path = urlDecode(url.substr(strlen("file://")));
  if (startsWith(path, "localhost/")) path = path.substr(strlen("localhost"));

  if (readFile(path, out.body)) {
    out.statusCode = 200;
  } else {
    out.body.clear();
    out.statusCode = 404;
  }
  return true;
}

inline bool fetchFromMockRoot(const std::string& url, Response& out) {
  const char* root = std::getenv("CROSSPOINT_SIM_HTTP_MOCK_ROOT");
  if (!root || root[0] == '\0') return false;

  std::string name = basenameFromUrl(url);
  if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos ||
      name.find('\\') != std::string::npos) {
    return false;
  }

  std::string path = root;
  if (!path.empty() && path.back() != '/') path += '/';
  path += name;

  if (!readFile(path, out.body)) {
    std::string nestedPath;
    if (!findFileByBasename(root, name, nestedPath) || !readFile(nestedPath, out.body)) return false;
  }

  if (!out.body.empty()) {
    out.statusCode = 200;
    return true;
  }
  return false;
}

// Kindle: the largest response kept (it is held in memory whole). A server
// that sends more fails the request instead of filling /tmp and the RAM.
constexpr long long kMaxResponseBytes = 64LL * 1024 * 1024;
constexpr size_t kMaxHeaderBytes = 256 * 1024;

// Kindle: only http and https reach curl (no file, ftp, gopher, ... from an
// untrusted catalogue or redirect).
inline bool httpOrHttps(const std::string& url) {
  std::string scheme = url.substr(0, std::min<size_t>(url.find("://"), 8));
  for (char& c : scheme) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return url.find("://") != std::string::npos && (scheme == "http" || scheme == "https");
}

// Kindle: the last failure the user can act on (a curl exit code; 0 =
// none), for the catalogue's error screen (kindleTakeFetchFailure,
// KindleFetch.cpp). Cleared when a fetch starts.
inline std::atomic<int>& lastFailure() {
  static std::atomic<int> code{0};
  return code;
}

// Kindle: the screen's words for such a failure (nullptr = none known).
inline const char* failureText(int exitCode) {
  switch (exitCode) {
    case 127:
      return "curl is not installed";
    case 77:
      return "no CA certificates: install ca-certificates";
    case 60:
      return "certificate not trusted";
    case 51:
      return "certificate does not match the server";
    case 35:
      return "secure connection failed";
    case 63:
      return "download too large";
    case 28:
      return "the server took too long";
    case 1:
      return "only http and https links work";
    default:
      return nullptr;
  }
}

// Kindle: what a failed curl run means, in words without the URL (curl's own
// messages, which name the host, go to /dev/null). TLS verification is
// never turned off: a missing CA bundle or an untrusted certificate fails.
inline void logCurlFailure(int exitCode) {
  if (failureText(exitCode)) lastFailure().store(exitCode);
  const char* what = nullptr;
  switch (exitCode) {
    case 127:
      what = "curl not found (bare system: apk add curl)";
      break;
    case 77:
      what = "TLS: no CA certificates to verify with (bare system: apk add ca-certificates)";
      break;
    case 60:
      what = "TLS: certificate not trusted, refused";
      break;
    case 35:
      what = "TLS: handshake failed";
      break;
    case 51:
      what = "TLS: certificate does not match the host, refused";
      break;
    case 63:
      what = "response too large";
      break;
    case 28:
      what = "timed out";
      break;
    case 1:
      what = "protocol refused (http and https only)";
      break;
    default:
      return;
  }
  std::fprintf(stderr, "[kindle] fetch failed: %s\n", what);
}

// Kindle: the time by which every fetch must be done (kindle_net::nowMs()
// clock; 0 = none). Set around Sync on sleep on a bare system
// (KindleKosync.cpp): curl gets --max-time with what is left, and no fetch
// starts with under a second left.
inline std::atomic<long long>& deadlineMs() {
  static std::atomic<long long> at{0};
  return at;
}

// Kindle: every fetch's overall limit. curl's other limits (connect, under
// 1 byte/s for the read timeout) let a trickling server hold the reader for
// ever. 15 min fits the 64 MB cap at about 75 KB/s.
constexpr long long kMaxFetchSec = 900;

// The --max-time for a fetch starting at `now`: the overall limit, or what
// is left before `deadline` (0 = none) if that is shorter; below 0 = too
// little left (under 1 s), so no fetch starts.
inline double maxTimeSec(long long deadline, long long now) {
  if (!deadline) return static_cast<double>(kMaxFetchSec);
  const long long left = deadline - now;
  if (left < 1000) return -1;
  return std::min(left / 1000.0, static_cast<double>(kMaxFetchSec));
}

// Kindle, bare: request headers and body go to curl in 0600 files (-H @file,
// --data-binary @file), not on its command line, which every process can
// read in /proc (sync passwords, keys and custom headers). A header with a
// line break is refused. Returns false if the files cannot be written.
inline bool privateFile(const std::string& data, std::string& path) {
  char name[] = "/tmp/crosspoint-sim-http-XXXXXX";
  const int fd = mkstemp(name);  // 0600
  if (fd < 0) return false;
  path = name;
  size_t done = 0;
  while (done < data.size()) {
    const ssize_t n = write(fd, data.data() + done, data.size() - done);
    if (n <= 0) {
      close(fd);
      unlink(name);
      path.clear();
      return false;
    }
    done += static_cast<size_t>(n);
  }
  close(fd);
  return true;
}

// Kindle, bare: the Basic-auth login ("user:password") as a curl config
// line for a 0600 file passed with -K, so it is not on curl's command line
// either. curl's config syntax: a double-quoted value in which \\ and \"
// stand for \ and ". CR, LF and NUL are refused (they would end the line or
// the value). False = refused (out is empty).
inline bool curlUserConfig(const std::string& basicAuth, std::string& out) {
  out = "user = \"";
  for (const char c : basicAuth) {
    if (c == '\r' || c == '\n' || c == '\0') {
      std::fill(out.begin(), out.end(), '\0');
      out.clear();
      return false;
    }
    if (c == '\\' || c == '"') out += '\\';
    out += c;
  }
  out += "\"\n";
  return true;
}

inline bool fetchWithCurl(const std::string& url, const char* method, const std::map<std::string, std::string>& headers,
                          const std::string& basicAuth, const char* body, Response& out, bool followRedirects = true,
                          const Timeouts& timeouts = {}) {
  const bool hard = hardened();
  lastFailure().store(0);
  if (hard && !httpOrHttps(url)) {
    out.curlExitCode = 1;  // curl's "unsupported protocol"
    logCurlFailure(1);
    return false;
  }
  // Kindle: the overall limit; a deadline (Sync on sleep) shortens it.
  const long long deadline = deadlineMs().load();
  const double maxTime = maxTimeSec(deadline, deadline ? kindle_net::nowMs() : 0);
  if (maxTime < 0) {
    out.curlExitCode = 28;  // curl's "operation timed out"
    std::fprintf(stderr, "[kindle] fetch failed: time limit reached\n");
    return false;
  }
  // Kindle, bare: headers, body and the Basic-auth login in private files
  // (see privateFile, curlUserConfig).
  const bool filesForSecrets = hard && kindle_system::bare();
  std::string headerFile, bodyFile, authFile;
  if (filesForSecrets && !basicAuth.empty()) {
    std::string config;
    const bool valid = curlUserConfig(basicAuth, config);
    const bool written = valid && privateFile(config, authFile);
    std::fill(config.begin(), config.end(), '\0');
    if (!valid) {
      out.curlExitCode = 43;  // curl's "bad function argument"
      std::fprintf(stderr, "[kindle] fetch failed: login with a line break refused\n");
      return false;
    }
    if (!written) return false;
  }
  if (filesForSecrets) {
    std::string lines;
    for (const auto& header : headers) {
      const std::string line = header.first + ": " + header.second;
      if (line.find_first_of(std::string("\r\n\0", 3)) != std::string::npos) {
        out.curlExitCode = 43;  // curl's "bad function argument"
        std::fprintf(stderr, "[kindle] fetch failed: header with a line break refused\n");
        std::fill(lines.begin(), lines.end(), '\0');
        if (!authFile.empty()) unlink(authFile.c_str());
        return false;
      }
      lines += line + "\n";
    }
    if ((!lines.empty() && !privateFile(lines, headerFile)) || (body && !privateFile(body, bodyFile))) {
      std::fill(lines.begin(), lines.end(), '\0');
      if (!headerFile.empty()) unlink(headerFile.c_str());
      if (!authFile.empty()) unlink(authFile.c_str());
      return false;
    }
    std::fill(lines.begin(), lines.end(), '\0');
  }
  auto removeFiles = [&] {
    if (!headerFile.empty()) unlink(headerFile.c_str());
    if (!bodyFile.empty()) unlink(bodyFile.c_str());
    if (!authFile.empty()) unlink(authFile.c_str());
  };
  char tmpTemplate[] = "/tmp/crosspoint-sim-http-XXXXXX";
  int fd = mkstemp(tmpTemplate);
  if (fd < 0) {
    removeFiles();
    return false;
  }
  close(fd);

  // curl has no read timeout; "under 1 byte/s for N seconds" is the closest.
  const unsigned long readSeconds = timeouts.readMs < 1000 ? 1 : (timeouts.readMs + 999) / 1000;
  char limits[96];
  snprintf(limits, sizeof(limits), "--connect-timeout %.3f --speed-limit 1 --speed-time %lu ",
           timeouts.connectMs / 1000.0, readSeconds);
  // Kindle (hardened): -q first (no .curlrc, which could turn verification
  // off), http and https only (also after redirects), a size cap. TLS is
  // verified with curl's own CA bundle in both modes and never with -k.
  std::string cmd = hard ? "curl -q -sS --proto =http,https --proto-redir =http,https -D - " : "curl -sS -D - ";
  if (hard) cmd += "--max-filesize " + std::to_string(kMaxResponseBytes) + " ";
  cmd += limits;
  {
    char maxTimeArg[48];
    snprintf(maxTimeArg, sizeof(maxTimeArg), "--max-time %.3f ", maxTime);
    cmd += maxTimeArg;
  }
  if (followRedirects) cmd += "-L ";
  cmd += "-o " + shellQuote(tmpTemplate);
  cmd += " -w '%{http_code}'";
  const std::string verb = method ? method : "GET";
  // -X HEAD would make curl wait for the body the headers announce.
  if (verb == "HEAD") {
    cmd += " --head";
  } else if (verb != "GET") {
    cmd += " -X " + shellQuote(verb);
  }
  if (filesForSecrets) {
    if (!headerFile.empty()) cmd += " -H @" + shellQuote(headerFile);
  } else {
    for (const auto& header : headers) {
      cmd += " -H " + shellQuote(header.first + ": " + header.second);
    }
  }
  if (!authFile.empty()) {
    cmd += " -K " + shellQuote(authFile);
  } else if (!basicAuth.empty()) {
    cmd += " -u " + shellQuote(basicAuth);
  }
  if (filesForSecrets && body) {
    cmd += " --data-binary @" + shellQuote(bodyFile);
  } else if (body) {
    cmd += " --data-binary " + shellQuote(body);
  }
  // Kindle (hardened): --url, so a URL can never be read as an option;
  // curl's messages (they name the host) never reach the log.
  if (hard) {
    cmd += " --url " + shellQuote(url) + " 2>/dev/null";
  } else {
    cmd += " " + shellQuote(url);
  }

  FILE* pipe = popen(cmd.c_str(), "r");
  if (!pipe) {
    unlink(tmpTemplate);
    removeFiles();
    return false;
  }

  std::string statusText;
  std::array<char, 64> statusBuffer{};
  while (fgets(statusBuffer.data(), static_cast<int>(statusBuffer.size()), pipe)) {
    if (!hard || statusText.size() < kMaxHeaderBytes) statusText += statusBuffer.data();  // Kindle: bounded
  }
  const int rc = pclose(pipe);
  removeFiles();
  if (rc >= 0 && WIFEXITED(rc)) out.curlExitCode = WEXITSTATUS(rc);
  if (hard && rc != 0 && !(rc >= 0 && WIFEXITED(rc))) out.curlExitCode = 128;  // Kindle: killed = not complete
  if (hard && out.curlExitCode != 0) logCurlFailure(out.curlExitCode);

  // Kindle (hardened): never read more than the cap into memory (an old
  // curl only checks a declared size).
  struct stat st{};
  if (hard && stat(tmpTemplate, &st) == 0 && st.st_size > kMaxResponseBytes) {
    unlink(tmpTemplate);
    logCurlFailure(63);
    out.curlExitCode = 63;
    out.statusCode = 0;
    out.body.clear();
    return false;
  }
  bool readOk = readFile(tmpTemplate, out.body);
  unlink(tmpTemplate);
  // --head writes the headers to the output file too; a HEAD response has no body.
  if (!readOk || verb == "HEAD") out.body.clear();

  size_t start = 0;
  while (start < statusText.size()) {
    const size_t end = statusText.find('\n', start);
    std::string line = statusText.substr(start, end == std::string::npos ? end : end - start);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (startsWith(line, "HTTP/")) {
      out.headers.clear();
    } else if (const size_t colon = line.find(':'); colon != std::string::npos) {
      std::string name = line.substr(0, colon);
      for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      const size_t value = line.find_first_not_of(" \t", colon + 1);
      out.headers[name] = value == std::string::npos ? "" : line.substr(value);
    } else if (!line.empty()) {
      out.statusCode = std::atoi(line.c_str());
    }
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return rc == 0 || out.statusCode > 0 || !out.body.empty();
}

inline bool fetch(const std::string& url, const char* method, const std::map<std::string, std::string>& headers,
                  const std::string& basicAuth, const char* body, Response& out, bool followRedirects = true,
                  const Timeouts& timeouts = {}) {
  out = Response{};
  const sim_http_routes::Result route =
      sim_http_routes::respond(url, method, headers, out.statusCode, out.headers, out.body);
  if (route == sim_http_routes::Result::Answered) return true;
  if (route == sim_http_routes::Result::Refused) {
    out.curlExitCode = 7;  // what curl reports when it cannot connect
    return false;
  }
  if (fetchFromMockRoot(url, out)) return true;
  if (fetchFromFileUrl(url, out)) return true;
  // Kindle: network features off (KindleNet.h): no curl, as if unreachable.
  if (!kindle_net::networkAllowed()) {
    out.curlExitCode = 7;
    return false;
  }
  return fetchWithCurl(url, method, headers, basicAuth, body, out, followRedirects, timeouts);
}

}  // namespace sim_http_fetch
