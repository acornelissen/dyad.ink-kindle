// Kindle: glue for time left in the chapter and the chapter edge mark
// (KindleReaderExtras.h). tools/build.py calls it from the EPUB reader's
// status bar, the theme's page count and the Customise status bar screen;
// KindleReaderJumpBack.cpp passes on each page shown.
//
// One small file keeps the edge setting and the learned pace, so both survive
// the wake restart and later runs. Nothing here is logged: the pace is
// harmless, but the reader's habits are still the reader's.

#include "KindleReaderExtras.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <HalStorage.h>

#include <string>

#include "CrossPointSettings.h"

// KindleDyadellHome.cpp
void kindleHomeNoteRead(uint32_t ms);
void kindleHomeFlush();

namespace {

constexpr const char* kPrefsPath = "/.crosspoint/kindle-reader.txt";
// A learned pace is saved at most this often; a run loses at most this much.
constexpr unsigned long kPaceSaveGapMs = 120000;

kindle_reader_extras::Prefs& prefs() {
  static kindle_reader_extras::Prefs p = [] {
    char buf[kindle_reader_extras::kMaxPrefsBytes + 2];
    const size_t n = Storage.readFileToBuffer(kPrefsPath, buf, sizeof(buf));
    return kindle_reader_extras::parse(std::string(buf, n));
  }();
  return p;
}

kindle_reader_extras::PaceFollower& follower() {
  static kindle_reader_extras::PaceFollower f(prefs().pace);
  return f;
}

void save() {
  Storage.mkdir("/.crosspoint");
  Storage.writeFile(kPrefsPath, String(kindle_reader_extras::format(prefs()).c_str()));
}

// What the status bar is drawing for, set only around its draw.
std::string timeLeft;

}  // namespace

void kindleReaderPageShown(const int spine, const int page) {
  static unsigned long lastSave = 0;
  static bool unsaved = false;
  if (follower().shown(millis(), spine, page)) {
    prefs().pace = follower().pace();
    unsaved = true;
    kindleHomeNoteRead(follower().lastReadMs());  // today's reading, the pet's card
  }
  if (unsaved && (lastSave == 0 || millis() - lastSave >= kPaceSaveGapMs)) {
    save();
    kindleHomeFlush();
    lastSave = millis();
    unsaved = false;
  }
}

int kindleChapterMinutesLeft(const float estimatedPages, const int page) {
  return reading_pace::minutesLeft(follower().pace(), reading_pace::pagesLeft(estimatedPages, page));
}

void kindleSetChapterTimeLeft(const float estimatedPages, const int page) {
  timeLeft = kindle_reader_extras::timeLeftSuffix(follower().pace(), estimatedPages, page);
}

void kindleClearChapterTimeLeft() { timeLeft.clear(); }

const char* kindleChapterTimeLeft() { return timeLeft.c_str(); }

bool kindleChapterEdgeOn() { return prefs().edgeMark; }

void kindleToggleChapterEdge() {
  prefs().edgeMark = !prefs().edgeMark;
  save();
}

// Down the outer (right) edge of the text area, in the margin beside it.
void kindleDrawChapterEdge(const GfxRenderer& renderer, const int page, const int count, const int textHeight) {
  if (!prefs().edgeMark || page < 1 || count < 1 || textHeight < kindle_reader_extras::kEdgeHeight) return;
  int top, right, bottom, left;
  renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
  const int x = renderer.getScreenWidth() - right - kindle_reader_extras::kEdgeWidth;
  const int y = top + SETTINGS.screenMargin + kindle_reader_extras::edgeTop(page, count, textHeight);
  renderer.fillRect(x, y, kindle_reader_extras::kEdgeWidth, kindle_reader_extras::kEdgeHeight, true);
}
