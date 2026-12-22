// Kindle: Dyadell's Home (KindleDyadellHome.h for the rules and files). Home
// keeps its five rows and its touch grid; the theme's book tile, above them,
// becomes the page dyad.ink shows over its two panels: today's reading, the
// book card (cover, title, author, chapter, progress), where you stopped (the
// last sentence before your place, set large, and where that is in the
// chapter), and the Home pet standing on a ledge. Dyadell's header carries the
// date as its title and the time on the breadcrumb line.
//
// The reader feeds it: each timed page turn (KindleReaderExtras.cpp) adds to
// today's minutes and the pet's card; the reader's destructor saves the place.
// Nothing here is logged.

#include "KindleDyadellHome.h"

#include <Bitmap.h>
#include <Epub.h>
#include <Epub/Page.h>
#include <Epub/Section.h>
#include <Epub/blocks/TextBlock.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalStorage.h>

#include <algorithm>
#include <random>
#include <vector>

#include "CrossPointSettings.h"
#include "KindleDyadellFonts.h"
#include "KindleDyadellTheme.h"
#include "KindleGeometry.h"
#include "KindleInput.h"
#include "KindleTouch.h"
#include "RecentBooksStore.h"
#include "components/UITheme.h"
#include "dyadink/DyadellFonts.h"
#include "dyadink/HomePet.h"
#include "dyadink/PetFacing.h"
#include "fontIds.h"

using kindle_geometry::mmToLogical;

namespace {

constexpr const char* kDir = "/.crosspoint";
constexpr const char* kPrefsPath = "/.crosspoint/kindle-home.txt";
constexpr const char* kRecordsPath = "/.crosspoint/kindle-home-records.txt";
constexpr const char* kPlacePath = "/.crosspoint/kindle-home-place.txt";

std::string readSmall(const char* path) {
  char buf[dyadell_home::kMaxFileBytes + 2];
  const size_t n = Storage.readFileToBuffer(path, buf, sizeof(buf));
  return n > dyadell_home::kMaxFileBytes ? std::string() : std::string(buf, n);
}

void writeSmall(const char* path, const std::string& text) {
  Storage.mkdir(kDir);
  Storage.writeFile(path, String(text.c_str()));
}

dyadell_home::Prefs& prefs() {
  static dyadell_home::Prefs p = dyadell_home::parsePrefs(readSmall(kPrefsPath));
  return p;
}

// The records, loaded once. A file there that does not check out (another
// build's, a bad edit) is left alone rather than replaced by this run's.
struct RecordsState {
  dyadell_home::Records records;
  bool unreadable = false;
  bool dirty = false;
};
RecordsState& state() {
  static RecordsState s = [] {
    RecordsState out;
    const std::string text = readSmall(kRecordsPath);
    if (!text.empty() && !dyadell_home::parseRecords(text, out.records)) out.unreadable = true;
    return out;
  }();
  return s;
}

// Today's day number and the hour, or NO_DAY / -1 without a clock.
int32_t today(int* hour = nullptr) {
  std::tm local{};
  if (!halClock.isAvailable() || !halClock.localTime(local)) {
    if (hour) *hour = -1;
    return reading_log::NO_DAY;
  }
  if (hour) *hour = local.tm_hour;
  return dyadell_home::dayOf(local);
}

int minutesToday() {
  const auto& log = state().records.log;
  const int32_t day = today();
  return day != reading_log::NO_DAY && log.day == day ? static_cast<int>(log.msToday / 60000) : 0;
}

int petMood(const int character) {
  const auto& r = state().records;
  return pet_mood(today(), pet_stats::lastFed(r.stats, character, r.log.day, r.log.msToday), r.log.lastGoalDay);
}

// One visit's pet: where it stands and what it is doing.
uint32_t petSeed = 0;
int petFrame = PET_FRAME_STAND;
int petFrameFor = 0;  // the pet petFrame was worked out for
bool petShown = false;
int petX = 0, petY = 0;  // the sprite's top left, last drawn
int cardX = 0, cardY = 0, cardW = 0, cardH = 0;  // the card, last drawn (the tap flash's frame)

// Design A, "Bookplate" (docs: the Dyadell Home design study): the card
// (cover, and beside it what is being read and how far), where you stopped
// as a pull quote, and at the foot of the tile today's reading with a goal
// meter, over a hairline the pet stands on. Gaps on a 4 mm step.

// The card's cover: 45% of the tile, 20 to 50 mm.
int coverHeight() {
  const int tile = UITheme::getInstance().getMetrics().homeCoverTileHeight;
  return std::clamp(tile * 9 / 20, std::max(60, mmToLogical(20.0f)), mmToLogical(50.0f));
}

int titleFontId() { return kindleDyadellTitleFontId() != 0 ? kindleDyadellTitleFontId() : NOTOSANS_18_FONT_ID; }

// The pet's cell: about 0.33 mm, so it stands about 6 mm tall.
int petCell() { return std::max(2, mmToLogical(0.33f)); }
int petWidth() { return PET_COLS * petCell(); }
int petHeight() { return PET_ROWS * petCell(); }

// What fits the tile; a small panel's tile is short. In order: the cover
// shrinks (to three title lines), the gaps go from 4 mm to 2 mm, the page
// line under the quote goes, the foot goes, the quote goes.
struct Fit {
  int coverH;
  int step;  // the gap between blocks
  bool quote, where, foot;
};

// The foot's row: its text, and room for the pet (on the hairline, 2 mm
// under the row) whether one is chosen or not, so the cover keeps its size.
int footHeight(const GfxRenderer& renderer) {
  return std::max(renderer.getLineHeight(UI_10_FONT_ID), petHeight() - mmToLogical(2.0f));
}

Fit fitTile(const GfxRenderer& renderer, const int tileH) {
  const int lh10 = renderer.getLineHeight(UI_10_FONT_ID);
  const int minCover = renderer.getLineHeight(UI_12_FONT_ID) * 3;
  const int titleLh = renderer.getLineHeight(titleFontId());
  const int big = mmToLogical(4.0f), small = mmToLogical(2.0f);
  const Fit tries[] = {
      {0, big, true, true, true},    {0, small, true, true, true},   {0, small, true, false, true},
      {0, small, true, false, false}, {0, small, false, false, false},
  };
  for (Fit f : tries) {
    const int fixed = f.step                                                       // over the card
                      + (f.quote ? f.step + titleLh + (f.where ? lh10 / 2 + lh10 : 0) : 0)
                      + (f.foot ? f.step + footHeight(renderer) + small : small);  // the foot, its hairline
    if (fixed + minCover <= tileH) {
      f.coverH = std::min(coverHeight(), tileH - fixed);
      return f;
    }
  }
  Fit last = tries[4];
  last.coverH = minCover;
  return last;
}

}  // namespace

// --- what the Kindle's home_pet (dyad.ink HomePet.h) does here ---
namespace home_pet {

int frameNow(const int character) {
  if (!pet_stats::isPet(character)) return PET_FRAME_STAND;
  std::tm local{};
  const int minute =
      halClock.isAvailable() && halClock.localTime(local) ? local.tm_hour * 60 + local.tm_min : 12 * 60;
  pet_pose pose{};
  pet_pose_at(character, minute, today(), petMood(character), 0, PET_LCD_WIDTH, &pose);
  return pose.frame == PET_FRAME_WALK_A || pose.frame == PET_FRAME_WALK_B ? PET_FRAME_STAND : pose.frame;
}

const char* name(const int character) {
  switch (character) {
    case PET_HOWARD:
      return "Howard";
    case PET_BERNARD:
      return "Bernard";
    case PET_BENNY:
      return "Benny";
    default:
      return "No pet";
  }
}

void draw(const GfxRenderer& renderer, const Spot& spot, const int character, const int frame) {
  if (!spot.found || !pet_stats::isPet(character) || frame < 0 || frame >= PET_FRAMES) return;
  const uint8_t* shape = pet_facing::sprite(character, frame, spot.flip);
  const uint8_t* ink = shape + PET_PLANE_BYTES;
  const int top = spot.y - HEIGHT;
  for (int row = 0; row < PET_ROWS; ++row) {
    for (int col = 0; col < PET_COLS; ++col) {
      const int cell = spot.flip ? PET_COLS - 1 - col : col;
      const int byte = row * PET_ROW_BYTES + cell / 8;
      const uint8_t bit = static_cast<uint8_t>(0x80 >> (cell % 8));
      if (!(shape[byte] & bit)) continue;
      renderer.fillRect(spot.x + col * SCALE, top + row * SCALE, SCALE, SCALE, (ink[byte] & bit) != 0);
    }
  }
}

}  // namespace home_pet

// --- settings ---

int kindleHomeGoalMinutes() { return prefs().goalMinutes; }
int kindleHomePet() { return prefs().pet; }

void kindleHomeSetGoalMinutes(const int minutes) {
  prefs().goalMinutes = std::clamp(minutes, 0, dyadell_home::kMaxGoalMinutes);
  writeSmall(kPrefsPath, dyadell_home::formatPrefs(prefs()));
}

void kindleHomeSetPet(const int character) {
  prefs().pet = pet_stats::isPet(character) ? character : 0;
  writeSmall(kPrefsPath, dyadell_home::formatPrefs(prefs()));
  auto& s = state();
  if (prefs().pet && !s.unreadable && pet_stats::adopt(s.records.stats, prefs().pet, today())) {
    s.dirty = true;
    writeSmall(kRecordsPath, dyadell_home::formatRecords(s.records));
    s.dirty = false;
  }
}

const pet_stats::Stats* kindleHomePetStats() { return state().unreadable ? nullptr : &state().records.stats; }
int kindleHomePetMood(const int character) { return pet_stats::isPet(character) ? petMood(character) : -1; }
int32_t kindleHomeToday() { return today(); }

// --- the reader's feed ---

void kindleHomeNoteRead(const uint32_t ms) {
  auto& s = state();
  if (ms == 0 || s.unreadable) return;
  int hour = -1;
  const int32_t day = today(&hour);
  const uint32_t goal = dyadell_home::goalMs(prefs().goalMinutes);
  if (day != reading_log::NO_DAY) {
    s.records.log = reading_log::loaded(s.records.log, day);
    reading_log::add(s.records.log, day, ms, goal);
  }
  pet_stats::add(s.records.stats, prefs().pet, day, hour, ms, 1,
                 static_cast<uint16_t>(reading_log::view(s.records.log, day, goal).streak));
  s.dirty = true;
}

void kindleHomeFlush() {
  auto& s = state();
  if (!s.dirty || s.unreadable) return;
  writeSmall(kRecordsPath, dyadell_home::formatRecords(s.records));
  s.dirty = false;
}

namespace {
// A page's words as text, bounded (dyad.ink EpubReaderDyadink.cpp pageWords).
std::string pageText(const Page& page, bool& startsParagraph) {
  constexpr size_t kMaxWords = 1500;
  size_t bytesLeft = 16 * 1024;
  std::vector<last_line::Word> words;
  for (const auto& element : page.elements) {
    if (element->getTag() != TAG_PageLine) continue;
    const TextBlock* block = static_cast<const PageLine&>(*element).getBlock();
    if (!block) continue;
    const uint16_t count = block->wordCount();
    for (uint16_t i = 0; i < count; ++i) {
      const size_t length = block->wordTextLen(i);
      if (words.size() >= kMaxWords || length > bytesLeft) goto done;
      bytesLeft -= length;
      const auto source = block->wordSourceRange(i);
      words.push_back({std::string(block->wordText(i), length), block->wordHasDiscretionaryHyphen(i), i + 1 == count,
                       block->wordStartsParagraph(i), source.start, source.end});
    }
  }
done:
  startsParagraph = !words.empty() && words.front().startsParagraph;
  return last_line::joinWords(words);
}
}  // namespace

void kindleHomeSavePlace(const Epub* epub, Section* section, const int spine, const int minutesLeft) {
  kindleHomeFlush();
  if (SETTINGS.uiTheme != CrossPointSettings::KINDLE_DYADELL || !epub || !section) return;
  dyadell_home::Place place;
  place.path = epub->getPath();
  if (place.path.empty() || place.path[0] != '/' || place.path.size() > dyadell_home::kMaxPathBytes) return;
  const int toc = epub->getTocIndexForSpineIndex(spine);
  if (toc >= 0) place.chapter = epub->getTocItem(toc).title;
  const int page = section->currentPage;
  place.page = page + 1;
  place.pages = std::max<int>(place.page, section->estimatedTotalPages());
  place.minutesLeft = minutesLeft;
  // The last sentence on the page before the place: one already read.
  if (page > 0 && page - 1 < section->pageCount) {
    if (const auto previous = section->loadPage(page - 1)) {
      bool startsParagraph = false;
      const std::string text = pageText(*previous, startsParagraph);
      place.line = last_line::lastSentence(text, last_line::MAX_CHARS, startsParagraph);
    }
  }
  writeSmall(kPlacePath, dyadell_home::formatPlace(place));
}

// --- Home ---

void kindleDyadellHomeVisit() {
  static std::minstd_rand rng(static_cast<uint32_t>(time(nullptr)));
  petSeed = static_cast<uint32_t>(rng()) ^ (static_cast<uint32_t>(rng()) << 16);
  // Tests: a fixed spot (CPK_TEST_PET_SEED, a number); it only places the pet.
  if (const char* fixed = getenv("CPK_TEST_PET_SEED")) petSeed = static_cast<uint32_t>(strtoul(fixed, nullptr, 10));
  petFrameFor = 0;  // worked out at the next draw
  petShown = false;
}

bool kindleDyadellHomePetRect(int& x, int& y, int& w, int& h) {
  if (!petShown || SETTINGS.uiTheme != CrossPointSettings::KINDLE_DYADELL) return false;
  // At least the touch target, centred on the sprite.
  const int minSize = kindle_touch::minTouchSize();
  w = std::max(petWidth(), minSize);
  h = std::max(petHeight(), minSize);
  x = petX + petWidth() / 2 - w / 2;
  y = petY + petHeight() / 2 - h / 2;
  return true;
}

bool kindleDyadellHomeCardRect(int& x, int& y, int& w, int& h) {
  if (cardW <= 0 || SETTINGS.uiTheme != CrossPointSettings::KINDLE_DYADELL) return false;
  x = cardX;
  y = cardY;
  w = cardW;
  h = cardH;
  return true;
}

int kindleDyadellHomeCoverHeight(const GfxRenderer& renderer) {
  return fitTile(renderer, UITheme::getInstance().getMetrics().homeCoverTileHeight).coverH;
}

namespace {

// Tracked capitals in the label face, as Dyadell's group labels.
void drawCaps(const GfxRenderer& renderer, const int x, const int y, const char* text) {
  const std::string caps = dyadellCaps(text);
  renderer.drawText(kindleDyadellLabelFontId(), x, y, caps.c_str(), true, EpdFontFamily::REGULAR,
                    BidiUtils::BidiBaseDir::AUTO, DYADELL_LABEL_TRACKING);
}

// The pet, `cell` logical pixels a cell, its feet on `feetY`.
void drawPet(const GfxRenderer& renderer, const int x, const int feetY, const int cell, const int character,
             const int frame, const bool flip) {
  if (!pet_stats::isPet(character) || frame < 0 || frame >= PET_FRAMES) return;
  const uint8_t* shape = pet_facing::sprite(character, frame, flip);
  const uint8_t* ink = shape + PET_PLANE_BYTES;
  const int top = feetY - PET_ROWS * cell;
  for (int row = 0; row < PET_ROWS; ++row) {
    for (int col = 0; col < PET_COLS; ++col) {
      const int c = flip ? PET_COLS - 1 - col : col;
      const int byte = row * PET_ROW_BYTES + c / 8;
      const uint8_t bit = static_cast<uint8_t>(0x80 >> (c % 8));
      if (!(shape[byte] & bit)) continue;
      renderer.fillRect(x + col * cell, top + row * cell, cell, cell, (ink[byte] & bit) != 0);
    }
  }
}

// An opening quote at the start of `text` (“ ‘ " '), in bytes, else 0.
size_t openingQuote(const std::string& text) {
  if (text.compare(0, 3, "\xE2\x80\x9C") == 0 || text.compare(0, 3, "\xE2\x80\x98") == 0) return 3;
  return !text.empty() && (text[0] == '"' || text[0] == '\'') ? 1 : 0;
}

}  // namespace

void kindleDyadellHomeDraw(GfxRenderer& renderer, const Rect rect, const std::vector<RecentBook>& books,
                           const int selectorIndex, const int progress) {
  const int left = KindleDyadellTheme::margin();
  const int right = renderer.getScreenWidth() - KindleDyadellTheme::margin();
  const int width = right - left;
  const int bottom = rect.y + rect.height;
  const int lh10 = renderer.getLineHeight(UI_10_FONT_ID);
  const int lh12 = renderer.getLineHeight(UI_12_FONT_ID);
  const int labelFont = kindleDyadellLabelFontId();
  const int labelLh = renderer.getLineHeight(labelFont);
  const int titleFont = titleFontId();
  const int titleLh = renderer.getLineHeight(titleFont);
  const Fit fit = fitTile(renderer, rect.height);
  const int coverH = fit.coverH;

  // The foot: the hairline closing the tile, and over it today's reading.
  const int hairY = bottom - 1;
  renderer.fillRect(left, hairY, width, 1, true);
  const int footTop = hairY - mmToLogical(2.0f) - footHeight(renderer);
  int petLedgeLeft = left, petLedgeRight = right;
  if (fit.foot) {
    const int goal = prefs().goalMinutes;
    const int minutes = minutesToday();
    const std::string text = dyadell_home::footText(minutes, goal);
    renderer.drawText(UI_10_FONT_ID, left, footTop, text.c_str());
    const int textEnd = left + renderer.getTextWidth(UI_10_FONT_ID, text.c_str());
    petLedgeLeft = textEnd + mmToLogical(3.0f);
    if (goal > 0) {
      // A meter of up to 20 segments, flush right: one filled per twentieth.
      const int segW = std::max(6, mmToLogical(1.4f)), segGap = std::max(2, mmToLogical(0.4f));
      const int segH = std::max(5, mmToLogical(1.0f));
      const int room = right - textEnd - mmToLogical(6.0f) - petWidth();
      const int count = std::min(20, (room + segGap) / (segW + segGap));
      if (count >= 5) {
        const int filled = dyadell_home::meterFilled(minutes, goal, count);
        const int meterW = count * segW + (count - 1) * segGap;
        const int mx = right - meterW;
        const int my = footTop + (lh10 - segH) / 2 + lh10 / 10;
        for (int i = 0; i < count; ++i) {
          const int sx = mx + i * (segW + segGap);
          if (i < filled) {
            renderer.fillRect(sx, my, segW, segH, true);
          } else {
            renderer.drawRect(sx, my, segW, segH, 2, true);
          }
        }
        petLedgeRight = mx - mmToLogical(3.0f);
      }
    }
  }

  int y = rect.y + fit.step;
  cardW = 0;
  if (books.empty()) {
    for (const auto& line : renderer.wrappedText(
             UI_12_FONT_ID, "No book open yet. Library and Browse files find the books on this Kindle.", width, 4)) {
      if (y + lh12 > footTop) break;
      renderer.drawText(UI_12_FONT_ID, left, y, line.c_str());
      y += lh12;
    }
  } else {
    const RecentBook& book = books.front();
    {  // the tap flash frames the card: cover and text, 1.5 mm clear of both
      const int pad = mmToLogical(1.5f);
      cardX = left - pad;
      cardY = y - pad;
      cardW = width + 2 * pad;
      cardH = coverH + 2 * pad;
    }
    dyadell_home::Place place;
    const bool hasPlace = dyadell_home::parsePlace(readSmall(kPlacePath), place) && place.path == book.path;

    // The card: the cover, and beside it what it is and how far in.
    int coverW = coverH * 2 / 3;
    bool drawn = false;
    if (!book.coverBmpPath.empty()) {
      HalFile file;
      if (Storage.openFileForRead("HOME", UITheme::getCoverThumbPath(book.coverBmpPath, coverH), file)) {
        Bitmap bitmap(file);
        if (bitmap.parseHeaders() == BmpReaderError::Ok) {
          coverW = std::min<int>(bitmap.getWidth() * coverH / std::max(1, bitmap.getHeight()), coverH);
          drawn = BaseTheme::drawCoverThumbFill(renderer, bitmap, Rect{left, y, coverW, coverH});
        }
        file.close();
      }
    }
    if (!drawn && coverW >= mmToLogical(15.0f)) {
      // No cover: a plain jacket with the title on it (a narrow one would
      // break the words, so it stays plain).
      const int pad = mmToLogical(2.0f);
      int jy = y + pad;
      for (const auto& line : renderer.wrappedText(UI_10_FONT_ID, book.title.c_str(), coverW - 2 * pad, 5,
                                                   EpdFontFamily::BOLD)) {
        if (jy + lh10 > y + coverH - pad) break;
        renderer.drawText(UI_10_FONT_ID, left + pad, jy, line.c_str(), true, EpdFontFamily::BOLD);
        jy += lh10;
      }
    }
    renderer.drawRect(left, y, coverW, coverH, true);
    if (selectorIndex == 0 && kindle_input::hasPageKeys()) {  // focused by the page keys: Dyadell's bar
      const int bar = kindle_geometry::crispPx(4);
      renderer.fillRect(left - bar - mmToLogical(1.5f), y, bar, coverH, true);
    }

    const int textX = left + coverW + mmToLogical(4.0f);
    const int textW = right - textX;
    // The progress line at the cover's foot: a thin track, the part read
    // as a bar on it, and the percentage after it.
    const int rowH = lh10;
    const int rowY = y + coverH - rowH;
    if (progress >= 0) {
      const std::string pct = std::to_string(std::min(progress, 100)) + "%";
      const int pctW = renderer.getTextWidth(UI_10_FONT_ID, pct.c_str(), EpdFontFamily::BOLD);
      renderer.drawText(UI_10_FONT_ID, right - pctW, rowY, pct.c_str(), true, EpdFontFamily::BOLD);
      const int trackW = textW - pctW - mmToLogical(3.0f);
      const int mid = rowY + rowH / 2;
      renderer.fillRect(textX, mid - 1, trackW, 2, true);
      const int barH = std::max(6, mmToLogical(0.8f));
      renderer.fillRect(textX, mid - barH / 2, std::max(barH / 2, trackW * std::clamp(progress, 0, 100) / 100), barH,
                        true);
    }
    const int textBottom = (progress >= 0 ? rowY - mmToLogical(2.0f) : y + coverH);
    int ty = y;
    if (ty + labelLh <= textBottom) {
      drawCaps(renderer, textX, ty, "Now reading");
      ty += labelLh + labelLh / 2;
    }
    for (const auto& line : renderer.wrappedText(UI_12_FONT_ID, book.title.c_str(), textW, 2, EpdFontFamily::BOLD)) {
      if (ty + lh12 > textBottom) break;
      renderer.drawText(UI_12_FONT_ID, textX, ty, line.c_str(), true, EpdFontFamily::BOLD);
      ty += lh12;
    }
    if (!book.author.empty() && ty + lh10 <= textBottom) {
      renderer.drawText(UI_10_FONT_ID, textX, ty, renderer.truncatedText(UI_10_FONT_ID, book.author.c_str(), textW).c_str());
      ty += lh10;
    }
    // The chapter at the bottom of the column, over the progress line;
    // when there is no sentence to quote, the quote shows the chapter instead.
    const bool isLine = hasPlace && !place.line.empty();
    if (hasPlace && !place.chapter.empty() && (isLine || !fit.quote)) {
      auto lines = renderer.wrappedText(UI_10_FONT_ID, place.chapter.c_str(), textW, 2);
      while (!lines.empty() && textBottom - static_cast<int>(lines.size()) * lh10 < ty + lh10 / 2) lines.pop_back();
      int cy = textBottom - static_cast<int>(lines.size()) * lh10;
      for (const auto& line : lines) {
        renderer.drawText(UI_10_FONT_ID, textX, cy, line.c_str());
        cy += lh10;
      }
    }
    y += coverH;

    if (fit.quote) {
      // Where you stopped, as a pull quote: the last sentence before the
      // place, large, its opening quote hung in the margin.
      y += fit.step;
      const std::string where = hasPlace && fit.where ? dyadell_home::placeSentence(place) : std::string();
      const int whereH = where.empty() ? 0 : lh10 / 2 + lh10;
      const int limit = (fit.foot ? footTop - fit.step : hairY - mmToLogical(2.0f)) - whereH;
      const int maxLines = std::clamp((limit - y) / std::max(1, titleLh), 1, 4);
      std::string big = isLine ? place.line : hasPlace && !place.chapter.empty() ? place.chapter : book.title;
      std::string mark;
      if (isLine) {
        const size_t q = openingQuote(big);
        mark = q ? big.substr(0, q) : std::string("\xE2\x80\x9C");  // “
        big.erase(0, q);
      }
      big = last_line::fitTail(big, static_cast<size_t>(maxLines), [&](const std::string& text) {
        return renderer.wrappedText(titleFont, text.c_str(), width, maxLines + 1).size();
      });
      const auto lines = renderer.wrappedText(titleFont, big.c_str(), width, maxLines);
      // Centred in the space between the card and the foot.
      const int blockH = static_cast<int>(lines.size()) * titleLh + whereH;
      y += std::max(0, (limit + whereH - y - blockH) / 2);
      if (!mark.empty()) {
        const int markW = renderer.getTextWidth(titleFont, mark.c_str());
        renderer.drawText(titleFont, std::max(0, left - markW - 2), y, mark.c_str());
      }
      for (const auto& line : lines) {
        renderer.drawText(titleFont, left, y, line.c_str());
        y += titleLh;
      }
      if (!where.empty()) {
        y += lh10 / 2;
        renderer.drawText(UI_10_FONT_ID, left, y, renderer.truncatedText(UI_10_FONT_ID, where.c_str(), width).c_str());
        y += lh10;
      }
    }
  }

  // The pet stands on the hairline, clear of the foot's text and meter.
  petShown = false;
  const int pet = prefs().pet;
  if (pet && fit.foot) {
    // home_pet::pick places a sprite home_pet::WIDTH wide; this one is wider.
    home_pet::Ledge ledge{hairY, petLedgeLeft, petLedgeRight - (petWidth() - home_pet::WIDTH)};
    const auto spot = home_pet::pick(&ledge, 1, petSeed);
    if (spot.found) {
      if (petFrameFor != pet) {  // a visit, or a new pet chosen from its picker
        petFrame = home_pet::frameNow(pet);
        petFrameFor = pet;
      }
      drawPet(renderer, spot.x, hairY, petCell(), pet, petFrame, spot.flip);
      petShown = true;
      petX = spot.x;
      petY = hairY - petHeight();
    }
  }
}

// Dyadell's header on Home: the date as the title, the time on the breadcrumb
// line. Empty strings without a clock.
void kindleDyadellHomeHeaderText(std::string& title, std::string& time) {
  std::tm local{};
  if (!halClock.isAvailable() || !halClock.localTime(local)) {
    title = "Home.";
    time.clear();
    return;
  }
  title = dyadell_home::dateSentence(local);
  if (title.empty()) title = "Home.";
  char clock[12];
  time = halClock.formatTime(clock, sizeof(clock), SETTINGS.clockFormat == 1) ? clock : "";
}
