#pragma once
// Kindle: Dyadell, dyad.ink's theme (dyad.ink src/components/themes/dyadell/,
// 04994b31), redrawn for one touch panel (plan step 12, docs/navigation-
// plan.md "Optimised for the Kindle panel"). Lyra's shapes with square
// corners and a bar beside the focused row; a header with the screen you
// came from as a breadcrumb over the title, the battery on the breadcrumb's
// line and a rule under it; popups with a black border and a hard shadow.
// Sizes are in millimetres (kindle_geometry::mmToLogical), rules and bars
// on whole panel pixels (crispPx). On touch the breadcrumb is the Back
// button (HeaderBackTapTarget), sized for a finger.
// UI_THEME value 4 (Cover Grid's, which this port removed) selects it:
// CrossPointSettings::KINDLE_DYADELL, the default for new settings files.

#include <FreeInkUICore.h>

#include "components/themes/lyra/LyraTheme.h"

class KindleDyadellTheme : public LyraTheme {
 public:
  // Built once from LyraMetrics and the panel's zoom.
  static const ThemeMetrics& metrics();

  void drawHeader(const GfxRenderer& renderer, Rect rect, const char* title, const char* subtitle = nullptr,
                  bool backButton = true) const override;
  void drawSubHeader(const GfxRenderer& renderer, Rect rect, const char* label,
                     const char* rightLabel = nullptr) const override;
  Rect drawPopup(const GfxRenderer& renderer, const char* message) const override;
  // Home's rows: Lyra's rows and icons with no fill, the focused row marked
  // by the bar and a bold label, as in every list.
  void drawButtonMenu(GfxRenderer& renderer, Rect rect, int buttonCount, int selectedIndex,
                      const std::function<std::string(int index)>& buttonLabel,
                      const std::function<UIIcon(int index)>& rowIcon) const override;

  // Home's tile (KindleDyadellHome.cpp): today's reading, the book card,
  // where you stopped and the Home pet. The cover thumb is the card's size.
  void drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                           int selectorIndex, bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                           std::function<bool()> storeCoverBuffer, int progress) const override;
  int homeCoverThumbHeight(const GfxRenderer&) const override;

  // The next header's title is a name (a folder, a book, a catalogue), so
  // it takes no full stop. One header only.
  static void nextTitleIsName();

  // A calm full page for something that went wrong (dyad.ink): the header
  // with `title` as its sentence, then `body` saying what to do. The caller
  // clears the screen first and displays it after.
  static void drawMessagePage(const GfxRenderer& renderer, const char* title, const char* body);

  // The page margin, the same on both sides.
  static int margin();
};

// UIThemeTokens.h patch: touch targets and rows at least 9 mm in every
// theme (KindleTouch.h), then Dyadell's list tokens (group labels in
// capitals), which other themes do not get.
void kindleThemeTokens(freeink::ui::ThemeTokens& tokens);
