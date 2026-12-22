#include "LastLine.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include "CoverText.h"

namespace last_line {

namespace {
const std::string ELLIPSIS = "\xE2\x80\xA6";

bool space(const char c) { return std::isspace(static_cast<unsigned char>(c)); }

// The length of the closing quote or bracket at text[i], 0 if none.
size_t closerAt(const std::string& text, const size_t i) {
  static const char* const CLOSERS[] = {"\"", "'", ")", "]", "\xE2\x80\x9D", "\xE2\x80\x99", "\xC2\xBB"};
  for (const char* closer : CLOSERS) {
    const size_t len = strlen(closer);
    if (text.compare(i, len, closer) == 0) return len;
  }
  return 0;
}

// The length of the sentence end at text[i] (. ! ? or an ellipsis), 0 if none.
size_t terminatorAt(const std::string& text, const size_t i) {
  // A spaced ellipsis (". . .", and a fourth dot ending a sentence) is one end.
  if (text.compare(i, 5, ". . .") == 0) {
    size_t len = 5;
    while (text.compare(i + len, 2, " .") == 0) len += 2;
    return len;
  }
  if (text[i] == '.' || text[i] == '!' || text[i] == '?') return 1;
  if (text.compare(i, 3, ELLIPSIS) == 0) return 3;
  return 0;
}

// Sentence ends: one past each terminator and its closers, where whitespace or
// the end of the text follows.
std::vector<size_t> sentenceEnds(const std::string& text) {
  std::vector<size_t> ends;
  for (size_t i = 0; i < text.size();) {
    size_t len = terminatorAt(text, i);
    if (len == 0) {
      ++i;
      continue;
    }
    size_t end = i + len;
    while (end < text.size()) {
      const size_t more = terminatorAt(text, end);
      const size_t closer = more ? 0 : closerAt(text, end);
      if (!more && !closer) break;
      end += more + closer;
    }
    // A ? or ! with a lowercase word after it is dialogue with its tag
    // ("Where now?" she asked.), not a sentence end.
    bool tagFollows = false;
    if (text[i] == '?' || text[i] == '!') {
      size_t next = end;
      while (next < text.size() && space(text[next])) ++next;
      tagFollows = next > end && next < text.size() && text[next] >= 'a' && text[next] <= 'z';
    }
    if ((end == text.size() || space(text[end])) && !tagFollows) ends.push_back(end);
    i = end;
  }
  return ends;
}

// The last `maxChars` bytes of text[from, to), started at a word and a
// character boundary.
std::string tail(const std::string& text, size_t from, const size_t to, const size_t maxChars) {
  if (to - from <= maxChars) return text.substr(from, to - from);
  from = to - maxChars;
  while (from < to && (static_cast<unsigned char>(text[from]) & 0xC0) == 0x80) ++from;
  const size_t word = text.find(' ', from);
  if (word != std::string::npos && word + 1 < to) from = word + 1;
  return text.substr(from, to - from);
}
}  // namespace

namespace {
// A hyphen-minus, or one of U+2010 to U+2015 (hyphen to horizontal bar),
// ending a word that is more than the mark alone.
bool endsInDash(const std::string& text) {
  if (text.size() > 1 && text.back() == '-') return true;
  if (text.size() > 3) {
    const auto* end = reinterpret_cast<const unsigned char*>(text.data()) + text.size() - 3;
    return end[0] == 0xE2 && end[1] == 0x80 && end[2] >= 0x90 && end[2] <= 0x95;
  }
  return false;
}
}  // namespace

std::string tidy(const std::string& line) {
  static constexpr auto breaksAsSpaces = [](const unsigned char c) {
    if (c == '\n' || c == '\t') return cover_text::Byte::Space;
    return c >= 0x20 && c != 0x7F ? cover_text::Byte::Keep : cover_text::Byte::Drop;
  };
  return cover_text::tidy(line, MAX_BYTES, {breaksAsSpaces, cover_text::Spaces::Keep, cover_text::Ellipsis::None});
}

std::string joinWords(const std::vector<Word>& source) {
  // Laid out in visual order, a right-to-left line runs backwards: with every
  // word's place known, they are joined in the order of the source.
  std::vector<Word> words = source;
  const bool placed =
      std::all_of(words.begin(), words.end(), [](const Word& w) { return w.sourceStart != UINT32_MAX; });
  if (placed) {
    std::stable_sort(words.begin(), words.end(),
                     [](const Word& a, const Word& b) { return a.sourceStart < b.sourceStart; });
  }
  std::string out;
  const Word* previous = nullptr;
  bool previousSplit = false;  // the layout hyphenated the previous word here
  for (const auto& word : words) {
    std::string text = word.text;
    const bool split = word.hyphenated && !text.empty() && text.back() == '-';
    if (split) text.pop_back();
    if (previous) {
      bool gap;
      if (previousSplit) {
        gap = false;
      } else if (previous->sourceEnd != UINT32_MAX && word.sourceStart != UINT32_MAX) {
        gap = word.sourceStart > previous->sourceEnd;
      } else {
        gap = !endsInDash(previous->text);  // a compound or a dash pair: no space after
      }
      if (word.startsParagraph) {
        out += '\n';
      } else if (gap) {
        out += ' ';
      }
    }
    out += text;
    previous = &word;
    previousSplit = split;
  }
  return out;
}

std::string lastSentence(const std::string& text, const size_t maxChars, const bool startsSentence) {
  size_t end = text.size();
  while (end > 0 && space(text[end - 1])) --end;
  size_t begin = 0;
  while (begin < end && space(text[begin])) ++begin;
  if (begin == end) return std::string();

  const auto ends = sentenceEnds(text.substr(0, end));
  // The last sentence ends at the last sentence end; text with none runs on
  // past the page, so it ends where the text does.
  const bool runsOn = ends.empty();
  const size_t last = runsOn ? end : ends.back();
  size_t start = ends.size() >= 2 ? ends[ends.size() - 2] : begin;
  // A paragraph break inside it ends whatever came before.
  const size_t paragraph = text.rfind('\n', last - 1);
  const bool afterParagraph = paragraph != std::string::npos && paragraph >= start;
  if (afterParagraph) start = paragraph + 1;
  while (start < last && space(text[start])) ++start;
  // Begun before this text: nothing before it here marks a sentence start.
  const bool begunEarlier = ends.size() < 2 && !afterParagraph && !startsSentence;
  std::string sentence = tail(text, start, last, maxChars);
  const bool cut = begunEarlier || sentence.size() < last - start;
  return (cut ? ELLIPSIS : "") + sentence + (runsOn ? ELLIPSIS : "");
}

}  // namespace last_line
