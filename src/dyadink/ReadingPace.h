#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// dip-q1f.10: the reader's own pace, as time per page, from the forward turns
// within a chapter, and the time left in the chapter at that pace. A moving
// average follows a change of pace gradually; turns quicker than a skim or
// slower than a walk away are left out.
namespace reading_pace {

constexpr float MIN_MS_PER_PAGE = 3000;    // quicker is flicking through
constexpr float MAX_MS_PER_PAGE = 300000;  // slower is a break
constexpr uint16_t MIN_SAMPLES = 3;        // pages read before the pace counts
constexpr float WEIGHT = 0.2f;             // of each new page in the average

struct Pace {
  float msPerPage = 0;
  uint16_t samples = 0;  // pages timed
  bool known() const { return samples >= MIN_SAMPLES; }
};

// A saved pace, read back from the SD card, is in range.
inline bool valid(const Pace& pace) {
  return std::isfinite(pace.msPerPage) && pace.msPerPage >= MIN_MS_PER_PAGE && pace.msPerPage <= MAX_MS_PER_PAGE;
}

class Tracker {
 public:
  explicit Tracker(const Pace start = {}) : pace_(valid(start) ? start : Pace{}) {}

  // The next turn is timed from `nowMs`: on opening, after a jump, a chapter
  // change, a backward turn or anything else that is not reading on.
  void restart(const uint32_t nowMs) {
    since = nowMs;
    timing = true;
  }

  // A forward turn within the chapter after `pagesRead` pages (two for a whole
  // spread, one for a staggered turn). Returns the reading time it counted, 0
  // when the turn was not timed or was left out (dip-q1f.12 adds it up).
  uint32_t turned(const uint32_t nowMs, const int pagesRead) {
    uint32_t counted = 0;
    if (timing && pagesRead > 0) {
      const float perPage = static_cast<float>(nowMs - since) / static_cast<float>(pagesRead);
      if (perPage >= MIN_MS_PER_PAGE && perPage <= MAX_MS_PER_PAGE) {
        // Each page read weighs WEIGHT, so a two-page turn moves the average
        // as two one-page turns at the same pace would.
        const float weight = 1.0f - std::pow(1.0f - WEIGHT, static_cast<float>(pagesRead));
        pace_.msPerPage = pace_.samples == 0 ? perPage : pace_.msPerPage + weight * (perPage - pace_.msPerPage);
        pace_.samples = static_cast<uint16_t>(std::min<int>(UINT16_MAX, pace_.samples + pagesRead));
        counted = nowMs - since;
      }
    }
    restart(nowMs);
    return counted;
  }

  const Pace& pace() const { return pace_; }

 private:
  Pace pace_;
  uint32_t since = 0;
  bool timing = false;
};

// Whole minutes for `pages` at `pace`, rounded up; -1 while the pace is unknown.
inline int minutesLeft(const Pace& pace, const int pages) {
  if (!pace.known()) return -1;
  if (pages <= 0) return 0;
  return static_cast<int>(std::ceil(pace.msPerPage * static_cast<float>(pages) / 60000.0f - 1e-4f));
}

// Pages from the reading position (0-based, the page being read counts) to a
// chapter of about `estimatedPages` pages, still being laid out perhaps.
inline int pagesLeft(const float estimatedPages, const int readingPage) {
  return std::max(0, static_cast<int>(std::ceil(estimatedPages)) - readingPage);
}

}  // namespace reading_pace
