#pragma once
// Kindle: time left in the chapter and the chapter edge mark (plan step 10).
// The pace rule is dyad.ink's (src/dyadink/ReadingPace.h, dyad.ink 04994b31,
// copied unchanged); the mark's place is dyad.ink's spread_status::edgeOffset
// (src/dyadink/SpreadStatus.h). This file holds the port's own rules, free of
// I/O so tests/kindle_reader_extras_test.cpp covers them; the glue is
// KindleReaderExtras.cpp.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "dyadink/ReadingPace.h"
#include "dyadink/SpreadStatus.h"

namespace kindle_reader_extras {

// The edge mark, in logical pixels: dyad.ink's 3x16 doubled, so it reads on a
// 300 ppi panel at the Kindle's zoom (about 0.6 x 3.4 mm on the PW3).
constexpr int kEdgeWidth = 6;
constexpr int kEdgeHeight = 32;

// Where the mark's top sits below the text area's top: page 1 at the top, the
// last page at the bottom, `height` the text area's height.
inline int edgeTop(const int page, const int count, const int height) {
  // edgeOffset leaves room for its own 16 px mark; leave room for ours.
  return spread_status::edgeOffset(page, count, height - (kEdgeHeight - spread_status::EDGE_HEIGHT));
}

// What the reader keeps between runs (a file in the hidden data folder).
struct Prefs {
  bool edgeMark = false;  // off by default (as dyad.ink ships it)
  reading_pace::Pace pace;
};

constexpr size_t kMaxPrefsBytes = 128;

// "edge 0|1\npace <ms per page> <samples>\n".
inline std::string format(const Prefs& p) {
  char buf[kMaxPrefsBytes];
  std::snprintf(buf, sizeof(buf), "edge %d\npace %ld %u\n", p.edgeMark ? 1 : 0,
                static_cast<long>(p.pace.msPerPage), static_cast<unsigned>(p.pace.samples));
  return buf;
}

namespace detail {
// A whole decimal number of at most 9 digits, nothing else.
inline bool number(const std::string& s, long& out) {
  if (s.empty() || s.size() > 9) return false;
  for (const char c : s) {
    if (c < '0' || c > '9') return false;
  }
  out = std::strtol(s.c_str(), nullptr, 10);
  return true;
}
}  // namespace detail

// Reads what format() wrote. A line that does not parse, an unknown line or a
// pace out of range keeps that part at its default; the file is the reader's
// own but sits on the shared storage, so nothing in it is trusted.
inline Prefs parse(const std::string& text) {
  Prefs p;
  if (text.size() > kMaxPrefsBytes) return p;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string line = text.substr(at, end - at);
    at = end + 1;
    long a = 0, b = 0;
    if (line == "edge 0" || line == "edge 1") {
      p.edgeMark = line[5] == '1';
    } else if (line.rfind("pace ", 0) == 0) {
      const std::string rest = line.substr(5);
      const size_t sp = rest.find(' ');
      if (sp == std::string::npos || !detail::number(rest.substr(0, sp), a) ||
          !detail::number(rest.substr(sp + 1), b) || b > UINT16_MAX)
        continue;
      reading_pace::Pace pace;
      pace.msPerPage = static_cast<float>(a);
      pace.samples = static_cast<uint16_t>(b);
      if (reading_pace::valid(pace)) p.pace = pace;
    }
  }
  return p;
}

// Turns the pages the reader shows into timed forward turns: the next page in
// the same chapter is a turn; the same page again (a repaint) changes nothing;
// anything else (open, jump, back, another chapter) starts timing afresh.
class PaceFollower {
 public:
  explicit PaceFollower(const reading_pace::Pace start = {}) : tracker_(start) {}

  // Returns true when the pace changed.
  bool shown(const uint32_t nowMs, const int spine, const int page) {
    lastReadMs_ = 0;
    if (spine == spine_ && page == page_) return false;
    const bool turn = spine == spine_ && page == page_ + 1;
    spine_ = spine;
    page_ = page;
    if (turn) {
      lastReadMs_ = tracker_.turned(nowMs, 1);
      return lastReadMs_ > 0;
    }
    tracker_.restart(nowMs);
    return false;
  }

  const reading_pace::Pace& pace() const { return tracker_.pace(); }
  // The reading time the last shown() counted (a timed forward turn), else 0.
  uint32_t lastReadMs() const { return lastReadMs_; }

 private:
  reading_pace::Tracker tracker_;
  int spine_ = -1;
  int page_ = -1;
  uint32_t lastReadMs_ = 0;
};

// " · 8 min" after the chapter page count, or "" while the pace is unknown.
// `page` is 0-based; the page being read counts.
inline std::string timeLeftSuffix(const reading_pace::Pace& pace, const float estimatedPages, const int page) {
  const int minutes = reading_pace::minutesLeft(pace, reading_pace::pagesLeft(estimatedPages, page));
  if (minutes < 0) return "";
  char buf[24];
  std::snprintf(buf, sizeof(buf), " \xC2\xB7 %d min", minutes < 1 ? 1 : minutes);
  return buf;
}

}  // namespace kindle_reader_extras
