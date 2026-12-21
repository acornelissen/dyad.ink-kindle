#pragma once
// Kindle: Home > "Power" (tools/build.py adds the row, last on Home in both
// modes). The commands that leave or restart CrossPoint, in one place:
//   Sleep               always; the same sleep as the power button
//   Restart CrossPoint  bare (exit status 11 with CPK_RESTART_EXIT=1)
//   Restart Kindle      bare and CPK_KINDLE_RESTART=1 (exit status 13)
//   Exit to Kindle      framework: back to the Kindle home screen;
//                       bare: Boot stock Kindle (exit status 10)
// Every row but Sleep asks first.

#include <GfxRenderer.h>

#include "activities/UiListActivity.h"

class MappedInputManager;

class KindlePowerActivity final : public UiListActivity {
 public:
  KindlePowerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("KindlePower", renderer, mappedInput) {}

  void onEnter() override;

 private:
  int listCount() const override { return rowCount; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override { return "Power"; }

  void confirmRestart();
  void confirmRestartKindle();
  void confirmExit();

  enum class Row { Sleep, Restart, RestartKindle, Exit };
  int rowCount = 0;
  Row rowKinds[4]{};
  freeink::ui::ListItem rowItems[4]{};
};
