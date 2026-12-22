// Rules for the port's sleep screen layouts (src/KindleSleepScreen.h).
//   g++ -std=c++17 -Isrc tests/kindle_sleep_screen_test.cpp -o /tmp/ksl && /tmp/ksl
#include <cstdio>
#include <string>

#include "KindleSleepScreen.h"

static int failures = 0;
static void expect(bool ok, const char* what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) ++failures;
}

int main() {
  using kindle_sleep::Layout;
  namespace ks = kindle_sleep;

  // Rotation
  expect(ks::nextInRotation(Layout::Cover, true) == Layout::BookInfo, "cover -> book info");
  expect(ks::nextInRotation(Layout::BookInfo, true) == Layout::Highlight, "book info -> highlight");
  expect(ks::nextInRotation(Layout::Highlight, true) == Layout::Cover, "highlight -> cover");
  expect(ks::nextInRotation(Layout::BookInfo, false) == Layout::Cover, "no highlight: book info -> cover");
  expect(ks::nextInRotation(static_cast<Layout>(9), true) == Layout::Cover, "unknown -> cover");

  // State file
  Layout l = Layout::Cover;
  for (const Layout x : {Layout::Cover, Layout::BookInfo, Layout::Highlight}) {
    expect(ks::parseState(ks::formatState(x), l) && l == x, "state round trip");
  }
  for (const char* bad : {"", "last 3\n", "last 1", "last 1\nlast 2\n", "last -1\n", "LAST 1\n", "last 01\n"}) {
    expect(!ks::parseState(bad, l), "bad state refused");
  }
  expect(!ks::parseState(std::string(4096, 'x'), l), "long state refused");

  // If found
  auto lines = ks::ifFoundLines("\xEF\xBB\xBF  Jo Bloggs \r\n\n\tjo@example.org\nRing 555 0100\nfourth line\n");
  expect(lines.size() == 3, "at most three lines");
  expect(lines.size() == 3 && lines[0] == "Jo Bloggs", "BOM, spaces and CR dropped");
  expect(lines.size() == 3 && lines[1] == "jo@example.org", "blank line skipped, tab trimmed");
  expect(ks::ifFoundLines("").empty(), "empty file: no footer");
  expect(ks::ifFoundLines("\n \n\t\n").empty(), "blank file: no footer");
  expect(ks::ifFoundLines(std::string("a\x1b[2Jb\x7f" "c")) == std::vector<std::string>{"a[2Jbc"},
         "control characters dropped");
  std::string longLine(500, 'x');
  lines = ks::ifFoundLines(longLine);
  expect(lines.size() == 1 && lines[0].size() == ks::kIfFoundMaxLineBytes, "line capped");
  std::string utf;  // 2-byte characters: the cap must not split one
  for (int i = 0; i < 100; ++i) utf += "\xC3\xA9";
  lines = ks::ifFoundLines(utf);
  expect(lines.size() == 1 && lines[0].size() == 120 && (static_cast<unsigned char>(lines[0].back()) == 0xA9),
         "cap keeps UTF-8 whole");
  std::string late(2000, '\n');
  late += "hidden";
  expect(ks::ifFoundLines(late).empty(), "only the first 1 KB is read");

  // Highlight text
  expect(ks::tidyHighlight("  one\n\ntwo\t three ") == "one two three", "highlight on one line");
  const std::string h = ks::tidyHighlight(std::string(2000, 'y'));
  expect(h.size() == ks::kMaxHighlightBytes + 3 && h.compare(h.size() - 3, 3, "\xE2\x80\xA6") == 0,
         "highlight capped with an ellipsis");
  expect(ks::tidyHighlight("\n\n").empty(), "blank highlight is empty");

  std::printf(failures ? "%d FAILED\n" : "ALL PASS\n", failures);
  return failures ? 1 : 0;
}
