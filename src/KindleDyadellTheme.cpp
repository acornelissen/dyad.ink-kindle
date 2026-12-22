// Kindle: Dyadell for the Kindle panel (see KindleDyadellTheme.h). Drawing
// adapted from dyad.ink's DyadellTheme.cpp (04994b31): its two-panel margins
// (48/28 px), hint tab and Archivo faces are replaced by one symmetric
// margin in millimetres; the Archivo faces come from KindleDyadellFonts.h.

#include "KindleDyadellTheme.h"

#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>

#include <algorithm>
#include <string>

#include "CrossPointSettings.h"
#include "KindleDyadellFonts.h"
#include "KindleGeometry.h"
#include "KindleTouch.h"
#include "components/HeaderBackTapTarget.h"
#include "components/UITheme.h"
#include "dyadink/Breadcrumbs.h"
#include "dyadink/DyadellFonts.h"
#include "fontIds.h"

// KindleDyadellHome.cpp: Home's tile, its header text and its cover size.
void kindleDyadellHomeDraw(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& books, int selectorIndex,
                           int progress);
void kindleDyadellHomeHeaderText(std::string& title, std::string& time);
int kindleDyadellHomeCoverHeight(const GfxRenderer& renderer);

namespace {

using kindle_geometry::crispPx;
using kindle_geometry::mmToLogical;

constexpr int kSidePadding = 20;  // text inside a row; the margin minus this is the row inset
bool titleIsName = false;

bool dyadellActive() { return SETTINGS.uiTheme == CrossPointSettings::KINDLE_DYADELL; }

// Archivo's light title face, or Noto Sans 18 before the faces are swapped in.
int titleFont() {
  const int id = kindleDyadellTitleFontId();
  return id != 0 ? id : NOTOSANS_18_FONT_ID;
}

bool endsInPunctuation(const std::string& text) {
  if (text.empty()) return true;
  const char last = text.back();
  return last == '.' || last == '?' || last == '!' || last == ':' ||
         (text.size() >= 3 && text.compare(text.size() - 3, 3, "\xE2\x80\xA6") == 0);  // …
}

}  // namespace

int KindleDyadellTheme::margin() { return std::max(kSidePadding, mmToLogical(4.5f)); }

const ThemeMetrics& KindleDyadellTheme::metrics() {
  static const ThemeMetrics values = [] {
    ThemeMetrics v = LyraMetrics::values;
    // Breadcrumb line, title line and rule; at least the fonts' height on the
    // Scribe, where 11 mm is fewer logical pixels.
    v.headerHeight = std::max(mmToLogical(13.0f), 88);
    v.listTitleBold = false;  // rows regular; the focused one bold (Bar)
    v.headerSidePadding = margin();
    v.listRowRadius = 0;
    v.listInset = std::max(0, margin() - kSidePadding);
    v.listSidePadding = kSidePadding;
    v.listSelectionStyle = static_cast<int>(freeink::ui::SelectionStyle::Bar);
    v.popupCornerRadius = 0;
    v.popupTextInverted = true;  // a square popup is white inside: black text
    v.popupFrameThickness = crispPx(2);
    v.controlRadius = 0;
    v.sheetRadius = 0;
    v.capsuleRadius = 0;
    // Home (KindleDyadellHome.cpp): the header with the date, then a tile as
    // tall as the panel leaves over the five rows (each at least the touch
    // target), then the rows. The logical portrait height is the buffer's
    // landscape width.
    v.homeTopPadding = v.topPadding + v.headerHeight;
    v.homeMenuTopOffset = mmToLogical(2.0f);
    const int rowPitch = std::max<int>(v.menuRowHeight, kindle_touch::minTouchSize()) + v.menuSpacing;
    const int screenH = kindle_geometry::get().width;
    v.homeCoverTileHeight =
        std::max(LyraMetrics::values.homeCoverTileHeight,
                 screenH - v.homeTopPadding - v.homeMenuTopOffset - 5 * rowPitch - mmToLogical(4.0f));
    return v;
  }();
  return values;
}

void KindleDyadellTheme::drawRecentBookCover(GfxRenderer& renderer, const Rect rect,
                                             const std::vector<RecentBook>& recentBooks, const int selectorIndex,
                                             bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                                             std::function<bool()>, const int progress) const {
  // Drawn whole each time: no stored snapshot (the tile is most of the page).
  coverRendered = false;
  coverBufferStored = false;
  bufferRestored = false;
  kindleDyadellHomeDraw(renderer, rect, recentBooks, selectorIndex, progress);
}

int KindleDyadellTheme::homeCoverThumbHeight(const GfxRenderer& renderer) const {
  return kindleDyadellHomeCoverHeight(renderer);
}

void kindleThemeTokens(freeink::ui::ThemeTokens& tokens) {
  // Every theme: touch targets and list rows at least 9 mm (KindleTouch.h;
  // the device context's minTouchSize is raised in FreeInkUIGfxRenderer.h).
  tokens.minTouchSize = kindle_touch::atLeastTarget(tokens.minTouchSize);
  tokens.rowHeight = kindle_touch::atLeastTarget(tokens.rowHeight);
  tokens.listMinRowHeight = kindle_touch::atLeastTarget(tokens.listMinRowHeight);
  tokens.listTouchMinRowHeight = kindle_touch::atLeastTarget(tokens.listTouchMinRowHeight);
  // A tap in a gap between targets (6-8 px) goes to the nearest one (SDK patch).
  freeink::ui::touchGapSlop = static_cast<int16_t>(mmToLogical(1.5f));
  if (!dyadellActive()) return;
  tokens.listHeaderCaps = true;  // group labels in tracked capitals (SDK patch)
}

void KindleDyadellTheme::nextTitleIsName() { titleIsName = true; }

void KindleDyadellTheme::drawHeader(const GfxRenderer& renderer, const Rect rect, const char* title,
                                    const char* subtitle, const bool backButton) const {
  HeaderBackTapTarget::clear();
  const bool name = titleIsName;
  titleIsName = false;
  if (title) breadcrumbs::noteTitle(title);  // Home draws an untitled band
  // The top row (the breadcrumb, the time, the battery) in the body face:
  // the label face read too small at arm's length. Its two ends match.
  const int kCrumbFont = UI_10_FONT_ID;
  const int kLabelFont = kindleDyadellLabelFontId();
  const int kTitleFont = titleFont();

  const int left = margin();
  const int right = renderer.getScreenWidth() - margin();
  const int crumbH = renderer.getLineHeight(kCrumbFont);
  const int titleH = renderer.getLineHeight(kTitleFont);
  const int crumbAsc = renderer.getFontAscenderSize(kCrumbFont);
  const int rule = crispPx(1);
  // The two lines sit low in the band, just above the rule; the space over
  // them keeps the breadcrumb off the panel's edge.
  const int ruleY = kindle_geometry::crispFloor(rect.y + rect.height - rule);
  const int content = crumbH + crumbH / 4 + titleH;
  const int crumbY = std::max(rect.y, ruleY - content - crumbH / 3);
  const int titleY = crumbY + crumbH + crumbH / 4;

  // At the row's right, as a phone's status bar: the time on Home, then the
  // percentage, a bolt while charging, and the battery outlined lightly so
  // it does not outweigh the left end.
  const uint16_t pct = std::min<uint16_t>(powerManager.getBatteryPercentage(), 100);
  const std::string pctText = std::to_string(pct) + "%";
  const int stroke = std::max(1, crispPx(1) / 2);
  const int glyphH = std::max(10, crumbAsc * 4 / 5);
  const int nubW = std::max(stroke * 2, glyphH / 6);
  const int glyphW = glyphH * 9 / 5;
  const int glyphX = right - glyphW - nubW;
  const int glyphY = crumbY + crumbAsc - glyphH;
  renderer.drawRect(glyphX, glyphY, glyphW, glyphH, stroke, true);
  renderer.fillRect(glyphX + glyphW, glyphY + glyphH / 3, nubW, glyphH - 2 * (glyphH / 3), true);
  const int inset = stroke * 3;
  const int fillMax = glyphW - 2 * inset;
  int fillW = pct * fillMax / 100;
  if (pct > 0) fillW = std::max(fillW, stroke * 2);
  renderer.fillRect(glyphX + inset, glyphY + inset, fillW, glyphH - 2 * inset, true);
  int statusLeft = glyphX - mmToLogical(1.5f);
  if (gpio.isUsbConnected()) {
    const int bh = glyphH, bw = std::max(5, bh / 2);
    const int bx = statusLeft - bw, by = glyphY;
    const int xs[6] = {bx + bw * 3 / 5, bx, bx + bw / 2, bx + bw * 2 / 5, bx + bw, bx + bw / 2};
    const int ys[6] = {by, by + bh * 3 / 5, by + bh * 3 / 5, by + bh, by + bh * 2 / 5, by + bh * 2 / 5};
    renderer.fillPolygon(xs, ys, 6, true);
    statusLeft = bx - mmToLogical(1.0f);
  }
  statusLeft -= renderer.getTextWidth(kCrumbFont, pctText.c_str());
  renderer.drawText(kCrumbFont, statusLeft, crumbY, pctText.c_str());

  if (!title && !backButton) {
    // Home: the time before the battery, the date alone as the title.
    std::string date, time;
    kindleDyadellHomeHeaderText(date, time);
    if (!time.empty()) {
      // A small black dot between the time and the battery, at the
      // figures' middle, a 2 mm gap each side.
      const int gap = mmToLogical(2.0f);
      const int dot = std::max(5, crispPx((crumbAsc + 2) / 5));
      const int dotX = statusLeft - gap - dot;
      const int dotY = crumbY + crumbAsc - glyphH / 2 - dot / 2;
      renderer.fillRect(dotX, dotY, dot, dot, true);
      statusLeft = dotX - gap - renderer.getTextWidth(kCrumbFont, time.c_str());
      renderer.drawText(kCrumbFont, statusLeft, crumbY, time.c_str());
    }
    renderer.drawText(kTitleFont, left, titleY, renderer.truncatedText(kTitleFont, date.c_str(), right - left).c_str());
    renderer.fillRect(left, ruleY, right - left, rule, true);
    return;
  }
  if (!title) return;

  // The screen Back returns to, as "‹ Settings". On touch it is the Back
  // button: the tap area reaches the screen's edge and is at least 9 mm tall.
  const std::string& parent = breadcrumbs::parent();
  if (backButton && !parent.empty()) {
    std::string crumb = parent;
    if (crumb.rfind("\xC2\xAB ", 0) == 0) crumb.erase(0, 3);  // a back label's "« "
    // Tracked capitals as dyad.ink; on touch a chevron says the crumb is a
    // button. It is drawn, capital-high, with the label's stroke: the font's
    // "‹" is a 5x7 px speck (docs/dyadell-type-audit.md).
    crumb = dyadellCaps(crumb);
    int textX = left;
    if (gpio.hasTouch()) {
      const int base = crumbY + renderer.getFontAscenderSize(kCrumbFont);
      const int capH = (renderer.getFontAscenderSize(kCrumbFont) * 3 + 2) / 4;
      // Two 45-degree arms as one filled shape; the label's stem (2-3 px)
      // measured across the arm is about 1.4x that horizontally.
      const int w = capH / 2;
      const int stroke = std::max(2, (capH + 1) / 4);
      const int h = (stroke * 141 + 50) / 100;
      const int mid = base - capH / 2;
      const int xs[6] = {left, left + w, left + w + h, left + h, left + w + h, left + w};
      const int ys[6] = {mid, base - capH, base - capH, mid, base, base};
      renderer.fillPolygon(xs, ys, 6);
      textX = left + w + h + capH;
    }
    const std::string fitted = renderer.truncatedText(kCrumbFont, crumb.c_str(), statusLeft - 16 - textX);
    renderer.drawText(kCrumbFont, textX, crumbY, fitted.c_str(), true, EpdFontFamily::REGULAR,
                      BidiUtils::BidiBaseDir::AUTO, DYADELL_LABEL_TRACKING);
    if (gpio.hasTouch()) {
      // Tracking adds DYADELL_LABEL_TRACKING after each byte at most: an
      // over-estimate widens the tap area a little, never narrows it.
      const int crumbW = (textX - left) + renderer.getTextWidth(kCrumbFont, fitted.c_str()) +
                         DYADELL_LABEL_TRACKING * static_cast<int>(fitted.size());
      const int tapH = std::max(mmToLogical(9.0f), crumbH);
      const int tapY = std::max(0, crumbY + crumbH / 2 - tapH / 2);
      HeaderBackTapTarget::set(0, tapY, left + crumbW + mmToLogical(4.0f), tapH);
    }
  }

  int titleRight = right;
  if (subtitle && subtitle[0]) {
    const int subW = renderer.getTextWidth(kLabelFont, subtitle);
    renderer.drawText(kLabelFont, right - subW, titleY + titleH - renderer.getLineHeight(kLabelFont), subtitle);
    titleRight = right - subW - 16;
  }
  // A sentence with a full stop, as dyad.ink; a name (a folder, a book, a
  // catalogue) as it is.
  std::string text = title;
  if (!name && !endsInPunctuation(text)) text += '.';
  renderer.drawText(kTitleFont, left, titleY,
                    renderer.truncatedText(kTitleFont, text.c_str(), titleRight - left).c_str());

  // The rule closes the header at its band's bottom edge.
  renderer.fillRect(left, ruleY, right - left, rule, true);
}

void KindleDyadellTheme::drawSubHeader(const GfxRenderer& renderer, const Rect rect, const char* label,
                                       const char* rightLabel) const {
  const int left = margin();
  const int right = renderer.getScreenWidth() - margin();
  const int textY = rect.y + (rect.height - renderer.getLineHeight(UI_10_FONT_ID)) / 2;
  int labelRight = right;
  if (rightLabel && rightLabel[0]) {
    const std::string text = renderer.truncatedText(UI_10_FONT_ID, rightLabel, (right - left) / 2);
    const int width = renderer.getTextWidth(UI_10_FONT_ID, text.c_str());
    renderer.drawText(UI_10_FONT_ID, right - width, textY, text.c_str());
    labelRight = right - width - 16;
  }
  if (label && labelRight > left) {
    renderer.drawText(UI_10_FONT_ID, left, textY,
                      renderer.truncatedText(UI_10_FONT_ID, label, labelRight - left).c_str());
  }
}

Rect KindleDyadellTheme::drawPopup(const GfxRenderer& renderer, const char* message) const {
  // Square, a black border and a hard black shadow down and to the right:
  // solid ink scales cleanly, where a dithered grey shadow would blur.
  const int border = crispPx(2);
  const int shadow = crispPx(4);
  const auto& m = metrics();
  const auto style = m.popupTextBold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  const int textWidth = renderer.getTextWidth(UI_12_FONT_ID, message, style);
  const int w = textWidth + m.popupMarginX * 2;
  const int h = renderer.getLineHeight(UI_12_FONT_ID) + m.popupMarginY * 2;
  const int x = (renderer.getScreenWidth() - w) / 2;
  const int y = static_cast<int>(renderer.getScreenHeight() * m.popupTopOffsetRatio);

  renderer.fillRect(x - border + shadow, y - border + shadow, w + border * 2, h + border * 2, true);
  renderer.fillRect(x - border, y - border, w + border * 2, h + border * 2, true);
  renderer.fillRect(x, y, w, h, false);
  renderer.drawText(UI_12_FONT_ID, x + (w - textWidth) / 2, y + m.popupMarginY + m.popupTextBaselineOffsetY, message,
                    true, style);
  renderer.displayBuffer();
  return Rect{x, y, w, h};
}

void KindleDyadellTheme::drawButtonMenu(GfxRenderer& renderer, const Rect rect, const int buttonCount,
                                        const int selectedIndex,
                                        const std::function<std::string(int index)>& buttonLabel,
                                        const std::function<UIIcon(int index)>& rowIcon) const {
  LyraTheme::drawButtonMenu(renderer, rect, buttonCount, -1, buttonLabel, rowIcon);
  if (selectedIndex < 0 || selectedIndex >= buttonCount) return;
  // LyraTheme::drawButtonMenu's geometry (LyraTheme.cpp: label 16 px into
  // the tile, after a 32 px icon and 10 px).
  const auto& lyra = LyraMetrics::values;
  // Row height and spacing as LyraTheme draws them: the adjusted metrics
  // (at least 9 mm, KindleTouch.cpp; build.py patches LyraTheme.cpp too).
  const auto& rows = UITheme::getInstance().getMetrics();
  const int tileX = rect.x + lyra.contentSidePadding;
  const int tileY = rect.y + selectedIndex * (rows.menuRowHeight + rows.menuSpacing);
  const int tileW = rect.width - lyra.contentSidePadding * 2;
  const int textX = tileX + 16 + (rowIcon ? 32 + 10 : 0);
  const int lineH = renderer.getLineHeight(UI_12_FONT_ID);
  const int textY = tileY + (rows.menuRowHeight - lineH) / 2;
  const int bar = crispPx(4);
  const int barH = std::max(lineH, rows.menuRowHeight - 8);
  renderer.fillRect(tileX, tileY + (rows.menuRowHeight - barH) / 2, bar, barH, true);
  renderer.fillRect(textX, tileY, tileX + tileW - textX, rows.menuRowHeight, false);
  renderer.drawText(UI_12_FONT_ID, textX, textY, buttonLabel(selectedIndex).c_str(), true, EpdFontFamily::BOLD);
}

void KindleDyadellTheme::drawMessagePage(const GfxRenderer& renderer, const char* title, const char* body) {
  const auto& m = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, m.topPadding, renderer.getScreenWidth(), m.headerHeight}, title);
  if (!body) return;
  const int left = margin();
  const int width = renderer.getScreenWidth() - 2 * left;
  int y = m.topPadding + m.headerHeight + mmToLogical(3.0f);
  const int line = renderer.getLineHeight(UI_12_FONT_ID) + 4;
  for (const auto& text : renderer.wrappedText(UI_12_FONT_ID, body, width, 10)) {
    renderer.drawText(UI_12_FONT_ID, left, y, text.c_str());
    y += line;
  }
}
