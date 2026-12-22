#pragma once
// Kindle: which Settings rows this Kindle shows. A row that could only fail
// or do nothing here is hidden: tools/build.py routes the firmware's
// isHiddenOnDevice() (setting rows) and SettingsActivity's addAction (action
// rows) through kindle_rows::shown(). The rule is pure, for
// tests/kindle_rows_test.cpp; current() reads the device (KindleSettingsRows.cpp).

#include <cstring>
#include <initializer_list>

namespace kindle_rows {

struct Device {
  bool bare = false;         // no Amazon framework (kindle_system::bare)
  bool network = false;      // outgoing network allowed (kindle_net::networkAllowed)
  bool wifiHelper = false;   // bare with a trusted CPK_WIFI_CMD (kindle_wifi::available)
  bool maintHelper = false;  // bare with a trusted CPK_MAINT_CMD (kindle_maint::available)
  bool powerdSleep = false;  // powerd owns sleep: no power key reaches CrossPoint
  bool pageKeys = false;     // page-turn keys found (kindle_input::hasPageKeys)
};

enum class Row {
  FirmwareWifi,  // Connectivity > Wi-Fi networks (the firmware's picker)
  PortWifi,      // Connectivity > Wi-Fi (bare: KindleWifiActivity)
  Sync,          // Connectivity > CrossPoint Sync (KOReader sync)
  Opds,          // Connectivity > OPDS servers
  Fonts,         // Reader > Manage fonts (downloads)
  Updates,       // System > Check for updates, SD card firmware update
  Maintenance,   // Connectivity > Maintenance access (bare)
  PowerButton,   // Controls > Power button settings
  PageButtons,   // Controls > Page buttons (the firmware's Side buttons)
  Other,         // everything else: shown as upstream decides
};

inline bool shown(Row row, const Device& d) {
  switch (row) {
    case Row::FirmwareWifi:
      return !d.bare && d.network;  // bare joins through the port's helper only
    case Row::PortWifi:
      return d.bare && d.wifiHelper;
    case Row::Sync:
    case Row::Opds:
    case Row::Fonts:
      return d.network;
    case Row::Updates:
      return false;  // the firmware's OTA and SD update flash an ESP32, not a Kindle
    case Row::Maintenance:
      return d.bare && d.maintHelper;
    case Row::PowerButton:
      return !d.powerdSleep;
    case Row::PageButtons:
      return d.pageKeys;
    case Row::Other:
      return true;
  }
  return true;
}

// Setting rows by key: the power button's settings (the keys of the
// firmware's Controls > Power button group); nullptr or others = Other.
inline Row rowForKey(const char* key) {
  if (!key) return Row::Other;
  for (const char* k : {"shortPwrBtn", "doublePwrBtn", "pwrBtnFootnoteBack"}) {
    if (std::strcmp(key, k) == 0) return Row::PowerButton;
  }
  return Row::Other;
}

// Settings > Display under headings, in this order; an unknown upstream row
// goes last, with no heading. `uiFontAction`: the UI font row (an action,
// no key), which sits with the theme.
enum class DisplayGroup { Light, Sleep, Pages, Appearance, Other };

inline DisplayGroup displayGroup(const char* key, bool uiFontAction) {
  if (uiFontAction) return DisplayGroup::Appearance;
  if (!key) return DisplayGroup::Other;
  const auto is = [key](std::initializer_list<const char*> keys) {
    for (const char* k : keys)
      if (std::strcmp(key, k) == 0) return true;
    return false;
  };
  if (is({"frontlightRestoreOnWake"})) return DisplayGroup::Light;
  if (is({"sleepScreen", "sleepScreenCoverMode", "sleepScreenCoverFilter", "quickResumeSleepScreen",
          "sleepTimeoutMinutes"}))
    return DisplayGroup::Sleep;
  if (is({"refreshFrequency"})) return DisplayGroup::Pages;
  if (is({"uiTheme", "hideBatteryPercentage", "screenInverted"})) return DisplayGroup::Appearance;
  return DisplayGroup::Other;
}

inline const char* displayHeading(DisplayGroup g) {
  switch (g) {
    case DisplayGroup::Light:
      return "Light";
    case DisplayGroup::Sleep:
      return "Sleep";
    case DisplayGroup::Pages:
      return "Pages";
    case DisplayGroup::Appearance:
      return "Appearance";
    case DisplayGroup::Other:
      break;
  }
  return nullptr;
}

Device current();

}  // namespace kindle_rows
