// Kindle: the Home pet picker (see the header). Words from dyad.ink's
// english.yaml (04994b31), with "cover" read as "Home".

#include "KindlePetPickerActivity.h"

#include <FreeInkUICore.h>
#include <I18n.h>

#include <algorithm>
#include <string>

#include "KindleDyadellHome.h"
#include "KindleGeometry.h"
#include "KindleTouch.h"
#include "components/UITheme.h"
#include "dyadink/PetFacing.h"
#include "fontIds.h"

// KindleDyadellHome.cpp
int kindleHomePet();
void kindleHomeSetPet(int character);
const pet_stats::Stats* kindleHomePetStats();
int kindleHomePetMood(int character);
int32_t kindleHomeToday();

namespace fui = freeink::ui;
using kindle_geometry::mmToLogical;

namespace {

struct PetWords {
  const char* name;
  const char* kind;
  const char* hours;
  const char* move[2];
  const char* moveText[2];
  const char* flavour;
};

const PetWords kWords[] = {
    {"Howard",
     "Duck. Punctual, fussy, brisk.",
     "Up at 6:00 sharp. In bed by 21:30.",
     {"Pocket watch", "Brisk patrol"},
     {"Checks the time every waking hour, on the hour. Keeps your best goal streak.",
      "Paces up and down, briskly, and counts the days you read."},
     "Howard has never once been late, and would like you to know it."},
    {"Bernard",
     "Cat. Aloof, sleepy, quietly proud.",
     "Up around 9:00. In bed by 23:30. Naps whenever he can.",
     {"Sit on it", "Night owl"},
     {"Sits on whatever you are reading, and counts the pages you turn with him.",
      "Keeps late hours, and notes the hour you read most."},
     "Bernard does not mind whether you read. He just sits on the page."},
    {"Benny",
     "Bookworm. Greedy, bookish, a little smug.",
     "Up at 10:00, if pressed. Last to bed, at 23:45.",
     {"Page muncher", "Second helpings"},
     {"Eats every page you turn with him, and keeps count.",
      "Never full. Counts every page you have read with any pet."},
     "Benny has eaten his way through a great many books. He says he read them too."},
};
static_assert(sizeof(kWords) / sizeof(kWords[0]) == pet_stats::CHARACTERS, "words for each pet");

const char* const kRowNames[] = {"No pet", "Howard", "Bernard", "Benny"};
const char* const kMoods[] = {"Mopey", "Peckish", "Content", "Delighted"};

int cardFrame(const int mood) {
  switch (mood) {
    case PET_MOOD_DELIGHTED:
      return PET_FRAME_READ;
    case PET_MOOD_PECKISH:
      return PET_FRAME_LOOK;
    case PET_MOOD_MOPEY:
      return PET_FRAME_SULK;
    default:
      return PET_FRAME_STAND;
  }
}

void moveFigures(const int character, const pet_stats::Stats& s, std::string& first, std::string& second) {
  switch (character) {
    case PET_HOWARD:
      first = std::to_string(s.bestStreak);
      second = std::to_string(s.daysRead);
      break;
    case PET_BERNARD: {
      first = std::to_string(s.pets[character - 1].pages);
      const int hour = pet_stats::favouriteHour(s);
      char text[8];
      snprintf(text, sizeof(text), "%02d:00", hour);
      second = hour >= 0 ? text : "-";
      break;
    }
    default:
      first = std::to_string(s.pets[character - 1].pages);
      second = std::to_string(s.pages);
      break;
  }
}

void drawPet(const GfxRenderer& renderer, const int character, const int frame, const int x, const int y,
             const int cell) {
  const uint8_t* shape = pet_facing::sprite(character, frame, false);
  const uint8_t* ink = shape + PET_PLANE_BYTES;
  for (int row = 0; row < PET_ROWS; ++row) {
    for (int col = 0; col < PET_COLS; ++col) {
      const int byte = row * PET_ROW_BYTES + col / 8;
      const uint8_t bit = static_cast<uint8_t>(0x80 >> (col % 8));
      if (!(shape[byte] & bit)) continue;
      renderer.fillRect(x + col * cell, y + row * cell, cell, cell, (ink[byte] & bit) != 0);
    }
  }
}

// Text, and a figure flush right.
void figureLine(const GfxRenderer& renderer, const int left, const int right, const int y, const char* text,
                const std::string& figure, const EpdFontFamily::Style style) {
  renderer.drawText(UI_10_FONT_ID, left, y, text, true, style);
  if (figure.empty()) return;
  const int w = renderer.getTextWidth(UI_10_FONT_ID, figure.c_str(), EpdFontFamily::BOLD);
  renderer.drawText(UI_10_FONT_ID, right - w, y, figure.c_str(), true, EpdFontFamily::BOLD);
}

}  // namespace

void KindlePetPickerActivity::onEnter() {
  UiListActivity::onEnter();
  nav.selected = std::clamp(kindleHomePet(), 0, kRows - 1);
  buildRows();
}

void KindlePetPickerActivity::buildRows() {
  const int chosen = kindleHomePet();
  for (int i = 0; i < kRows; ++i) {
    rowItems[i] = fui::ListItem{};
    rowItems[i].label = kRowNames[i];
    rowItems[i].value = i == chosen ? "Chosen" : nullptr;
    rowItems[i].actionValue = static_cast<int16_t>(i);
  }
}

void KindlePetPickerActivity::activateIndex(const int index) {
  if (index < 0 || index >= kRows) return;
  nav.selected = index;
  app.clearTapFlash();
  kindleHomeSetPet(index);  // saves, and adopts the pet on its first day
  buildRows();
  requestUpdate();
}

void KindlePetPickerActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int top = metrics.topPadding + metrics.headerHeight;
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(top), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  fui::ListProps props;
  props.items = rowItems;
  props.count = static_cast<uint16_t>(kRows);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  props.labelText = mappedInput.hasTouch() ? screen.theme().bodyText : screen.theme().smallText;
  props.labelText.maxLines = 1;
  syncListViewport(screen, props);
  screen.list(props);
  // Where the card starts: under the four rows (each at least the touch target).
  const int rowH = std::max<int>(metrics.listRowHeight, kindle_touch::minTouchSize());
  listBottom = top + metrics.verticalSpacing + kRows * rowH;
}

// The focused pet's card, under the list.
void KindlePetPickerActivity::drawFooter() {
  const int focused = nav.selected;
  const int left = std::max(mmToLogical(5.0f), 24);
  const int right = renderer.getScreenWidth() - left;
  const int width = right - left;
  const int lh = renderer.getLineHeight(UI_10_FONT_ID);
  const int bottom = renderer.getScreenHeight() - UITheme::getInstance().getMetrics().buttonHintsHeight;
  int y = listBottom + mmToLogical(4.0f);
  const auto wrapped = [&](const char* text, const int maxLines) {
    for (const auto& line : renderer.wrappedText(UI_10_FONT_ID, text, width, maxLines)) {
      if (y + lh > bottom) return;
      renderer.drawText(UI_10_FONT_ID, left, y, line.c_str());
      y += lh;
    }
  };
  if (!pet_stats::isPet(focused)) {
    wrapped("Nothing walks about on Home.", 2);
    UiListActivity::drawFooter();
    return;
  }

  const PetWords& words = kWords[focused - 1];
  const pet_stats::Stats* stats = kindleHomePetStats();
  const pet_stats::Pet* pet = stats ? &stats->pets[focused - 1] : nullptr;
  const bool known = pet && pet->adoptedDay != pet_stats::NO_DAY;
  const int mood = focused == kindleHomePet() ? kindleHomePetMood(focused) : -1;
  const int rule = kindle_geometry::crispPx(1);

  // Name and level.
  renderer.drawText(UI_12_FONT_ID, left, y, words.name, true, EpdFontFamily::BOLD);
  char level[16];
  snprintf(level, sizeof(level), "Level %d", known ? pet_stats::level(*pet) : 1);
  const int levelW = renderer.getTextWidth(UI_12_FONT_ID, level, EpdFontFamily::BOLD);
  renderer.drawText(UI_12_FONT_ID, right - levelW, y, level, true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(UI_12_FONT_ID);

  // The portrait beside the kind and hours.
  const int cell = std::max(2, mmToLogical(1.0f) / 2);  // about 0.5 mm a cell: a 9 mm pet
  const int portraitW = PET_COLS * cell;
  const int portraitH = PET_ROWS * cell;
  drawPet(renderer, focused, mood >= 0 ? cardFrame(mood) : PET_FRAME_STAND, left, y + lh / 3, cell);
  renderer.fillRect(left, y + lh / 3 + portraitH, portraitW, rule, true);
  const int textX = left + portraitW + mmToLogical(4.0f);
  const int textW = right - textX;
  int ty = y;
  for (const char* text : {words.kind, words.hours}) {
    for (const auto& line : renderer.wrappedText(UI_10_FONT_ID, text, textW, 3)) {
      renderer.drawText(UI_10_FONT_ID, textX, ty, line.c_str());
      ty += lh;
    }
  }
  y = std::max(ty, y + lh / 3 + portraitH + rule) + lh / 2;

  // The two moves, each with what it counted once chosen.
  std::string figures[2];
  if (known) moveFigures(focused, *stats, figures[0], figures[1]);
  for (int m = 0; m < 2 && y + 2 * lh <= bottom; ++m) {
    renderer.fillRect(left, y, width, rule, true);
    y += lh / 3;
    figureLine(renderer, left, right, y, words.move[m], figures[m], EpdFontFamily::BOLD);
    y += lh;
    wrapped(words.moveText[m], 2);
    y += lh / 4;
  }
  if (y + lh <= bottom) {
    renderer.fillRect(left, y, width, kindle_geometry::crispPx(2), true);
    y += lh / 2;
  }
  if (known && y + 2 * lh <= bottom) {
    const int days = pet_stats::daysTogether(*pet, kindleHomeToday());
    char together[40];
    snprintf(together, sizeof(together), days == 1 ? "Together 1 day" : "Together %d days", days);
    figureLine(renderer, left, right, y, together, mood >= 0 ? kMoods[std::clamp(mood, 0, 3)] : std::string(),
               EpdFontFamily::REGULAR);
    y += lh;
    figureLine(renderer, left, right, y, "Read together", dyadell_home::hoursMinutes(pet->seconds),
               EpdFontFamily::REGULAR);
  } else if (!known) {
    wrapped(words.flavour, 2);
  }
  UiListActivity::drawFooter();
}
