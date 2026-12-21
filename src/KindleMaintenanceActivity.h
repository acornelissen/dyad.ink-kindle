#pragma once
// Kindle, bare system: Settings > System > Maintenance (tools/build.py adds
// the row, only when CPK_MAINT_CMD names a trusted helper, KindleMaint.h).
// One row: "Maintenance access" (Wi-Fi + SSH through that helper). Boot
// stock Kindle is Home > Power > "Exit to Kindle" (KindlePowerActivity.h).
// The saved Wi-Fi networks are Settings > "Wi-Fi" (KindleWifiActivity.h).

#include <GfxRenderer.h>

#include <atomic>
#include <string>

#include "activities/UiListActivity.h"

class MappedInputManager;

class KindleMaintenanceActivity final : public UiListActivity {
 public:
  KindleMaintenanceActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("KindleMaintenance", renderer, mappedInput) {}

  void onEnter() override;
  void loop() override;
  // As the file transfer screen: no auto sleep while access is on or changing
  // on this screen (the power button and the cover still sleep, turning it off).
  bool preventAutoSleep() override;

 private:
  int listCount() const override { return rowCount; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override { return "Maintenance"; }

  void confirmAccessOn();

  enum class Row { Access };
  bool hasAccess = false;  // the "Maintenance access" row is shown (at accessRow)
  int accessRow = -1;
  int rowCount = 0;
  Row rowKinds[2]{};
  freeink::ui::ListItem rowItems[2]{};
  std::string accessSubtitle;
  // Written by the render task, read by the main loop.
  std::atomic<unsigned> shownGeneration{0};
  std::atomic<long> shownTick{-1};  // elapsed seconds / kTickSec last drawn while busy
};
