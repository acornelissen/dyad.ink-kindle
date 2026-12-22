#pragma once
// Kindle: the sleep screen layouts the port adds (plan step 11). Display >
// Sleep screen gains Book info, Highlight and Rotate; every sleep screen gets
// the owner's "If found" lines as a footer when /if_found.txt exists; a book
// with no cover sleeps on a typographic jacket (dyad.ink JacketPattern.h,
// copied unchanged to src/dyadink/). Drawing: src/KindleSleepScreen.cpp.
// These are the rules, with no I/O, for tests/kindle_sleep_screen_test.cpp.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace kindle_sleep {

// The setting's values the port appends to SLEEP_SCREEN_MODE (CrossPointSettings.h patch).
enum class Layout : uint8_t { Cover, BookInfo, Highlight };

// Rotate: each sleep shows the next of Cover, Book info, Highlight; Highlight
// is skipped when the book has none. `last` is what the previous sleep showed.
inline Layout nextInRotation(const Layout last, const bool hasHighlight) {
  switch (last) {
    case Layout::Cover:
      return Layout::BookInfo;
    case Layout::BookInfo:
      return hasHighlight ? Layout::Highlight : Layout::Cover;
    case Layout::Highlight:
    default:
      return Layout::Cover;
  }
}

// The rotation's state file holds one line, "last <n>". Anything else reads as
// "none shown yet", so the next sleep starts at Cover.
constexpr const char* kStatePath = "/.crosspoint/kindle-sleep.txt";
constexpr size_t kMaxStateBytes = 32;

inline std::string formatState(const Layout last) {
  return "last " + std::to_string(static_cast<int>(last)) + "\n";
}

// False when `text` is not exactly one valid state line.
inline bool parseState(const std::string& text, Layout& out) {
  if (text.size() > kMaxStateBytes) return false;
  if (text != "last 0\n" && text != "last 1\n" && text != "last 2\n") return false;
  out = static_cast<Layout>(text[5] - '0');
  return true;
}

// --- If found ---
// The owner puts contact details in this file on the storage. Its text is
// only drawn, never logged. Only the start is read; control characters are
// dropped, tabs become spaces, and lines and their length are capped.
constexpr const char* kIfFoundPath = "/if_found.txt";
constexpr size_t kIfFoundMaxFileBytes = 1024;
constexpr size_t kIfFoundMaxLines = 3;
constexpr size_t kIfFoundMaxLineBytes = 120;

// Cuts `s` to at most `max` bytes without splitting a UTF-8 sequence.
inline void cutUtf8(std::string& s, const size_t max) {
  if (s.size() <= max) return;
  size_t end = max;
  while (end > 0 && (static_cast<unsigned char>(s[end]) & 0xC0) == 0x80) --end;
  s.resize(end);
}

inline std::string tidyLine(const std::string& raw) {
  std::string out;
  for (const char c : raw) {
    const auto u = static_cast<unsigned char>(c);
    if (u == '\t') {
      out += ' ';
    } else if (u >= 0x20 && u != 0x7F) {
      out += c;
    }
  }
  const size_t first = out.find_first_not_of(' ');
  if (first == std::string::npos) return "";
  out = out.substr(first, out.find_last_not_of(' ') - first + 1);
  cutUtf8(out, kIfFoundMaxLineBytes);
  return out;
}

// The footer's lines: the file's non-blank lines, tidied, at most
// kIfFoundMaxLines. A UTF-8 byte order mark is skipped.
inline std::vector<std::string> ifFoundLines(std::string text) {
  cutUtf8(text, kIfFoundMaxFileBytes);
  if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
  std::vector<std::string> out;
  size_t pos = 0;
  while (pos <= text.size() && out.size() < kIfFoundMaxLines) {
    size_t end = text.find('\n', pos);
    if (end == std::string::npos) end = text.size();
    std::string line = tidyLine(text.substr(pos, end - pos));
    pos = end + 1;
    if (!line.empty()) out.push_back(std::move(line));
  }
  return out;
}

// --- Book info and Highlight text ---
// Book metadata and highlight text are untrusted: capped before drawing.
constexpr size_t kMaxTitleBytes = 256;
constexpr size_t kMaxHighlightBytes = 600;

// Highlight text as one paragraph: control characters (newlines included)
// become spaces, runs of spaces one, capped with an ellipsis.
inline std::string tidyHighlight(const std::string& raw) {
  std::string out;
  bool space = false;
  for (const char c : raw) {
    const auto u = static_cast<unsigned char>(c);
    if (u < 0x20 || u == 0x7F || u == ' ') {
      space = !out.empty();
      continue;
    }
    if (space) out += ' ';
    space = false;
    out += c;
  }
  if (out.size() > kMaxHighlightBytes) {
    cutUtf8(out, kMaxHighlightBytes);
    out += "\xE2\x80\xA6";
  }
  return out;
}

}  // namespace kindle_sleep
