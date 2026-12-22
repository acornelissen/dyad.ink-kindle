#pragma once

#include <Epub/FootnoteEntry.h>

#include <cstddef>
#include <string>
#include <vector>

// dip-q1f.3: the text of the note a footnote link points at, to show it on
// the facing panel instead of jumping to it. Books mark a note in a few ways:
// an element with the id (an EPUB 3 <aside>, an endnote <li>, a <p> or <div>),
// or an inline anchor (<a id> or the old <a name>) at the start of the note's
// paragraph, which then stands for that paragraph. Book HTML is untrusted, so
// everything here is bounded.
namespace note_text {

constexpr size_t MAX_FRAGMENT = 8192;  // HTML bytes kept for one note
constexpr size_t MAX_CHARS = 1200;     // text bytes shown for one note

// The HTML of the note `anchor` names in `html`: the element whose id (or name)
// it is, or for an inline element, its nearest enclosing block. Empty when the
// anchor is not there. At most MAX_FRAGMENT bytes.
std::string fragment(const std::string& html, const std::string& anchor);

// The note as plain text: entities decoded, paragraph breaks kept, each line
// trimmed. Longer than `maxChars` bytes, it is cut on a character boundary and
// ends in an ellipsis. Empty when the anchor is not there.
std::string text(const std::string& html, const std::string& anchor, size_t maxChars = MAX_CHARS);

// Finds a note while a chapter file streams in, keeping a bounded window of
// it: the last WINDOW bytes until the anchor turns up, then the note itself.
class Finder {
 public:
  static constexpr size_t WINDOW = 16384;
  // A chapter is read no further than this looking for a note.
  static constexpr size_t MAX_SCAN = 2 * 1024 * 1024;

  explicit Finder(std::string anchor);
  // Adds the next chunk. False once the note is complete or long enough, when
  // the rest of the file is not needed.
  bool feed(const char* data, size_t size);
  std::string text(size_t maxChars = MAX_CHARS) const;
  size_t bufferedBytes() const { return buffer.size(); }
  size_t parses() const { return parseCount; }  // window parses so far

  // dip-7cg.43: before the note turns up, the window is parsed only for an id
  // or name that could be the anchor, and at most once per PARSE_EVERY bytes
  // fed, so a hostile chapter cannot make each chunk re-parse all of it.
  static constexpr size_t PARSE_EVERY = WINDOW / 2;

 private:
  void parse();

  std::string anchor;
  std::string buffer;
  size_t scanned = 0;
  size_t searchFrom = 0;     // where the next look for the anchor starts
  size_t lastCandidate = 0;  // the latest id or name that could be the anchor
  bool candidate = false;    // one is in the window, not yet parsed for
  size_t sinceParse = 0;
  size_t parseCount = 0;
  bool found = false;  // the element the anchor names is in the buffer
  bool done = false;
};

// The notes cited on a spread's two pages: panel A's first, each link once,
// at most `max`.
std::vector<FootnoteEntry> spreadNotes(const std::vector<FootnoteEntry>& a, const std::vector<FootnoteEntry>& b,
                                       size_t max);

}  // namespace note_text
