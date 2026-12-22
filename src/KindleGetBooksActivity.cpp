// Kindle: Home > "Get books" (see the header).

#include "KindleGetBooksActivity.h"

#include <Memory.h>

#include <utility>

#include "CrossPointSettings.h"
#include "KindleNet.h"
#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/network/NetworkModeSelectionActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/UITheme.h"

// Kindle HAL (HalGPIO.cpp) and port files.
bool kindleUsbTransfer();                           // bare and CPK_USB_TRANSFER=1
void kindleShowUsbTransferAndExit(GfxRenderer&);  // KindleUsbTransfer.cpp

namespace fui = freeink::ui;
using kindle_get_books::Row;

namespace {
int webStartMode = -1;

void openWebServer(const NetworkMode mode) {
  webStartMode = static_cast<int>(mode);
  activityManager.goToFileTransfer();
}
}  // namespace

int kindleTakeWebStartMode() {
  const int mode = webStartMode;
  webStartMode = -1;
  return mode;
}

void KindleGetBooksActivity::onEnter() {
  UiListActivity::onEnter();
  kindle_get_books::Device d;
  d.network = kindle_net::networkAllowed();
  d.servers = kindle_net::serversAllowed();
  d.plugins = SETTINGS.pluginsEnabled != 0;
  d.usbTransfer = kindleUsbTransfer();
  rowCount = kindle_get_books::rows(d, rowKinds);
  for (int i = 0; i < rowCount; ++i) {
    auto& item = rowItems[i];
    item = fui::ListItem{};
    item.actionValue = static_cast<int16_t>(i);
    switch (rowKinds[i]) {
      case Row::Catalogues:
        item.label = "Catalogues";
        item.subtitle = "Browse and download from OPDS catalogues";
        break;
      case Row::Plugins:
        item.label = "Plugins";
        item.subtitle = "Books and tools from plugins";
        break;
      case Row::WifiTransfer:
        item.label = "Wi-Fi transfer";
        item.subtitle = "Upload from a browser on the same Wi-Fi";
        break;
      case Row::Calibre:
        item.label = "Calibre";
        item.subtitle = "Send books from Calibre on your computer";
        break;
      case Row::UsbTransfer:
        item.label = "USB transfer";
        item.subtitle = "Copy books from a computer over USB";
        break;
      case Row::Empty:
        item.label = "No way to get books here";
        item.subtitle = "Wi-Fi is not set up. Add books from the stock Kindle: Power > Exit to Kindle";
        break;
    }
  }
}

void KindleGetBooksActivity::activateIndex(const int index) {
  nav.selected = index;
  app.clearTapFlash();
  if (index < 0 || index >= rowCount) return;
  switch (rowKinds[index]) {
    case Row::Catalogues:
      activityManager.goToBrowser();
      return;
    case Row::Plugins:
      activityManager.goToPlugins();
      return;
    case Row::WifiTransfer:
      openWebServer(NetworkMode::JOIN_NETWORK);
      return;
    case Row::Calibre:
      openWebServer(NetworkMode::CONNECT_CALIBRE);
      return;
    case Row::UsbTransfer:
      confirmUsbTransfer();
      return;
    case Row::Empty:
      return;
  }
}

void KindleGetBooksActivity::confirmUsbTransfer() {
  // Bare with CPK_USB_TRANSFER=1 only (was a Home row up to plan step 5).
  auto confirm = makeUniqueNoThrow<ConfirmationActivity>(
      renderer, mappedInput, "USB transfer?",
      "The reader stops. The Kindle restarts by itself when the computer ejects it.", "Cancel", "Continue");
  if (!confirm) return;
  startActivityForResult(std::move(confirm), [this](const ActivityResult& result) {
    if (result.isCancelled) return;
    kindleShowUsbTransferAndExit(renderer);
  });
}

void KindleGetBooksActivity::buildScreen(UiScreen& screen) {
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
