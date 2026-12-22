// Host test for time left in the chapter and the edge mark (KindleReaderExtras.h).
//   g++ -std=c++17 -Isrc tests/kindle_reader_extras_test.cpp -o /tmp/kre && /tmp/kre
#include "KindleReaderExtras.h"

#include <cstdio>
#include <string>

static int failures = 0;
static void expect(bool ok, const char* what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) ++failures;
}

int main() {
  using namespace kindle_reader_extras;

  // Pace from shown pages.
  {
    PaceFollower f;
    uint32_t t = 1000;
    f.shown(t, 3, 0);  // opened
    for (int p = 1; p <= 3; ++p) f.shown(t += 60000, 3, p);
    expect(f.pace().known(), "three forward turns a minute apart: pace known");
    expect(timeLeftSuffix(f.pace(), 10.0f, 3) == " \xC2\xB7 7 min", "7 pages left at 1 min a page: ' · 7 min'");
  }
  {
    PaceFollower f;
    uint32_t t = 1000;
    f.shown(t, 3, 0);
    f.shown(t += 60000, 3, 1);
    expect(f.lastReadMs() == 60000, "a timed turn counts its reading time");
    f.shown(t += 60000, 3, 1);  // repaint (menu closed)
    expect(f.lastReadMs() == 0, "a repaint counts no reading time");
    f.shown(t += 1000, 3, 2);
    expect(!f.pace().known(), "a repaint keeps timing: the next turn is 61 s, still 2 samples");
    f.shown(t += 60000, 3, 5);  // jump
    expect(f.lastReadMs() == 0, "a jump counts no reading time");
    f.shown(t += 60000, 4, 0);  // next chapter
    expect(f.pace().samples == 2, "a jump and a chapter change are not timed");
    f.shown(t += 60000, 4, 1);
    expect(f.pace().known(), "a turn after the chapter change is timed");
  }
  {
    PaceFollower f;
    uint32_t t = 1000;
    f.shown(t, 1, 0);
    for (int p = 1; p <= 5; ++p) f.shown(t += 500, 1, p);  // flicking
    expect(!f.pace().known(), "turns quicker than 3 s do not count");
    expect(timeLeftSuffix(f.pace(), 10.0f, 0).empty(), "unknown pace: no suffix");
  }
  {
    reading_pace::Pace pace{20000, 5};
    expect(timeLeftSuffix(pace, 1.0f, 0) == " \xC2\xB7 1 min", "last page at 20 s a page: at least 1 min");
    expect(timeLeftSuffix(pace, 2.0f, 5) == " \xC2\xB7 1 min", "past the estimate: 1 min, never 0");
  }

  // Prefs file.
  {
    Prefs p;
    p.edgeMark = true;
    p.pace = {45000, 12};
    const Prefs back = parse(format(p));
    expect(back.edgeMark && back.pace.samples == 12 && back.pace.msPerPage == 45000, "format then parse: same");
    expect(!parse("").edgeMark && parse("").pace.samples == 0, "empty file: defaults");
    expect(parse("pace 100 9\n").pace.samples == 0, "pace under 3 s a page: refused");
    expect(parse("pace 45000 -1\n").pace.samples == 0, "negative samples: refused");
    expect(parse("pace 45000 99999\n").pace.samples == 0, "samples over 65535: refused");
    expect(parse("pace 4.5e4 3\n").pace.samples == 0, "not a whole number: refused");
    expect(parse("edge 2\n").edgeMark == false, "edge 2: default (off)");
    expect(parse("junk\nedge 1\n").edgeMark, "an unknown line is skipped");
    expect(!parse(std::string(200, 'x') + "\nedge 1\n").edgeMark, "an oversized file: defaults");
  }

  // Edge mark place.
  {
    expect(edgeTop(1, 10, 1000) == 0, "first page: top");
    expect(edgeTop(10, 10, 1000) == 1000 - kEdgeHeight, "last page: bottom, the mark inside the text area");
    expect(edgeTop(1, 1, 1000) == 1000 - kEdgeHeight, "one-page chapter: bottom (dyad.ink)");
    expect(edgeTop(5, 3, 1000) == 1000 - kEdgeHeight, "a page past the count: clamped");
    expect(edgeTop(2, 10, 10) == 0, "text area shorter than the mark: no travel");
  }

  std::printf(failures ? "%d FAILED\n" : "ALL PASS\n", failures);
  return failures ? 1 : 0;
}
