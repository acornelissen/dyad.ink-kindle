#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "VisibleTextScanner.h"

// Finds a phrase in a chapter's visible text as VisibleTextScanner streams it.
// Matching ignores case and accents, treats any run of whitespace or a block
// boundary as one space, and skips soft hyphens; the phrase may sit anywhere,
// inside a word too, and may span inline markup.
namespace textsearch {

// One codepoint as matching sees it: 0 for one that is skipped (a combining
// mark, a soft hyphen), ' ' for any whitespace, else the lower-case base letter.
uint32_t foldCodepoint(uint32_t cp);

struct Hit {
  uint32_t offset = 0;      // visible-text offset of the first matched codepoint
  std::string snippet;      // the text around it, whitespace collapsed
  uint16_t matchStart = 0;  // where the phrase sits in `snippet`, in bytes
  uint16_t matchLength = 0;
};

class PhraseMatcher final : public VisibleTextSink {
 public:
  static constexpr size_t MAX_PHRASE = 48;  // codepoints, folded
  static constexpr size_t BEFORE = 60;      // codepoints of context kept before a hit
  static constexpr size_t AFTER = 120;      // and after it

  // Hits are appended to `hits` until it holds `maxHits`.
  PhraseMatcher(std::string_view phrase, std::vector<Hit>& hits, size_t maxHits);

  // False for a phrase with nothing to match, or one longer than MAX_PHRASE.
  bool valid() const { return !pattern_.empty(); }

  // Before each chapter. Only hits whose offset is in [minOffset, endOffset)
  // are reported.
  void beginChapter(uint32_t minOffset = 0, uint32_t endOffset = UINT32_MAX);
  // After each chapter: completes hits still waiting for their context.
  void endChapter();

  void onVisibleText(const char* utf8, size_t len, uint32_t firstOffset) override;
  void onBlockBreak() override;
  // True once `maxHits` are complete, so the scan can stop.
  bool wantsStop() const override { return hits_.size() >= maxHits_; }

 private:
  struct Pending {
    Hit hit;
    size_t remaining = 0;   // codepoints of context still to come
    bool startCut = false;  // the leading context does not start the chapter
  };

  void push(uint32_t raw, uint32_t folded, uint32_t offset);
  void startHit();
  void complete(Pending& pending);

  std::vector<uint32_t> pattern_;
  std::vector<Hit>& hits_;
  size_t maxHits_;
  uint32_t minOffset_ = 0;
  uint32_t endOffset_ = UINT32_MAX;

  // The last codepoints shown, for a hit's leading context.
  static constexpr size_t HISTORY = BEFORE + 2 * MAX_PHRASE;
  uint32_t display_[HISTORY] = {};
  uint64_t displayCount_ = 0;  // codepoints pushed this chapter
  bool lastWasSpace_ = true;   // so a chapter never starts with a space

  // The last pattern-length folded codepoints, to compare with the pattern.
  struct Folded {
    uint32_t cp;
    uint32_t offset;
    uint64_t displayIndex;
  };
  Folded window_[MAX_PHRASE] = {};
  size_t windowCount_ = 0;
  size_t windowHead_ = 0;  // where the next one goes

  std::vector<Pending> pending_;
};

}  // namespace textsearch
