#pragma once
// Kindle, bare system: Settings > "Wi-Fi" lists, adds and forgets the saved
// Wi-Fi networks, and the reader's own network features (OPDS, sync) bring
// the link up and down, through an outside helper. CrossPoint itself never
// touches Wi-Fi or the saved networks: the helper joins one of them
// (KindleLink.h has the up/down state, WiFi.h maps the firmware onto it).
//
// The helper is a root-owned program named by CPK_WIFI_CMD (environment
// only: the launchers never take it from crosspoint.conf;
// bin/crosspoint-bare.sh defaults it to bin/wifi.sh when that file passes the
// trust check of KindleMaint.h, which is applied again before every run).
// It runs like the maintenance helper (kindle_maint::spawn: no shell, PATH
// as its whole environment, its own process group, stderr on /dev/null):
//   <cmd> list     stdin /dev/null   -> saved <ssid-hex> ... ok
//   <cmd> scan     stdin /dev/null   -> net <ssid-hex> <0..100> <open|secured> <saved|new> ... ok
//   <cmd> add      stdin "<ssid-hex>\n<passphrase-hex>\n" (empty second line = open)
//   <cmd> forget   stdin "<ssid-hex>\n"
//   <cmd> up       stdin /dev/null   -> ok (joined a saved network, has an address)
//   <cmd> down     stdin /dev/null   -> ok (the reader no longer needs the link)
//   <cmd> status   stdin /dev/null   -> link up|link down ... ok
// While the link is up, scan/add/forget may answer "error Wi-Fi is in use".
// stdout: at most kMaxLines lines of at most kMaxLineBytes bytes; the last
// is "ok" (exit 0) or "error <reason>" (exit != 0). Hex is lowercase hex of
// the raw bytes. The passphrase is only ever passed on stdin, never in argv
// or the environment.
//
// All helper output is untrusted: every field is checked, a malformed
// `saved`/`net` line is dropped, a missing or malformed last line is a plain
// "failed". Network names are attacker-controlled bytes: displayName() shows
// them only as printable text, and they are never logged.
//
// This header holds the rules and the process plumbing (host-tested in
// tests/kindle_wifi_test.cpp); KindleWifiActivity.cpp has the screen.

#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "KindleMaint.h"

namespace kindle_wifi {

constexpr size_t kMaxLines = 64;       // stdout lines kept; more = "failed"
constexpr size_t kMaxLineBytes = 128;  // per line, without its newline; longer = malformed
constexpr size_t kMaxNetworks = 30;    // scan rows kept (strongest)
constexpr size_t kMaxReason = 60;      // shown and logged reason, cut to this
constexpr size_t kMaxSsidBytes = 32;
constexpr size_t kMinPassphrase = 8;
constexpr size_t kMaxPassphrase = 63;
constexpr long kListTimeoutMs = 10 * 1000;
constexpr long kForgetTimeoutMs = 10 * 1000;
constexpr long kScanTimeoutMs = 40 * 1000;
constexpr long kAddTimeoutMs = 75 * 1000;
constexpr long kUpTimeoutMs = 75 * 1000;
constexpr long kDownTimeoutMs = 20 * 1000;
constexpr long kStatusTimeoutMs = 10 * 1000;

enum class Op { List, Scan, Add, Forget, Up, Down, Status };

inline const char* opArg(Op op) {
  switch (op) {
    case Op::List:
      return "list";
    case Op::Scan:
      return "scan";
    case Op::Add:
      return "add";
    case Op::Forget:
      return "forget";
    case Op::Up:
      return "up";
    case Op::Down:
      return "down";
    case Op::Status:
      return "status";
  }
  return "list";
}

inline long timeoutMs(Op op) {
  switch (op) {
    case Op::List:
      return kListTimeoutMs;
    case Op::Scan:
      return kScanTimeoutMs;
    case Op::Add:
      return kAddTimeoutMs;
    case Op::Forget:
      return kForgetTimeoutMs;
    case Op::Up:
      return kUpTimeoutMs;
    case Op::Down:
      return kDownTimeoutMs;
    case Op::Status:
      return kStatusTimeoutMs;
  }
  return kListTimeoutMs;
}

// --- secrets ------------------------------------------------------------------

// Overwrites every byte the string's buffer holds (also what a shorter edit
// left behind past its end), then empties it. Never reallocates.
inline void secureWipe(std::string& s) {
  s.resize(s.capacity(), '\0');
  volatile char* p = &s[0];
  for (size_t i = 0; i < s.size(); ++i) p[i] = '\0';
  s.clear();
}

// WPA passphrase: 8..63 printable ASCII characters.
inline bool passphraseOk(const std::string& pw) {
  if (pw.size() < kMinPassphrase || pw.size() > kMaxPassphrase) return false;
  for (const char c : pw) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20 || u > 0x7e) return false;
  }
  return true;
}

// --- hex ------------------------------------------------------------------------

// Appends lowercase hex of `bytes`. Reserve first: with room, no copy is
// left behind in a freed buffer.
inline void appendHex(std::string& out, const std::string& bytes) {
  static const char kDigits[] = "0123456789abcdef";
  for (const char c : bytes) {
    const unsigned char u = static_cast<unsigned char>(c);
    out += kDigits[u >> 4];
    out += kDigits[u & 15];
  }
}

inline std::string hexEncode(const std::string& bytes) {
  std::string out;
  out.reserve(bytes.size() * 2);
  appendHex(out, bytes);
  return out;
}

inline int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// A network name in hex: 2..64 hex digits, even length (1..32 bytes).
inline bool decodeSsidHex(const std::string& hex, std::string& out) {
  if (hex.size() < 2 || hex.size() > kMaxSsidBytes * 2 || hex.size() % 2 != 0) return false;
  std::string bytes;
  bytes.reserve(hex.size() / 2);
  for (size_t i = 0; i < hex.size(); i += 2) {
    const int hi = hexValue(hex[i]);
    const int lo = hexValue(hex[i + 1]);
    if (hi < 0 || lo < 0) return false;
    bytes += static_cast<char>((hi << 4) | lo);
  }
  out = bytes;
  return true;
}

// stdin for `add`: "<ssid-hex>\n<passphrase-hex>\n" (empty passphrase = open
// network). Built in one reserved buffer, so the only copy is `out`: the
// caller wipes it (start() does) and its own passphrase.
inline void buildAddInput(const std::string& ssid, const std::string& passphrase, std::string& out) {
  secureWipe(out);
  out.reserve(ssid.size() * 2 + passphrase.size() * 2 + 2);
  appendHex(out, ssid);
  out += '\n';
  appendHex(out, passphrase);
  out += '\n';
}

// stdin for `forget`: "<ssid-hex>\n".
inline void buildForgetInput(const std::string& ssid, std::string& out) {
  secureWipe(out);
  out.reserve(ssid.size() * 2 + 1);
  appendHex(out, ssid);
  out += '\n';
}

// --- showing a network name -----------------------------------------------------

namespace detail {

// Code points that are not drawn as visible text, or that change how the
// text around them is drawn: C0/C1 controls, DEL, invisible format
// characters (soft hyphen, zero-width ones, bidi marks, embeddings,
// overrides and isolates, line/paragraph separators, word joiners, BOM,
// interlinear annotation, tags), Hangul fillers, noncharacters.
inline bool hiddenCodePoint(uint32_t cp) {
  if (cp < 0x20 || (cp >= 0x7f && cp <= 0x9f)) return true;
  if (cp == 0xad || cp == 0x34f || cp == 0x61c || cp == 0x115f || cp == 0x1160 || cp == 0x17b4 ||
      cp == 0x17b5 || cp == 0x180e || cp == 0x3164 || cp == 0xfeff || cp == 0xffa0)
    return true;
  if (cp >= 0x180b && cp <= 0x180f) return true;  // Mongolian selectors and vowel separator
  if (cp >= 0x200b && cp <= 0x200f) return true;  // zero-width, LRM, RLM
  if (cp >= 0x2028 && cp <= 0x202e) return true;  // separators, embeddings, overrides
  if (cp >= 0x2060 && cp <= 0x206f) return true;  // joiners, invisible operators, isolates
  if (cp >= 0xfff0 && cp <= 0xfffb) return true;  // interlinear annotation
  if (cp >= 0xfdd0 && cp <= 0xfdef) return true;  // noncharacters
  if ((cp & 0xfffe) == 0xfffe) return true;       // U+xxFFFE, U+xxFFFF
  if (cp >= 0xe0000 && cp <= 0xe0fff) return true;  // tags, variation selectors supplement
  return false;
}

// One strict UTF-8 sequence at s[i]: no overlong forms, no surrogates, at
// most U+10FFFF. Returns its length (0 = not valid there).
inline size_t decodeUtf8(const std::string& s, size_t i, uint32_t& cp) {
  const unsigned char b0 = static_cast<unsigned char>(s[i]);
  if (b0 < 0x80) {
    cp = b0;
    return 1;
  }
  size_t len;
  uint32_t min;
  if ((b0 & 0xe0) == 0xc0) {
    len = 2;
    cp = b0 & 0x1f;
    min = 0x80;
  } else if ((b0 & 0xf0) == 0xe0) {
    len = 3;
    cp = b0 & 0x0f;
    min = 0x800;
  } else if ((b0 & 0xf8) == 0xf0) {
    len = 4;
    cp = b0 & 0x07;
    min = 0x10000;
  } else {
    return 0;
  }
  if (i + len > s.size()) return 0;
  for (size_t k = 1; k < len; ++k) {
    const unsigned char b = static_cast<unsigned char>(s[i + k]);
    if ((b & 0xc0) != 0x80) return 0;
    cp = (cp << 6) | (b & 0x3f);
  }
  if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return 0;
  return len;
}

}  // namespace detail

// A network name as text for the screen: valid UTF-8 whose code points are
// all visible stays as it is; every invalid byte and every hidden code point
// becomes '?'. A name of spaces only shows its spaces as '?', so a row is
// never blank.
inline std::string displayName(const std::string& ssid) {
  std::string out;
  bool visible = false;
  for (size_t i = 0; i < ssid.size();) {
    uint32_t cp = 0;
    const size_t len = detail::decodeUtf8(ssid, i, cp);
    if (len == 0) {
      out += '?';
      visible = true;
      ++i;
      continue;
    }
    if (detail::hiddenCodePoint(cp)) {
      out += '?';
      visible = true;
    } else {
      out.append(ssid, i, len);
      if (cp != ' ') visible = true;
    }
    i += len;
  }
  if (!visible) std::replace(out.begin(), out.end(), ' ', '?');
  return out;
}

// --- the helper's output ----------------------------------------------------------

// Splits stdout into lines as it arrives, keeping at most kMaxLines lines.
// A line longer than kMaxLineBytes is kept as "\n" (never valid). Lines past
// kMaxLines set `overflow` and are dropped, but reading goes on so the helper
// is never blocked on a full pipe.
struct LineReader {
  std::vector<std::string> lines;
  std::string partial;
  bool partialTooLong = false;
  bool overflow = false;

  void endLine() {
    if (lines.size() >= kMaxLines) {
      overflow = true;
    } else {
      lines.push_back(partialTooLong ? std::string("\n") : partial);
    }
    partial.clear();
    partialTooLong = false;
  }
  void feed(const char* data, size_t n) {
    for (size_t i = 0; i < n; ++i) {
      if (data[i] == '\n') {
        endLine();
      } else if (partial.size() >= kMaxLineBytes) {
        partialTooLong = true;
      } else if (!partialTooLong) {
        partial += data[i];
      }
    }
  }
  // End of output: a last line without its newline still counts.
  void finish() {
    if (!partial.empty() || partialTooLong) endLine();
  }
};

struct Network {
  std::string ssid;  // raw bytes, 1..32
  int signal = 0;    // 0..100
  bool secured = false;
  bool saved = false;
};

namespace detail {

inline bool printableAscii(const std::string& line) {
  for (const char c : line) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20 || u > 0x7e) return false;
  }
  return true;
}

// Fields separated by single spaces; empty fields (double, leading or
// trailing spaces) make the line invalid.
inline bool splitFields(const std::string& line, std::vector<std::string>& fields) {
  fields.clear();
  size_t start = 0;
  while (true) {
    const size_t sp = line.find(' ', start);
    const std::string f = line.substr(start, sp == std::string::npos ? std::string::npos : sp - start);
    if (f.empty()) return false;
    fields.push_back(f);
    if (sp == std::string::npos) return true;
    start = sp + 1;
  }
}

// 0..100, plain decimal, no sign or leading zero.
inline bool parseSignal(const std::string& s, int& out) {
  if (s.empty() || s.size() > 3 || (s.size() > 1 && s[0] == '0')) return false;
  int v = 0;
  for (const char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + (c - '0');
  }
  if (v > 100) return false;
  out = v;
  return true;
}

}  // namespace detail

// "saved <ssid-hex>"
inline bool parseSaved(const std::string& line, std::string& ssid) {
  if (!detail::printableAscii(line)) return false;
  std::vector<std::string> f;
  if (!detail::splitFields(line, f) || f.size() != 2 || f[0] != "saved") return false;
  return decodeSsidHex(f[1], ssid);
}

// "net <ssid-hex> <signal> <open|secured> <saved|new>"
inline bool parseNet(const std::string& line, Network& n) {
  if (!detail::printableAscii(line)) return false;
  std::vector<std::string> f;
  if (!detail::splitFields(line, f) || f.size() != 5 || f[0] != "net") return false;
  Network out;
  if (!decodeSsidHex(f[1], out.ssid) || !detail::parseSignal(f[2], out.signal)) return false;
  if (f[3] == "secured")
    out.secured = true;
  else if (f[3] != "open")
    return false;
  if (f[4] == "saved")
    out.saved = true;
  else if (f[4] != "new")
    return false;
  n = out;
  return true;
}

struct Last {
  enum class Kind { Bad, Ok, Error } kind = Kind::Bad;
  std::string reason;  // Error: printable ASCII, cut to kMaxReason
};

// The last line: exactly "ok", or "error <reason>".
inline Last parseLast(const std::string& line) {
  Last l;
  if (!detail::printableAscii(line)) return l;
  if (line == "ok") {
    l.kind = Last::Kind::Ok;
    return l;
  }
  if (line.compare(0, 6, "error ") == 0) {
    std::string reason = line.substr(6);
    if (reason.find_first_not_of(' ') == std::string::npos) return l;
    if (reason.size() > kMaxReason) reason.resize(kMaxReason);
    l.kind = Last::Kind::Error;
    l.reason = reason;
  }
  return l;
}

// Same name more than once: one entry with the strongest signal, saved if
// any says so, secured if any says so (an open twin of a secured network
// must not turn it into "no password"). Strongest first, at most kMaxNetworks.
inline std::vector<Network> mergeNetworks(const std::vector<Network>& in) {
  std::vector<Network> out;
  for (const Network& n : in) {
    auto it = std::find_if(out.begin(), out.end(), [&](const Network& o) { return o.ssid == n.ssid; });
    if (it == out.end()) {
      out.push_back(n);
      continue;
    }
    it->signal = std::max(it->signal, n.signal);
    it->secured = it->secured || n.secured;
    it->saved = it->saved || n.saved;
  }
  std::stable_sort(out.begin(), out.end(), [](const Network& a, const Network& b) { return a.signal > b.signal; });
  if (out.size() > kMaxNetworks) out.resize(kMaxNetworks);
  return out;
}

struct Result {
  bool ok = false;
  std::string reason;                // !ok: "timed out", "failed" or the helper's reason
  std::vector<std::string> saved;    // list: names (raw bytes), each once, in its order
  std::vector<Network> networks;     // scan: merged, strongest first
  bool linkUp = false;               // status: "link up"
};

// What one run means. exitStatus: -1 = could not run or killed.
inline Result judge(Op op, bool timedOut, int exitStatus, const std::vector<std::string>& lines, bool overflow) {
  Result r;
  r.reason = "failed";
  if (timedOut) {
    r.reason = "timed out";
    return r;
  }
  if (overflow || lines.empty()) return r;
  const Last last = parseLast(lines.back());
  if (last.kind == Last::Kind::Error) {
    if (exitStatus != 0) r.reason = last.reason;
    return r;
  }
  if (last.kind != Last::Kind::Ok || exitStatus != 0) return r;
  if (op == Op::Status) {
    // Exactly one "link up" or "link down" before "ok"; anything else (none,
    // two, or another line) is a plain "failed".
    if (lines.size() != 2) return r;
    if (lines[0] == "link up") {
      r.linkUp = true;
    } else if (lines[0] != "link down") {
      return r;
    }
  }
  r.ok = true;
  r.reason.clear();
  std::vector<Network> nets;
  for (size_t i = 0; i + 1 < lines.size(); ++i) {
    if (op == Op::List) {
      std::string ssid;
      if (parseSaved(lines[i], ssid) && std::find(r.saved.begin(), r.saved.end(), ssid) == r.saved.end())
        r.saved.push_back(ssid);
    } else if (op == Op::Scan) {
      Network n;
      if (parseNet(lines[i], n)) nets.push_back(n);
    }
  }
  if (op == Op::Scan) r.networks = mergeNetworks(nets);
  return r;
}

// --- the screen's list --------------------------------------------------------------

struct Row {
  enum class Kind { SavedInRange, SavedAway, New } kind = Kind::New;
  std::string ssid;
  int signal = 0;        // SavedInRange, New
  bool secured = false;  // SavedInRange, New
};

// Saved networks in range (strongest first), then saved ones not in range
// (in the helper's order), then the other networks (strongest first).
// Saved = in `list`'s answer or marked saved by `scan`.
inline std::vector<Row> buildRows(const std::vector<std::string>& saved, const std::vector<Network>& scan) {
  std::vector<Row> inRange, away, others;
  auto isSaved = [&](const std::string& ssid) { return std::find(saved.begin(), saved.end(), ssid) != saved.end(); };
  for (const Network& n : mergeNetworks(scan)) {
    Row row;
    row.ssid = n.ssid;
    row.signal = n.signal;
    row.secured = n.secured;
    if (n.saved || isSaved(n.ssid)) {
      row.kind = Row::Kind::SavedInRange;
      inRange.push_back(row);
    } else {
      others.push_back(row);
    }
  }
  for (const std::string& s : saved) {
    const bool seen = std::any_of(inRange.begin(), inRange.end(), [&](const Row& r) { return r.ssid == s; });
    if (seen) continue;
    Row row;
    row.kind = Row::Kind::SavedAway;
    row.ssid = s;
    away.push_back(row);
  }
  std::vector<Row> out = inRange;
  out.insert(out.end(), away.begin(), away.end());
  out.insert(out.end(), others.begin(), others.end());
  return out;
}

// --- running the helper ---------------------------------------------------------------

struct Run {
  pid_t pid = -1;
  int fd = -1;  // read end of its stdout
  Op op = Op::List;
  LineReader out;
  long startedMs = 0;
  bool running() const { return pid > 0; }
};

// Starts `path <op>` (check kindle_maint::commandTrusted(path) first). For
// add and forget, `input` goes to its stdin through a pipe, which is then
// closed; list and scan get /dev/null. `input` is wiped on every path out.
// The pipe write never blocks (input is far below PIPE_BUF on a fresh pipe);
// a helper that exits without reading gives EPIPE (SIGPIPE is ignored by
// the process, simulator_main.cpp), and its output is judged as usual.
// False if it could not be started.
inline bool start(const char* path, Op op, std::string& input, Run& r) {
  r = Run{};
  const bool withInput = op == Op::Add || op == Op::Forget;
  int in[2] = {-1, -1};
  if (withInput && pipe(in) != 0) {
    secureWipe(input);
    return false;
  }
  int fd = -1;
  const pid_t pid = kindle_maint::spawn(path, opArg(op), withInput ? in[0] : -1, fd);
  if (in[0] >= 0) close(in[0]);
  if (pid < 0) {
    if (in[1] >= 0) close(in[1]);
    secureWipe(input);
    return false;
  }
  bool wrote = true;
  if (withInput) {
    fcntl(in[1], F_SETFL, fcntl(in[1], F_GETFL) | O_NONBLOCK);
    size_t done = 0;
    while (done < input.size()) {
      const ssize_t n = write(in[1], input.data() + done, input.size() - done);
      if (n > 0) {
        done += static_cast<size_t>(n);
        continue;
      }
      if (n < 0 && errno == EINTR) continue;
      if (n < 0 && errno == EPIPE) break;  // it is not reading: judged by what it says
      wrote = false;  // a full pipe: should not happen; do not leave it waiting
      break;
    }
    close(in[1]);
  }
  secureWipe(input);
  if (!wrote) {
    kindle_maint::killGroup(pid);
    close(fd);
    return false;
  }
  r.pid = pid;
  r.fd = fd;
  r.op = op;
  r.startedMs = kindle_maint::nowMs();
  return true;
}

// Reads what is there without waiting.
inline void drain(Run& r) {
  if (r.fd < 0) return;
  char buf[4096];
  for (int reads = 0; reads < 64; ++reads) {  // bounded: a chatty writer cannot hold us here
    const ssize_t n = read(r.fd, buf, sizeof(buf));
    if (n > 0) {
      r.out.feed(buf, static_cast<size_t>(n));
      continue;
    }
    if (n < 0 && errno == EINTR) continue;
    if (n == 0) {  // every writer closed it
      close(r.fd);
      r.fd = -1;
    }
    return;
  }
}

// Not waiting: true once the helper has exited (exitStatus set). Its stdout
// is not waited on to close: a daemon it started may still hold it.
inline bool poll(Run& r, int& exitStatus) {
  if (!r.running()) return true;
  drain(r);
  int status = 0;
  const pid_t w = waitpid(r.pid, &status, WNOHANG);
  if (w == 0) return false;
  exitStatus = w == r.pid ? kindle_maint::statusOf(status) : -1;
  drain(r);
  r.out.finish();
  if (r.fd >= 0) close(r.fd);
  r.fd = -1;
  r.pid = -1;
  return true;
}

// Kills the helper's whole process group and reaps it.
inline void stop(Run& r) {
  if (!r.running()) return;
  kindle_maint::killGroup(r.pid);
  if (r.fd >= 0) close(r.fd);
  r.fd = -1;
  r.pid = -1;
}

// Runs one command to its end or its time limit and judges it (tests).
inline Result run(const char* path, Op op, std::string& input, long limitMs) {
  Run r;
  if (!start(path, op, input, r)) return judge(op, false, -1, {}, false);
  int exitStatus = -1;
  while (!poll(r, exitStatus)) {
    if (kindle_maint::nowMs() - r.startedMs >= limitMs) {
      stop(r);
      return judge(op, true, -1, r.out.lines, r.out.overflow);
    }
    usleep(20 * 1000);
  }
  return judge(op, false, exitStatus, r.out.lines, r.out.overflow);
}

// Defined in KindleWifiActivity.cpp. available(): bare system with a
// trusted CPK_WIFI_CMD (checked now; the row is shown only then).
// stopHelper(): kills a helper run still going (before sleep and exit).
// Main loop only.
bool available();
void stopHelper(const char* why);

}  // namespace kindle_wifi
