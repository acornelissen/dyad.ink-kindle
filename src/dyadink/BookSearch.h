#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

// dip-q1f.31: searching inside a book. The scan reads each chapter's text from
// the EPUB, with no index, so it goes in the order the reader most likely
// wants: from the page being read onward, round to the start of the book, and
// last the part of the first chapter that lies before that page.
namespace book_search {

constexpr size_t PAGE_HITS = 20;  // the scan pauses after this many more
constexpr size_t MAX_HITS = 80;   // kept for one search

enum class Notice { None, Limit, Skipped, LimitAndSkipped };

inline Notice notice(const size_t hits, const bool arenaFull, const int failedChapters) {
  if (arenaFull || hits >= MAX_HITS) return failedChapters ? Notice::LimitAndSkipped : Notice::Limit;
  return failedChapters ? Notice::Skipped : Notice::None;
}

// Where the scan is. A step is one chapter; step `spineCount` is the wrap,
// the first chapter again up to where the reader was.
struct Cursor {
  int spineCount = 0;
  int startSpine = 0;
  uint32_t startOffset = 0;  // the reader's place in startSpine (visible-text offset)
  int step = 0;
  uint32_t resumeOffset = 0;  // in this step, hits before it are already listed

  bool done() const {
    if (spineCount <= 0 || step > spineCount) return true;
    return step == spineCount && startOffset == 0;  // nothing lies before the reader's place
  }
  int spine() const { return (startSpine + step) % spineCount; }
  // Only hits in [minOffset, endOffset) of the chapter belong to this step.
  uint32_t minOffset() const { return std::max(step == 0 ? startOffset : 0u, resumeOffset); }
  uint32_t endOffset() const { return step == spineCount ? startOffset : UINT32_MAX; }

  // After scanning the step's chapter. `full`: the hit limit ended the scan,
  // its last hit at `lastHitOffset`, so the rest of the chapter is still to do.
  void advance(const bool full, const uint32_t lastHitOffset) {
    if (full) {
      resumeOffset = lastHitOffset + 1;
    } else {
      step++;
      resumeOffset = 0;
    }
  }
  // For "chapter n of m" while scanning.
  int stepsDone() const { return std::min(step, spineCount); }
};

// Where a hit's row label starts in its snippet: a word or two before the
// phrase, so the phrase shows in a row that is cut at the panel's width.
inline size_t rowLabelStart(const std::string& snippet, const size_t matchStart) {
  constexpr size_t LEAD = 18;  // bytes of context wanted before the phrase
  if (matchStart <= LEAD || matchStart > snippet.size()) return 0;
  // The first word start at or after matchStart - LEAD; the phrase's own start at worst.
  const size_t space = snippet.find(' ', matchStart - LEAD);
  return (space == std::string::npos || space >= matchStart) ? matchStart : space + 1;
}

// The chapter to show while scanning, 1-based: the wrap is the first chapter again.
inline int chapterNumberShown(const Cursor& cursor) {
  return std::min(cursor.step + 1, std::max(1, cursor.spineCount));
}

}  // namespace book_search
