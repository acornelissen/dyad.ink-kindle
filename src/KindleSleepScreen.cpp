// Kindle: the sleep screen layouts the port adds (plan step 11; rules and
// limits in KindleSleepScreen.h). tools/build.py declares these SleepActivity
// members and calls them: kindleRenderLayout for the Book info, Highlight and
// Rotate values of Sleep screen, kindleRenderNoCover where a cover screen
// finds no cover, kindleDrawIfFoundFooter after every fresh sleep screen.
// Book text and the owner's file are drawn, never logged.

#include <Epub.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <Logging.h>

#include <algorithm>
#include <ctime>
#include <string>
#include <vector>

#include "ClippingStore.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "KindleSleepScreen.h"
#include "activities/boot_sleep/SleepActivity.h"
#include "dyadink/JacketPattern.h"
#include "fontIds.h"
#include "util/BookProgress.h"
#include <FsHelpers.h>

namespace {

using kindle_sleep::Layout;
constexpr auto kRefresh = HalDisplay::HALF_REFRESH;  // the firmware's kSleepClean on this board

std::string capped(std::string s) {
  kindle_sleep::cutUtf8(s, kindle_sleep::kMaxTitleBytes);
  return s;
}

// The open book's metadata, or false when no reflowable book is open.
struct BookText {
  std::string path, title, author, chapter;
  int percent = -1;
};

bool loadBook(BookText& out, const bool withChapter) {
  out.path = APP_STATE.openEpubPath;
  if (out.path.empty() || !FsHelpers::hasReflowableBookExtension(out.path)) return false;
  Epub epub(out.path, "/.crosspoint");
  if (!epub.load(true, true)) return false;
  out.title = capped(epub.getTitle());
  out.author = capped(epub.getAuthor());
  if (out.title.empty()) {
    const size_t slash = out.path.find_last_of('/');
    out.title = capped(out.path.substr(slash == std::string::npos ? 0 : slash + 1));
  }
  if (withChapter) {
    out.percent = loadBookProgress(out.path);
    char spine[3] = {};  // progress.bin starts with the spine index, little-endian
    if (Storage.readFileToBuffer((epub.getCachePath() + "/progress.bin").c_str(), spine, sizeof(spine), 2) == 2) {
      const auto byte = [&](int i) { return static_cast<int>(static_cast<unsigned char>(spine[i])); };
      const int index = epub.getTocIndexForSpineIndex(byte(0) | (byte(1) << 8));
      if (index >= 0 && index < epub.getTocItemsCount()) out.chapter = capped(epub.getTocItem(index).title);
    }
  }
  return true;
}

// One random highlight of the open book, tidied; empty when it has none.
std::string pickHighlight(const BookText& book) {
  if (!CLIPPINGS.loadForBook(book.path, book.title, book.author, "epub")) return "";
  std::string text;
  const size_t count = CLIPPINGS.clippingCount();
  if (count > 0) {
    const size_t start = static_cast<size_t>(std::time(nullptr)) % count;
    for (size_t i = 0; i < count && text.empty(); ++i) {
      std::string raw;
      if (CLIPPINGS.readClippingText((start + i) % count, raw)) text = kindle_sleep::tidyHighlight(raw);
    }
  }
  CLIPPINGS.unload();
  return text;
}

int drawLines(const GfxRenderer& r, const int font, const int x, int y, const std::vector<std::string>& lines,
              const EpdFontFamily::Style style = EpdFontFamily::REGULAR) {
  const int lineH = r.getLineHeight(font);
  for (const auto& l : lines) {
    r.drawText(font, x, y, l.c_str(), true, style);
    y += lineH;
  }
  return y;
}

int margin(const GfxRenderer& r) { return r.getScreenWidth() * 8 / 100; }

void drawSleepingLabel(const GfxRenderer& r, const int y) {
  r.drawCenteredText(SMALL_FONT_ID, y, "Sleeping");
}

// Book info: title, author, chapter and how far through, on white.
void drawBookInfo(const GfxRenderer& r, const BookText& b) {
  const int w = r.getScreenWidth(), h = r.getScreenHeight(), m = margin(r), textW = w - 2 * m;
  r.clearScreen();
  int y = h * 16 / 100;
  r.drawText(UI_10_FONT_ID, m, y, "Now reading");
  y += r.getLineHeight(UI_10_FONT_ID) * 2;
  y = drawLines(r, NOTOSANS_18_FONT_ID, m, y,
                r.wrappedText(NOTOSANS_18_FONT_ID, b.title.c_str(), textW, 4, EpdFontFamily::BOLD),
                EpdFontFamily::BOLD);
  if (!b.author.empty()) {
    y += r.getLineHeight(NOTOSANS_14_FONT_ID) / 3;
    y = drawLines(r, NOTOSANS_14_FONT_ID, m, y, r.wrappedText(NOTOSANS_14_FONT_ID, b.author.c_str(), textW, 2));
  }
  y += r.getLineHeight(UI_12_FONT_ID);
  r.fillRect(m, y, textW, 3, true);
  y += r.getLineHeight(UI_12_FONT_ID);
  if (!b.chapter.empty()) {
    y = drawLines(r, UI_12_FONT_ID, m, y, r.wrappedText(UI_12_FONT_ID, b.chapter.c_str(), textW, 2));
    y += r.getLineHeight(UI_12_FONT_ID) / 2;
  }
  if (b.percent >= 0) {
    const int barH = 16;
    r.drawRect(m, y, textW, barH, 2, true);
    r.fillRect(m, y, textW * b.percent / 100, barH, true);
    y += barH + r.getLineHeight(UI_10_FONT_ID) / 2;
    const std::string read = std::to_string(b.percent) + "% read";
    r.drawText(UI_10_FONT_ID, m, y, read.c_str());
  }
  drawSleepingLabel(r, h * 88 / 100);
  r.displayBuffer(kRefresh);
}

// Highlight: the quote under a bar, the book named above it.
void drawHighlight(const GfxRenderer& r, const BookText& b, const std::string& quote) {
  const int w = r.getScreenWidth(), h = r.getScreenHeight(), m = margin(r), textW = w - 2 * m;
  r.clearScreen();
  int y = h * 12 / 100;
  const std::string title = r.truncatedText(UI_12_FONT_ID, b.title.c_str(), textW, EpdFontFamily::BOLD);
  r.drawText(UI_12_FONT_ID, m, y, title.c_str(), true, EpdFontFamily::BOLD);
  y += r.getLineHeight(UI_12_FONT_ID);
  if (!b.author.empty()) {
    const std::string author = r.truncatedText(UI_10_FONT_ID, b.author.c_str(), textW);
    r.drawText(UI_10_FONT_ID, m, y, author.c_str());
  }
  const int quoteTop = h * 26 / 100;
  const int lineH = r.getLineHeight(NOTOSANS_16_FONT_ID);
  const int maxLines = std::max(3, (h * 56 / 100) / lineH);
  const int bar = 6, gap = 24;
  const auto lines = r.wrappedText(NOTOSANS_16_FONT_ID, quote.c_str(), textW - bar - gap, maxLines);
  const int end = drawLines(r, NOTOSANS_16_FONT_ID, m + bar + gap, quoteTop, lines);
  r.fillRect(m, quoteTop, bar, end - quoteTop, true);
  drawSleepingLabel(r, h * 88 / 100);
  r.displayBuffer(kRefresh);
}

// The typographic jacket for a book with no cover: dyad.ink's pattern field
// (scaled up for this panel), a rule, then the title and author on white.
void drawJacket(const GfxRenderer& r, const BookText& b) {
  const int w = r.getScreenWidth(), h = r.getScreenHeight(), m = margin(r), textW = w - 2 * m;
  r.clearScreen();
  const int scale = std::max(1, w / jacket::WIDTH);
  const int fieldH = h * 50 / 100;
  const int fieldRows = fieldH / scale;
  const jacket::Pattern p = jacket::anchoredAt(jacket::choose(jacket::seedOf(b.title)), fieldRows);
  const int cols = (w + scale - 1) / scale;
  for (int y = 0; y < fieldRows; ++y) {
    int run = -1;
    for (int x = 0; x <= cols; ++x) {
      const bool ink = x < cols && jacket::inked(p, x, y);
      if (ink && run < 0) run = x;
      if (!ink && run >= 0) {
        r.fillRect(run * scale, y * scale, (x - run) * scale, scale, true);
        run = -1;
      }
    }
  }
  int y = fieldRows * scale + jacket::RULE_GAP * scale;
  r.fillRect(0, y, w, jacket::RULE_ROWS * scale, true);
  y += jacket::RULE_ROWS * scale + r.getLineHeight(NOTOSANS_18_FONT_ID);
  y = drawLines(r, NOTOSANS_18_FONT_ID, m, y,
                r.wrappedText(NOTOSANS_18_FONT_ID, b.title.c_str(), textW, 4,
                              EpdFontFamily::BOLD),
                EpdFontFamily::BOLD);
  if (!b.author.empty()) {
    y += r.getLineHeight(NOTOSANS_14_FONT_ID) / 3;
    drawLines(r, NOTOSANS_14_FONT_ID, m, y, r.wrappedText(NOTOSANS_14_FONT_ID, b.author.c_str(), textW, 1));
  }
  r.displayBuffer(kRefresh);
}

Layout readLast(bool& known) {
  char buf[kindle_sleep::kMaxStateBytes + 2];
  const size_t n = Storage.readFileToBuffer(kindle_sleep::kStatePath, buf, sizeof(buf));
  Layout last = Layout::Highlight;  // so the first Rotate shows the cover
  known = kindle_sleep::parseState(std::string(buf, n), last);
  return known ? last : Layout::Highlight;
}

void saveLast(const Layout shown) {
  Storage.mkdir("/.crosspoint");
  Storage.writeFile(kindle_sleep::kStatePath, String(kindle_sleep::formatState(shown).c_str()));
}

}  // namespace

void SleepActivity::kindleRenderLayout() const {
  const uint8_t mode = SETTINGS.sleepScreen;
  BookText book;
  if (!loadBook(book, mode != CrossPointSettings::KINDLE_SLEEP_HIGHLIGHT)) {
    // No book (or not one with text to show): the cover screen's own fallback.
    return renderCoverSleepScreen();
  }
  if (mode == CrossPointSettings::KINDLE_SLEEP_BOOK_INFO) return drawBookInfo(renderer, book);

  std::string quote = pickHighlight(book);
  if (mode == CrossPointSettings::KINDLE_SLEEP_HIGHLIGHT) {
    if (!quote.empty()) return drawHighlight(renderer, book, quote);
    loadBook(book, true);  // the chapter and progress, for Book info
    return drawBookInfo(renderer, book);
  }

  // Rotate
  bool known = false;
  const Layout next = kindle_sleep::nextInRotation(readLast(known), !quote.empty());
  LOG_DBG("SLP", "Rotate: layout %d", static_cast<int>(next));
  saveLast(next);
  switch (next) {
    case Layout::BookInfo:
      return drawBookInfo(renderer, book);
    case Layout::Highlight:
      return drawHighlight(renderer, book, quote);
    case Layout::Cover:
    default:
      return renderCoverSleepScreen();
  }
}

void SleepActivity::kindleRenderNoCover() const {
  BookText book;
  if (!loadBook(book, false)) return renderDefaultSleepScreen();
  drawJacket(renderer, book);
}

void SleepActivity::kindleDrawIfFoundFooter() const {
  // Quick Resume keeps the reading page as it was: no footer over it.
  if (SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::QUICK_RESUME ||
      (fromTimeout &&
       SETTINGS.quickResumeSleepScreen == CrossPointSettings::QUICK_RESUME_SLEEP_SCREEN::QUICK_RESUME_AFTER_TIMEOUT)) {
    return;
  }
  char buf[kindle_sleep::kIfFoundMaxFileBytes + 1];
  if (!Storage.exists(kindle_sleep::kIfFoundPath)) return;
  const size_t n = Storage.readFileToBuffer(kindle_sleep::kIfFoundPath, buf, sizeof(buf));
  const auto lines = kindle_sleep::ifFoundLines(std::string(buf, n));
  if (lines.empty()) return;

  const GfxRenderer& r = renderer;
  const int w = r.getScreenWidth(), h = r.getScreenHeight(), m = margin(r);
  const int lineH = r.getLineHeight(UI_10_FONT_ID);
  const int pad = lineH / 2;
  const int bandH = pad + lineH * static_cast<int>(lines.size() + 1) + pad;
  const int top = h - bandH;
  r.fillRect(0, top, w, bandH, false);
  r.fillRect(0, top, w, 2, true);
  int y = top + pad;
  r.drawText(UI_10_FONT_ID, m, y, "If found, please contact:", true, EpdFontFamily::BOLD);
  y += lineH;
  for (const auto& l : lines) {
    const std::string shown = r.truncatedText(UI_10_FONT_ID, l.c_str(), w - 2 * m);
    r.drawText(UI_10_FONT_ID, m, y, shown.c_str());
    y += lineH;
  }
  LOG_DBG("SLP", "If found footer: %u lines", static_cast<unsigned>(lines.size()));
  // Only the band: a cover under it keeps its grays.
  display.kindleShowBwBandFrom(top, kRefresh);
}
