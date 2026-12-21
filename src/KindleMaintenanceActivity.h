#pragma once
// Kindle, bare system: Settings > System > Maintenance (tools/build.py adds
// the row). Rows: "Wi-Fi networks" (the networks Maintenance access may
// join, through the CPK_WIFI_CMD helper; only when one is set and trusted,
// KindleWifi.h, KindleWifiActivity.h), "Maintenance access" (Wi-Fi + SSH
// through the CPK_MAINT_CMD helper; only when one is set and trusted,
// KindleMaint.h) and "Boot stock Kindle" (exit status 10,
// kindle_system::kBootStockExitStatus).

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

  void confirmBootStock();

  enum class Row { WifiNetworks, Access, BootStock };
  bool hasAccess = false;  // the "Maintenance access" row is shown (at accessRow)
  int accessRow = -1;
  int rowCount = 0;
  Row rowKinds[3]{};
  freeink::ui::ListItem rowItems[3]{};
  std::string accessSubtitle;
  // Written by the render task, read by the main loop.
  std::atomic<unsigned> shownGeneration{0};
  std::atomic<long> shownTick{-1};  // elapsed seconds / kTickSec last drawn while busy
};
