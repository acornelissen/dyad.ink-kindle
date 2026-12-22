// Settings rows per Kindle (src/KindleSettingsRows.h).
// g++ -std=c++17 -Isrc tests/kindle_rows_test.cpp -o /tmp/krw && /tmp/krw

#include <cstdio>
#include <cstring>

#include "KindleSettingsRows.h"

using kindle_rows::Device;
using kindle_rows::Row;
using kindle_rows::shown;

static int failures = 0;
static void check(bool ok, const char* what) {
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    ++failures;
  }
}

int main() {
  Device framework;
  framework.network = true;
  check(shown(Row::FirmwareWifi, framework), "framework with network: firmware Wi-Fi networks");
  check(!shown(Row::PortWifi, framework), "framework: no port Wi-Fi row");
  check(!shown(Row::Maintenance, framework), "framework: no Maintenance access");
  check(shown(Row::Sync, framework) && shown(Row::Opds, framework) && shown(Row::Fonts, framework),
        "framework with network: Sync, OPDS, fonts");
  check(!shown(Row::Updates, framework), "no firmware update rows on a Kindle");
  check(shown(Row::PowerButton, framework), "power key reaches CrossPoint: power button settings");

  Device offline;  // CPK_NETWORK=0
  check(!shown(Row::FirmwareWifi, offline), "network off: no Wi-Fi networks");
  check(!shown(Row::Sync, offline) && !shown(Row::Opds, offline) && !shown(Row::Fonts, offline),
        "network off: Sync, OPDS and fonts hidden");
  check(shown(Row::Other, offline), "other rows stay");

  Device powerd = framework;
  powerd.powerdSleep = true;
  check(!shown(Row::PowerButton, powerd), "powerd owns sleep: power button settings hidden");

  Device bare;
  bare.bare = true;
  check(!shown(Row::FirmwareWifi, bare) && !shown(Row::PortWifi, bare), "bare, no helper: no Wi-Fi rows");
  check(!shown(Row::Maintenance, bare), "bare, no maintenance helper: hidden");
  bare.wifiHelper = true;
  bare.network = true;
  bare.maintHelper = true;
  check(shown(Row::PortWifi, bare), "bare with helper: port Wi-Fi");
  check(!shown(Row::FirmwareWifi, bare), "bare: never the firmware picker");
  check(shown(Row::Maintenance, bare), "bare with maintenance helper: Maintenance access");
  check(shown(Row::Sync, bare), "bare with network: Sync");

  // A helper flag without bare never shows the bare rows.
  Device odd = framework;
  odd.wifiHelper = odd.maintHelper = true;
  check(!shown(Row::PortWifi, odd) && !shown(Row::Maintenance, odd), "helpers count only when bare");

  check(kindle_rows::rowForKey("shortPwrBtn") == Row::PowerButton, "shortPwrBtn");
  check(kindle_rows::rowForKey("doublePwrBtn") == Row::PowerButton, "doublePwrBtn");
  check(kindle_rows::rowForKey("pwrBtnFootnoteBack") == Row::PowerButton, "pwrBtnFootnoteBack");
  check(kindle_rows::rowForKey("shortPwrBtnX") == Row::Other, "exact key match only");
  check(kindle_rows::rowForKey(nullptr) == Row::Other, "no key");

  // Controls > Page buttons only where page-turn keys exist.
  Device keys = framework;
  check(!shown(Row::PageButtons, framework), "no page keys: no Page buttons row");
  keys.pageKeys = true;
  check(shown(Row::PageButtons, keys), "page keys: Page buttons row");

  // Display rows under headings: Light, Sleep, Pages, Appearance.
  using kindle_rows::DisplayGroup;
  using kindle_rows::displayGroup;
  check(displayGroup("frontlightRestoreOnWake", false) == DisplayGroup::Light, "light: restore on wake");
  for (const char* k : {"sleepScreen", "sleepScreenCoverMode", "sleepScreenCoverFilter", "quickResumeSleepScreen",
                        "sleepTimeoutMinutes"})
    check(displayGroup(k, false) == DisplayGroup::Sleep, k);
  check(displayGroup("refreshFrequency", false) == DisplayGroup::Pages, "pages: refresh frequency");
  for (const char* k : {"uiTheme", "hideBatteryPercentage", "screenInverted"})
    check(displayGroup(k, false) == DisplayGroup::Appearance, k);
  check(displayGroup(nullptr, true) == DisplayGroup::Appearance, "UI font (an action) with appearance");
  check(displayGroup("somethingNew", false) == DisplayGroup::Other, "unknown upstream row: last group");
  check(displayGroup(nullptr, false) == DisplayGroup::Other, "other action: last group");
  check(DisplayGroup::Light < DisplayGroup::Sleep && DisplayGroup::Sleep < DisplayGroup::Pages &&
            DisplayGroup::Pages < DisplayGroup::Appearance && DisplayGroup::Appearance < DisplayGroup::Other,
        "group order");
  check(std::strcmp(kindle_rows::displayHeading(DisplayGroup::Sleep), "Sleep") == 0, "Sleep heading");
  check(kindle_rows::displayHeading(DisplayGroup::Other) == nullptr, "no heading for others");

  if (failures) return 1;
  std::printf("kindle_rows: all passed\n");
  return 0;
}
