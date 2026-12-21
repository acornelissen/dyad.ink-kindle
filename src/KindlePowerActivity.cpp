// Kindle: Home > "Power" (see the header).

#include "KindlePowerActivity.h"

#include <HalDisplay.h>
#include <Memory.h>

#include <utility>

#include "MappedInputManager.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"

// Kindle HAL (HalGPIO.cpp) and port files.
bool kindleBare();
bool kindleRestartKindle();                         // bare and CPK_KINDLE_RESTART=1
void kindleRequestSleep();                          // the main loop sleeps next frame
void kindleRequestRestart();                        // bare
void kindleRequestExit();                           // framework
void kindleRequestBootStock();                      // bare: exit with status 10
void kindleShowKindleRestartAndExit(GfxRenderer&);  // KindleRestartKindle.cpp

namespace fui = freeink::ui;

void KindlePowerActivity::onEnter() {
  UiListActivity::onEnter();
  const bool bare = kindleBare();
  rowCount = 0;
  auto add = [this](Row kind, const char* label, const char* subtitle) {
    rowKinds[rowCount] = kind;
    rowItems[rowCount] = fui::ListItem{};
    rowItems[rowCount].label = label;
    rowItems[rowCount].subtitle = subtitle;
    rowItems[rowCount].actionValue = static_cast<int16_t>(rowCount);
    ++rowCount;
  };
  add(Row::Sleep, "Sleep", nullptr);
  if (bare) add(Row::Restart, "Restart CrossPoint", "Your reading position is saved");
  if (bare && kindleRestartKindle()) add(Row::RestartKindle, "Restart Kindle", "Takes about a minute");
  add(Row::Exit, "Exit to Kindle",
      bare ? "The Kindle restarts into Amazon's software" : "Back to the Kindle home screen");
}

void KindlePowerActivity::activateIndex(const int index) {
  nav.selected = index;
  app.clearTapFlash();
  if (index < 0 || index >= rowCount) return;
  switch (rowKinds[index]) {
    case Row::Sleep:
      kindleRequestSleep();
      return;
    case Row::Restart:
      confirmRestart();
      return;
    case Row::RestartKindle:
      confirmRestartKindle();
      return;
    case Row::Exit:
      confirmExit();
      return;
  }
}

void KindlePowerActivity::confirmRestart() {
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(
      renderer, mappedInput, "Restart CrossPoint?",
      "CrossPoint closes and starts again. Your reading position is saved.", "Cancel", "Restart");
  if (!confirm) return;
  startActivityForResult(std::move(confirm), [](const ActivityResult& result) {
    if (result.isCancelled) return;
    kindleRequestRestart();
  });
}

void KindlePowerActivity::confirmRestartKindle() {
  // The caller handles exit status 13.
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(
      renderer, mappedInput, "Restart the Kindle?",
      "The Kindle restarts and comes back to CrossPoint. This takes about a minute.", "Cancel", "Restart");
  if (!confirm) return;
  startActivityForResult(std::move(confirm), [this](const ActivityResult& result) {
    if (result.isCancelled) return;
    kindleShowKindleRestartAndExit(renderer);
  });
}

void KindlePowerActivity::confirmExit() {
  const bool bare = kindleBare();
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(
      renderer, mappedInput, "Exit to Kindle?",
      bare ? "The Kindle restarts into Amazon's software. Your reading position is saved."
           : "Go back to the Kindle home screen. Your reading position is saved.",
      "Cancel", "Exit");
  if (!confirm) return;
  startActivityForResult(std::move(confirm), [this, bare](const ActivityResult& result) {
    if (result.isCancelled) return;
    if (!bare) {
      kindleRequestExit();
      return;
    }
    // Drawn under the render lock; kindleRequestBootStock() freezes the
    // panel before it is released, so the menu never repaints over it.
    // Maintenance access, if on, is turned off on the way out (simulator_main).
    RenderLock lock;
    const int top = (renderer.getScreenHeight() - renderer.getLineHeight(UI_10_FONT_ID)) / 2;
    renderer.clearScreen();
    renderer.drawCenteredText(UI_10_FONT_ID, top, "Restarting into the stock Kindle…", true, EpdFontFamily::BOLD);
    renderer.displayBuffer(HalDisplay::FULL_REFRESH);
    kindleRequestBootStock();
  });
}

void KindlePowerActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  fui::ListProps props;
  props.items = rowItems;
  props.count = static_cast<uint16_t>(rowCount);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;
  props.labelText = mappedInput.hasTouch() ? screen.theme().bodyText : screen.theme().smallText;
  props.labelText.maxLines = 2;
  syncListViewport(screen, props);
  screen.list(props);
}
