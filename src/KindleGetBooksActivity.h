#pragma once
// Kindle: Home > "Get books" (plan step 5). Every way to bring books in, by
// device (rules in KindleGetBooks.h, tested): Catalogues (OPDS), Plugins,
// Wi-Fi transfer, Calibre, USB transfer, or a line saying how when none
// applies. Wi-Fi transfer and Calibre open the firmware's web server screen
// straight in that mode (kindleTakeWebStartMode), so its server start and
// stop path, and the port's File transfer hooks, stay as they are.

#include <GfxRenderer.h>

#include "KindleGetBooks.h"
#include "activities/UiListActivity.h"

class MappedInputManager;

class KindleGetBooksActivity final : public UiListActivity {
 public:
  KindleGetBooksActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("KindleGetBooks", renderer, mappedInput) {}

  void onEnter() override;

 private:
  int listCount() const override { return rowCount; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override { return "Get books"; }

  void confirmUsbTransfer();

  int rowCount = 0;
  kindle_get_books::Row rowKinds[kindle_get_books::kMaxRows]{};
  freeink::ui::ListItem rowItems[kindle_get_books::kMaxRows]{};
};

// The mode CrossPointWebServerActivity opens in, once: a NetworkMode value,
// or -1 for its own mode picker. Set by Get books just before it opens.
int kindleTakeWebStartMode();
