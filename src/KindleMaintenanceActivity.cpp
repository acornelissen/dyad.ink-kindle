// Kindle, bare system: Settings > System > Maintenance (see the header).

#include "KindleMaintenanceActivity.h"

#include <HalDisplay.h>
#include <Memory.h>

#include <cstdio>
#include <utility>

#include "KindleMaintAccess.h"
#include "MappedInputManager.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"

void kindleRequestBootStock();  // Kindle HAL (HalGPIO.cpp): exit with status 10

namespace fui = freeink::ui;

namespace {
// While connecting or turning off, the elapsed time on screen moves on every
// this many seconds, so the screen does not look stuck.
constexpr long kTickSec = 5;
}  // namespace

void KindleMaintenanceActivity::onEnter() {
  UiListActivity::onEnter();
  hasAccess = kindle_maint::available();
  rowCount = 0;
  auto add = [this](Row kind, const char* label) {
    rowKinds[rowCount] = kind;
    rowItems[rowCount] = freeink::ui::ListItem{};
    rowItems[rowCount].label = label;
    rowItems[rowCount].actionValue = static_cast<int16_t>(rowCount);
    ++rowCount;
  };
  accessRow = hasAccess ? rowCount : -1;
  if (hasAccess) add(Row::Access, "Maintenance access");
  add(Row::BootStock, "Boot stock Kindle");
}

void KindleMaintenanceActivity::loop() {
  UiListActivity::loop();
  if (!hasAccess) return;
  const kindle_maint::View v = kindle_maint::view();
  const bool busy = v.state == kindle_maint::State::Starting || v.state == kindle_maint::State::Stopping;
  const long tick = busy ? v.elapsedSec / kTickSec : -1;
  if (v.generation != shownGeneration || tick != shownTick) requestUpdate();
}

bool KindleMaintenanceActivity::preventAutoSleep() {
  if (!hasAccess) return false;
  const kindle_maint::State s = kindle_maint::view().state;
  return s != kindle_maint::State::Off && s != kindle_maint::State::Failed;
}

void KindleMaintenanceActivity::activateIndex(const int index) {
  nav.selected = index;
  app.clearTapFlash();
  if (index < 0 || index >= rowCount) return;
  if (rowKinds[index] == Row::Access) {
    switch (kindle_maint::view().state) {
      case kindle_maint::State::Off:
      case kindle_maint::State::Failed:
        confirmAccessOn();  // opens access: confirm first (turning off does not)
        break;
      case kindle_maint::State::Starting:  // a tap while connecting cancels
      case kindle_maint::State::On:
        kindle_maint::setOn(false);
        break;
      case kindle_maint::State::Stopping:
        break;
    }
    requestUpdate();
    return;
  }
  confirmBootStock();
}

void KindleMaintenanceActivity::confirmAccessOn() {
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(
      renderer, mappedInput, "Turn on maintenance access?",
      "The Kindle accepts maintenance logins on this network until you turn it off or it sleeps.", "Cancel",
      "Turn on");
  if (!confirm) return;
  startActivityForResult(std::move(confirm), [this](const ActivityResult& result) {
    if (result.isCancelled) return;
    // The state may have moved while the question showed; only Off or
    // Failed turn on, as a tap on the row would.
    const auto s = kindle_maint::view().state;
    if (s == kindle_maint::State::Off || s == kindle_maint::State::Failed) kindle_maint::setOn(true);
    requestUpdate();
  });
}

void KindleMaintenanceActivity::confirmBootStock() {
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, "Boot stock Kindle?",
                                                         "The Kindle restarts into Amazon's software.",
                                                         "Cancel", "Restart");
  if (!confirm) return;
  startActivityForResult(std::move(confirm), [this](const ActivityResult& result) {
    if (result.isCancelled) return;
    // Drawn under the render lock; kindleRequestBootStock() freezes the
    // panel before it is released, so the menu never repaints over it.
    // Maintenance access, if on, is turned off on the way out (simulator_main).
    RenderLock lock;
    const int top = (renderer.getScreenHeight() - renderer.getLineHeight(UI_10_FONT_ID)) / 2;
    renderer.clearScreen();
    renderer.drawCenteredText(UI_10_FONT_ID, top, "Restarting into the stock Kindle…", true,
                              EpdFontFamily::BOLD);
    renderer.displayBuffer(HalDisplay::FULL_REFRESH);
    kindleRequestBootStock();
  });
}

void KindleMaintenanceActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  if (hasAccess) {
    const kindle_maint::View v = kindle_maint::view();
    shownGeneration = v.generation;
    const bool busy = v.state == kindle_maint::State::Starting || v.state == kindle_maint::State::Stopping;
    shownTick = busy ? v.elapsedSec / kTickSec : -1;
    char text[160];
    text[0] = '\0';
    switch (v.state) {
      case kindle_maint::State::Off:
        break;
      case kindle_maint::State::Starting:
        if (v.elapsedSec >= kTickSec)
          snprintf(text, sizeof(text), "Connecting to Wi-Fi… %ld s", v.elapsedSec);
        else
          snprintf(text, sizeof(text), "Connecting to Wi-Fi…");
        break;
      case kindle_maint::State::On:
        // On screen only, never logged.
        if (v.port == 22)
          snprintf(text, sizeof(text), "On: ssh root@%s", v.address.c_str());
        else
          snprintf(text, sizeof(text), "On: ssh -p %d root@%s", v.port, v.address.c_str());
        break;
      case kindle_maint::State::Stopping:
        snprintf(text, sizeof(text), "Turning off…");
        break;
      case kindle_maint::State::Failed:
        snprintf(text, sizeof(text), "Failed: %s", v.reason.c_str());
        break;
    }
    accessSubtitle = text;
    rowItems[accessRow].subtitle = accessSubtitle.empty() ? nullptr : accessSubtitle.c_str();
    GUI.setCheckboxRow(rowItems[accessRow], v.state == kindle_maint::State::Starting || v.state == kindle_maint::State::On);
  }

  fui::ListProps props;
  props.items = rowItems;
  props.count = static_cast<uint16_t>(rowCount);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  props.labelText = mappedInput.hasTouch() ? screen.theme().bodyText : screen.theme().smallText;
  props.labelText.maxLines = 2;
  syncListViewport(screen, props);
  screen.list(props);
}
