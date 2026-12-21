#pragma once
// Kindle, bare system: Settings > "Wi-Fi" (a top-level Settings entry,
// SettingsListActivity patched in tools/build.py; shown only when
// CPK_WIFI_CMD names a trusted helper; KindleWifi.h has the contract). Scans
// through the helper, lists saved networks in range, saved ones not in range
// and the others; a tap on a new network adds it (secured: the on-screen
// keyboard asks for the password, which goes to the helper's stdin and is
// then wiped; open: after a confirmation), a tap on a saved one forgets it
// (after a confirmation). These are the networks the reader's own link
// (KindleLink.h) and Maintenance access join; while one of them uses Wi-Fi
// the helper may refuse with "Wi-Fi is in use", shown as any other reason.
//
// One helper run at a time, started and polled from the main loop (never
// blocking it). Leaving the screen (Back, Home, sleep) kills a run still
// going, whole process group; kindle_wifi::stopHelper() does the same before
// exit and restart. The password is never stored in this activity: the
// keyboard's result is turned into the helper's stdin text and both are
// wiped (see onPassword()).

#include <GfxRenderer.h>

#include <string>
#include <vector>

#include "KindleWifi.h"
#include "activities/UiListActivity.h"

class MappedInputManager;

class KindleWifiActivity final : public UiListActivity {
 public:
  KindleWifiActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : UiListActivity("KindleWifi", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  // No auto sleep while a helper runs (as the Maintenance screen while
  // access is changing); the power button and the cover still sleep.
  bool preventAutoSleep() override;

 private:
  enum class Busy { None, Scanning, Joining, Forgetting, Refreshing };

  int listCount() const override { return static_cast<int>(items.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  const char* headerTitle() const override { return "Wi-Fi"; }

  void startScan();
  // Starts the next helper run of the current step; false = could not.
  bool launch(kindle_wifi::Op op, std::string& input);
  void finished(const kindle_wifi::Result& r);
  void askPassword(const std::string& ssid);
  void onPassword(std::string& password, const std::string& ssid);
  void confirmJoinOpen(const std::string& ssid);
  void confirmForget(const std::string& ssid);
  void startAdd(const std::string& ssid, std::string& password);
  void startForget(const std::string& ssid);
  bool maintenanceAccessBusy();
  // Rebuilds rows and list items from saved + lastScan and the status line.
  // Takes the render lock.
  void rebuild();
  void setStatus(const std::string& text);

  // Main loop only.
  Busy busy = Busy::None;
  long busySinceMs = 0;
  kindle_wifi::Op pendingNext = kindle_wifi::Op::List;  // Scanning: scan after list
  bool hasPendingNext = false;
  std::string firstFailure;  // Scanning: list failed, scan still runs
  std::string targetName;    // Joining/Forgetting: shown name, for the status line

  // Read by the render task; written by the main loop under the render lock.
  std::vector<std::string> saved;
  std::vector<kindle_wifi::Network> lastScan;
  bool scanned = false;
  std::vector<kindle_wifi::Row> rows;
  std::vector<std::string> labels, subtitles, values;
  std::vector<freeink::ui::ListItem> items;  // [status row] rows... "Scan again"
  int firstRowItem = 0;                      // items index of rows[0]
  std::string status;   // the last outcome ("Saved", "Failed: ..."), main loop
  std::string shownStatus;  // what the status row shows (status, or the busy line)
  long builtTick = -1;  // elapsed seconds / kTickSec in the busy line last built
};
