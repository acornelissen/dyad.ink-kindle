#include "PhraseMatcher.h"

#include <Utf8.h>

#include <algorithm>

namespace textsearch {
namespace {
bool isSpace(const uint32_t cp) {
  return cp == ' ' || cp == '\n' || cp == '\t' || cp == '\r' || cp == 0x0B || cp == 0x0C || cp == 0x00A0 ||
         cp == 0x1680 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x2028 || cp == 0x2029 || cp == 0x202F ||
         cp == 0x205F || cp == 0x3000;
}

// Soft hyphens and zero-width marks: neither matched nor shown.
bool isInvisible(const uint32_t cp) {
  return cp == 0x00AD || cp == 0x200B || cp == 0x200C || cp == 0x200D || cp == 0x2060 || cp == 0xFEFF;
}

// Trims a snippet's cut ends back to whole words. `start` and `end` say
// whether that end was cut; the phrase itself is never trimmed.
void trimToWords(Hit& hit, const bool startCut, const bool endCut) {
  if (endCut) {
    const size_t matchEnd = static_cast<size_t>(hit.matchStart) + hit.matchLength;
    const size_t space = hit.snippet.rfind(' ');
    if (space != std::string::npos && space >= matchEnd) hit.snippet.erase(space);
  }
  if (startCut) {
    const size_t space = hit.snippet.find(' ');
    if (space != std::string::npos && space < hit.matchStart) {
      hit.snippet.erase(0, space + 1);
      hit.matchStart = static_cast<uint16_t>(hit.matchStart - (space + 1));
    }
  }
  while (!hit.snippet.empty() && hit.snippet.back() == ' ') hit.snippet.pop_back();
}
}  // namespace

uint32_t foldCodepoint(uint32_t cp) {
  if (cp < 0x80) {
    if (cp >= 'A' && cp <= 'Z') return cp + ('a' - 'A');
    return isSpace(cp) ? ' ' : cp;
  }
  if (isInvisible(cp) || utf8IsCombiningMark(cp)) return 0;
  if (isSpace(cp)) return ' ';
  // Typed from a keyboard with plain quotes and dashes only.
  if (cp == 0x2018 || cp == 0x2019 || cp == 0x02BC) return '\'';
  if (cp == 0x201C || cp == 0x201D) return '"';
  if (cp == 0x2010 || cp == 0x2011) return '-';
  // Letters with a stroke have no decomposition; nor do Greek's accented ones here.
  switch (cp) {
    case 0x00D8:
    case 0x00F8:
      return 'o';
    case 0x0141:
    case 0x0142:
      return 'l';
    case 0x0110:
    case 0x0111:
      return 'd';
    case 0x0126:
    case 0x0127:
      return 'h';
    case 0x0386:
    case 0x03AC:
      return 0x03B1;
    case 0x0388:
    case 0x03AD:
      return 0x03B5;
    case 0x0389:
    case 0x03AE:
      return 0x03B7;
    case 0x038A:
    case 0x03AF:
    case 0x03CA:
      return 0x03B9;
    case 0x038C:
    case 0x03CC:
      return 0x03BF;
    case 0x038E:
    case 0x03CD:
    case 0x03CB:
      return 0x03C5;
    case 0x038F:
    case 0x03CE:
      return 0x03C9;
    case 0x03C2:
      return 0x03C3;  // final sigma
    default:
      break;
  }
  // Accented Latin: the base letter. Only the blocks that decompose are
  // looked up, as the lookup is a linear scan.
  if ((cp >= 0x00C0 && cp <= 0x024F) || (cp >= 0x1E00 && cp <= 0x1EFF)) {
    const uint32_t base = utf8DecomposedBase(cp);
    if (base != 0) return foldCodepoint(base);
  }
  if (cp >= 0x00C0 && cp <= 0x00DE && cp != 0x00D7) return cp + 0x20;  // Latin-1 capitals
  if (cp >= 0x0391 && cp <= 0x03A9 && cp != 0x03A2) return cp + 0x20;  // Greek capitals
  if (cp >= 0x0410 && cp <= 0x042F) return cp + 0x20;                  // Cyrillic capitals
  if (cp >= 0x0400 && cp <= 0x040F) return cp + 0x50;
  return cp;
}

PhraseMatcher::PhraseMatcher(const std::string_view phrase, std::vector<Hit>& hits, const size_t maxHits)
    : hits_(hits), maxHits_(maxHits) {
  // A copy with a terminator: the decoder stops at NUL, and a view has none.
  const std::string text(phrase);
  const auto* ptr = reinterpret_cast<const unsigned char*>(text.c_str());
  bool space = true;  // leading spaces dropped
  while (*ptr != 0) {
    const uint32_t folded = foldCodepoint(utf8NextCodepoint(&ptr));
    if (folded == 0) continue;
    if (folded == ' ') {
      if (space) continue;
      space = true;
    } else {
      space = false;
    }
    pattern_.push_back(folded);
  }
  while (!pattern_.empty() && pattern_.back() == ' ') pattern_.pop_back();
  if (pattern_.size() > MAX_PHRASE) pattern_.clear();
}

void PhraseMatcher::beginChapter(const uint32_t minOffset, const uint32_t endOffset) {
  minOffset_ = minOffset;
  endOffset_ = endOffset;
  displayCount_ = 0;
  lastWasSpace_ = true;
  windowCount_ = 0;
  windowHead_ = 0;
  pending_.clear();
}

void PhraseMatcher::endChapter() {
  for (Pending& pending : pending_) complete(pending);
  pending_.clear();
}

void PhraseMatcher::complete(Pending& pending) {
  if (hits_.size() >= maxHits_) return;
  // The end was cut if all of AFTER arrived before the chapter ended.
  trimToWords(pending.hit, pending.startCut, pending.remaining == 0);
  hits_.push_back(std::move(pending.hit));
}

void PhraseMatcher::onBlockBreak() {
  if (!valid() || lastWasSpace_) return;
  push(' ', ' ', 0);
}

void PhraseMatcher::onVisibleText(const char* utf8, const size_t len, const uint32_t firstOffset) {
  if (!valid()) return;
  const auto* ptr = reinterpret_cast<const unsigned char*>(utf8);
  const unsigned char* const end = ptr + len;
  uint32_t offset = firstOffset;
  while (ptr < end) {
    // Counted as VisibleTextScanner counts: one offset per decoded codepoint.
    const uint32_t raw = utf8NextCodepoint(&ptr);
    const uint32_t at = offset++;
    const uint32_t folded = foldCodepoint(raw);
    if (folded == ' ') {
      if (lastWasSpace_) continue;
      push(' ', ' ', at);
    } else if (!isInvisible(raw)) {
      push(raw, folded, at);
    }
  }
}

void PhraseMatcher::push(const uint32_t raw, const uint32_t folded, const uint32_t offset) {
  lastWasSpace_ = raw == ' ';
  display_[displayCount_ % HISTORY] = raw;
  const uint64_t index = displayCount_++;

  // Context for the hits found earlier.
  for (Pending& pending : pending_) {
    if (pending.remaining == 0) continue;
    utf8AppendCodepoint(raw, pending.hit.snippet);
    pending.remaining--;
  }
  if (!pending_.empty() && pending_.front().remaining == 0) {
    complete(pending_.front());
    pending_.erase(pending_.begin());
  }

  if (folded == 0) return;
  window_[windowHead_] = {folded, offset, index};
  windowHead_ = (windowHead_ + 1) % pattern_.size();
  if (windowCount_ < pattern_.size()) windowCount_++;
  if (windowCount_ < pattern_.size()) return;
  // The window is full: windowHead_ is its oldest entry.
  for (size_t i = 0; i < pattern_.size(); i++) {
    if (window_[(windowHead_ + i) % pattern_.size()].cp != pattern_[i]) return;
  }
  startHit();
  windowCount_ = 0;  // matches do not overlap
  windowHead_ = 0;
}

void PhraseMatcher::startHit() {
  const Folded& first = window_[windowHead_ % pattern_.size()];
  if (first.offset < minOffset_ || first.offset >= endOffset_) return;
  if (hits_.size() + pending_.size() >= maxHits_) return;

  Pending pending;
  pending.hit.offset = first.offset;
  pending.remaining = AFTER;
  // From BEFORE codepoints ahead of the match, as far as the ring still holds.
  const uint64_t held = std::min<uint64_t>(displayCount_, HISTORY);
  const uint64_t oldest = displayCount_ - held;
  const uint64_t from = first.displayIndex >= oldest + BEFORE ? first.displayIndex - BEFORE : oldest;
  for (uint64_t i = from; i < displayCount_; i++) {
    if (i == first.displayIndex) pending.hit.matchStart = static_cast<uint16_t>(pending.hit.snippet.size());
    utf8AppendCodepoint(display_[i % HISTORY], pending.hit.snippet);
  }
  pending.hit.matchLength = static_cast<uint16_t>(pending.hit.snippet.size() - pending.hit.matchStart);
  pending.startCut = from > 0;  // at a chapter's start nothing was cut
  pending_.push_back(std::move(pending));
}

}  // namespace textsearch
