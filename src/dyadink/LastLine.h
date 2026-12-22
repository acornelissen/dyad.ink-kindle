#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// dip-q1f.9: the last sentence read before the reader's place, for the cover
// display. The reader does not know how far down a page you read, so this is
// the last complete sentence on the page before your place: one you have read.
namespace last_line {

constexpr size_t MAX_CHARS = 240;  // bytes of text the cover shows
// The most lastSentence() returns: the text and an ellipsis (3 bytes) at each end.
constexpr size_t MAX_BYTES = MAX_CHARS + 6;

struct Word {
  std::string text;
  bool hyphenated;       // layout split the word here and added the trailing hyphen
  bool endsLine;         // the last word on its layout line
  bool startsParagraph;  // the first word of a paragraph
  // Where the word sits in the chapter's source text, when known: words the
  // layout split (at an italic, a bold, a link) touch with no gap between.
  uint32_t sourceStart = UINT32_MAX;
  uint32_t sourceEnd = UINT32_MAX;
};

// A page's words as text: spaces between them, a newline before each
// paragraph and a layout hyphenation joined back into its word. Where the
// source positions are known, a space only where the source has a gap (so a
// word split at an italic stays whole, and a spaced dash stays spaced, as in
// clippings); where not, a word that ends in a hyphen or dash glues to the
// next, and a hyphen or dash on its own keeps its spaces.
std::string joinWords(const std::vector<Word>& words);

// A line read back from the card, which anyone can edit: control characters
// dropped (a newline becomes a space) and cut to MAX_BYTES on a character.
std::string tidy(const std::string& line);

// The last complete sentence of `text` (ending in . ! ? or an ellipsis, with
// any closing quotes). A sentence begun before `text` starts (unless
// `startsSentence`: the text opens a paragraph), or longer than `maxChars`,
// keeps its end behind an ellipsis; text with no sentence end keeps its tail.
// Cut on character boundaries. Empty for empty text.
// Paragraph breaks (newlines) end a sentence too.
std::string lastSentence(const std::string& text, size_t maxChars, bool startsSentence = false);

// Drops words from the front of `line`, behind one ellipsis, until
// `lineCount` says it wraps in `maxLines` lines. The end is always kept.
template <typename LineCount>
std::string fitTail(const std::string& line, const size_t maxLines, LineCount lineCount) {
  static const std::string ELLIPSIS = "\xE2\x80\xA6";
  if (lineCount(line) <= maxLines) return line;
  std::string rest = line.compare(0, ELLIPSIS.size(), ELLIPSIS) == 0 ? line.substr(ELLIPSIS.size()) : line;
  for (;;) {
    const size_t space = rest.find(' ');
    if (space == std::string::npos) return ELLIPSIS + rest;  // one word left: it stays
    rest.erase(0, space + 1);
    if (lineCount(ELLIPSIS + rest) <= maxLines) return ELLIPSIS + rest;
  }
}

}  // namespace last_line
