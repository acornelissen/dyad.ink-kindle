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

// The card's cover: 40% of the tile, 20 to 50 mm, so a large panel fills its
// tile rather than leaving a gap over the rows.
int coverHeight() {
  const int tile = UITheme::getInstance().getMetrics().homeCoverTileHeight;
  return std::clamp(tile * 2 / 5, std::max(60, mmToLogical(20.0f)), mmToLogical(50.0f));
}

int titleFontId() { return kindleDyadellTitleFontId() != 0 ? kindleDyadellTitleFontId() : NOTOSANS_18_FONT_ID; }

// What fits the tile; a small panel's tile is short. In order: the cover
// shrinks (to three title lines), the gaps tighten, the page line under
// where you stopped goes, today's reading goes, where you stopped goes.
// Today's reading is counted as two lines whatever it says, so the cover's
// size (and its thumbnail) does not change with it.
struct Fit {
  int coverH;
  int readGap, cardGap, placeGap;
  bool reading, place, where;
};

Fit fitTile(const GfxRenderer& renderer, const int tileH) {
  const int lh10 = renderer.getLineHeight(UI_10_FONT_ID);
  const int minCover = renderer.getLineHeight(UI_12_FONT_ID) * 3;
  const int labelLh = renderer.getLineHeight(kindleDyadellLabelFontId());
  const int titleLh = renderer.getLineHeight(titleFontId());
  const int room = tileH - mmToLogical(2.0f);
  const Fit tries[] = {
      {0, mmToLogical(4.0f), mmToLogical(6.0f), mmToLogical(3.0f), true, true, true},
      {0, mmToLogical(2.0f), mmToLogical(3.0f), mmToLogical(1.5f), true, true, true},
      {0, mmToLogical(2.0f), mmToLogical(3.0f), mmToLogical(1.5f), true, true, false},
      {0, mmToLogical(2.0f), mmToLogical(3.0f), mmToLogical(1.5f), false, true, false},
      {0, mmToLogical(2.0f), mmToLogical(3.0f), mmToLogical(1.5f), false, false, false},
  };
  for (Fit f : tries) {
    const int fixed = (f.reading ? 2 * lh10 + f.readGap : 0) + f.cardGap +
                      (f.place ? labelLh + labelLh / 3 + f.placeGap + titleLh + (f.where ? lh10 + lh10 / 2 : 0) : 0);
    if (fixed + minCover <= room) {
      f.coverH = std::min(coverHeight(), room - fixed);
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
  w = std::max<int>(home_pet::WIDTH, minSize);
  h = std::max<int>(home_pet::HEIGHT, minSize);
  x = petX + home_pet::WIDTH / 2 - w / 2;
  y = petY + home_pet::HEIGHT / 2 - h / 2;
  return true;
}

int kindleDyadellHomeCoverHeight(const GfxRenderer& renderer) {
  return fitTile(renderer, UITheme::getInstance().getMetrics().homeCoverTileHeight).coverH;
}

namespace {

// The tracked capitals label with a rule after it, as a group heading.
int drawLabel(const GfxRenderer& renderer, const int left, const int right, const int y, const char* text,
              int& labelEnd) {
  const int font = kindleDyadellLabelFontId();
  const std::string caps = dyadellCaps(text);
  renderer.drawText(font, left, y, caps.c_str(), true, EpdFontFamily::REGULAR, BidiUtils::BidiBaseDir::AUTO,
                    DYADELL_LABEL_TRACKING);
  // Tracking adds at most DYADELL_LABEL_TRACKING a byte: an over-estimate.
  labelEnd = left + renderer.getTextWidth(font, caps.c_str()) + DYADELL_LABEL_TRACKING * static_cast<int>(caps.size());
  const int lh = renderer.getLineHeight(font);
  const int ruleY = kindle_geometry::crispFloor(y + lh + lh / 3);
  renderer.fillRect(left, ruleY, right - left, kindle_geometry::crispPx(1), true);
  return ruleY;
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
  const int gap = mmToLogical(2.0f);
  home_pet::Ledge ledges[3];
  int ledgeCount = 0;

  const Fit fit = fitTile(renderer, rect.height);
  const auto readingLines = renderer.wrappedText(
      UI_10_FONT_ID, dyadell_home::readingSentence(minutesToday(), prefs().goalMinutes).c_str(), width, 2);
  const int titleFont = titleFontId();
  const int titleLh = renderer.getLineHeight(titleFont);
  const int coverH = fit.coverH;

  int y = rect.y + gap;
  if (fit.reading) {
    for (const auto& line : readingLines) {
      renderer.drawText(UI_10_FONT_ID, left, y, line.c_str());
      y += lh10;
    }
    y += fit.readGap;
  }

  if (books.empty()) {
    for (const auto& line : renderer.wrappedText(
             UI_12_FONT_ID, "No book open yet. Library and Browse files find the books on this Kindle.", width, 4)) {
      renderer.drawText(UI_12_FONT_ID, left, y, line.c_str());
      y += lh12;
    }
  } else {
    const RecentBook& book = books.front();
    dyadell_home::Place place;
    const bool hasPlace = dyadell_home::parsePlace(readSmall(kPlacePath), place) && place.path == book.path;

    // The book card: the cover, and beside it what it is and how far in.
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
    if (!drawn) BaseTheme::drawCoverPlaceholder(renderer, Rect{left, y, coverW, coverH});
    renderer.drawRect(left, y, coverW, coverH, true);
    if (selectorIndex == 0) {  // focused by the keys: Dyadell's bar
      const int bar = kindle_geometry::crispPx(4);
      renderer.fillRect(left - bar - mmToLogical(1.5f), y, bar, coverH, true);
    }

    const int textX = left + coverW + mmToLogical(4.0f);
    const int textW = right - textX;
    // Beside the cover, what fits above the progress line: the title (its
    // first line always), the author, the chapter.
    const int barH = kindle_geometry::crispPx(6);
    const int textBottom = y + coverH - (progress >= 0 ? barH + lh10 + lh10 / 4 : 0);
    int ty = y;
    for (const auto& line : renderer.wrappedText(UI_12_FONT_ID, book.title.c_str(), textW, 2, EpdFontFamily::BOLD)) {
      if (ty > y && ty + lh12 > textBottom) break;
      renderer.drawText(UI_12_FONT_ID, textX, ty, line.c_str(), true, EpdFontFamily::BOLD);
      ty += lh12;
    }
    if (!book.author.empty() && ty + lh10 <= textBottom) {
      renderer.drawText(UI_10_FONT_ID, textX, ty, renderer.truncatedText(UI_10_FONT_ID, book.author.c_str(), textW).c_str());
      ty += lh10;
    }
    if (hasPlace && !place.chapter.empty()) {
      ty += lh10 / 3;
      for (const auto& line : renderer.wrappedText(UI_10_FONT_ID, place.chapter.c_str(), textW, 2)) {
        if (ty + lh10 > textBottom) break;
        renderer.drawText(UI_10_FONT_ID, textX, ty, line.c_str());
        ty += lh10;
      }
    }
    if (progress >= 0) {
      // "34%" over a bar along the cover's foot.
      const int barY = kindle_geometry::crispFloor(y + coverH - barH);
      const std::string pct = std::to_string(std::min(progress, 100)) + "%";
      renderer.drawText(UI_10_FONT_ID, textX, barY - lh10 - lh10 / 4, pct.c_str(), true, EpdFontFamily::BOLD);
      renderer.drawRect(textX, barY, textW, barH, true);
      renderer.fillRect(textX, barY, textW * std::clamp(progress, 0, 100) / 100, barH, true);
    }
    y += coverH + fit.cardGap;

    if (fit.place) {
      // Where you stopped: the last sentence before the place, set large.
      int labelEnd = left;
      const int ruleY = drawLabel(renderer, left, right, y, "Where you stopped", labelEnd);
      ledges[ledgeCount++] = home_pet::Ledge{ruleY, labelEnd + mmToLogical(3.0f), right};
      y = ruleY + fit.placeGap;
      const std::string where = hasPlace && fit.where ? dyadell_home::placeSentence(place) : std::string();
      const int whereH = where.empty() ? 0 : lh10 / 2 + lh10;
      const int maxLines = std::clamp((bottom - y - whereH) / std::max(1, titleLh), 1, 6);
      std::string big = hasPlace && !place.line.empty()      ? place.line
                        : hasPlace && !place.chapter.empty() ? place.chapter
                                                             : book.title;
      big = last_line::fitTail(big, static_cast<size_t>(maxLines), [&](const std::string& text) {
        return renderer.wrappedText(titleFont, text.c_str(), width, maxLines + 1).size();
      });
      for (const auto& line : renderer.wrappedText(titleFont, big.c_str(), width, maxLines)) {
        renderer.drawText(titleFont, left, y, line.c_str());
        y += titleLh;
      }
      if (!where.empty()) {
        y += lh10 / 2;
        for (const auto& line : renderer.wrappedText(UI_10_FONT_ID, where.c_str(), width, 2)) {
          if (y + lh10 > bottom) break;
          renderer.drawText(UI_10_FONT_ID, left, y, line.c_str());
          y += lh10;
        }
      }
    }
  }

  // Under the last row, when the screen has room for the pet there.
  const auto& m = UITheme::getInstance().getMetrics();
  const int rowsBottom = bottom + m.homeMenuTopOffset + 5 * (m.menuRowHeight + m.menuSpacing);
  const int floor = renderer.getScreenHeight() - mmToLogical(3.0f);
  if (floor - home_pet::HEIGHT - mmToLogical(2.0f) >= rowsBottom) {
    ledges[ledgeCount++] = home_pet::Ledge{floor, left, right};
  }
  // And at the foot of the tile, when the text left room above it.
  if (bottom - home_pet::HEIGHT - mmToLogical(2.0f) >= y) ledges[ledgeCount++] = home_pet::Ledge{bottom, left, right};

  petShown = false;
  const int pet = prefs().pet;
  if (pet) {
    const auto spot = home_pet::pick(ledges, ledgeCount, petSeed);
    if (spot.found) {
      if (petFrameFor != pet) {  // a visit, or a new pet chosen from its picker
        petFrame = home_pet::frameNow(pet);
        petFrameFor = pet;
      }
      home_pet::draw(renderer, spot, pet, petFrame);
      petShown = true;
      petX = spot.x;
      petY = spot.y - home_pet::HEIGHT;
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
