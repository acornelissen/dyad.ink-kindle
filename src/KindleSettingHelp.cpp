// Kindle: the help line under each Settings row (plan step 8). dyad.ink shows
// one sentence of help per setting on its second panel (SettingHelp.cpp,
// 3f272906); the Kindle has one screen, so the sentence is the row's second
// line. Rewritten for a touch Kindle; strings are STR_KINDLE_HELP_* in
// i18n/english-additions.yaml. A row with no entry has no second line.

#include <I18n.h>

#include <cstring>

#include "activities/settings/SettingsActivity.h"

namespace {

struct KeyHelp {
  const char* key;
  StrId help;
};

struct ActionHelp {
  SettingAction action;
  StrId help;
};

// Setting rows by their saved key.
constexpr KeyHelp kKeys[] = {
    // Display
    {"frontlightRestoreOnWake", StrId::STR_KINDLE_HELP_RESTORE_LIGHT},
    {"sleepScreen", StrId::STR_KINDLE_HELP_SLEEP_SCREEN},
    {"sleepScreenCoverMode", StrId::STR_KINDLE_HELP_COVER_MODE},
    {"sleepScreenCoverFilter", StrId::STR_KINDLE_HELP_COVER_FILTER},
    {"quickResumeSleepScreen", StrId::STR_KINDLE_HELP_QUICK_RESUME},
    {"sleepTimeoutMinutes", StrId::STR_KINDLE_HELP_TIME_TO_SLEEP},
    {"refreshFrequency", StrId::STR_KINDLE_HELP_REFRESH},
    {"hideBatteryPercentage", StrId::STR_KINDLE_HELP_HIDE_BATTERY},
    {"uiTheme", StrId::STR_KINDLE_HELP_UI_THEME},
    {"screenInverted", StrId::STR_KINDLE_HELP_NIGHT_MODE},
    // Reader
    {"orientation", StrId::STR_KINDLE_HELP_ORIENTATION},
    {"imageRendering", StrId::STR_KINDLE_HELP_IMAGES},
    {"readerMenuStyle", StrId::STR_KINDLE_HELP_READER_MENU_STYLE},
    {"vocabularyHistoryEnabled", StrId::STR_KINDLE_HELP_VOCABULARY},
    // Controls
    {"shortPwrBtn", StrId::STR_KINDLE_HELP_SHORT_POWER},
    {"doublePwrBtn", StrId::STR_KINDLE_HELP_DOUBLE_POWER},
    {"touchReaderControls", StrId::STR_KINDLE_HELP_TOUCH_CONTROLS},
    {"pageTurnGesture", StrId::STR_KINDLE_HELP_PAGE_TURN_GESTURE},
    {"previousPageGesture", StrId::STR_KINDLE_HELP_PREV_PAGE_GESTURE},
    {"tapForReaderMenu", StrId::STR_KINDLE_HELP_SHOW_READER_MENU},
    {"longPressButtonBehavior", StrId::STR_KINDLE_HELP_LONG_PRESS},
    // Library
    {"showHiddenFiles", StrId::STR_KINDLE_HELP_HIDDEN_FILES},
    {"showFileExtensions", StrId::STR_KINDLE_HELP_FILE_EXTENSIONS},
    {"libraryUseMetadata", StrId::STR_KINDLE_HELP_USE_METADATA},
    {"libraryRecentOpenedOnly", StrId::STR_KINDLE_HELP_RECENT_OPENED_ONLY},
    {"removeReadBooksFromRecents", StrId::STR_KINDLE_HELP_REMOVE_READ},
    {"moveFinishedToReadFolder", StrId::STR_KINDLE_HELP_MOVE_FINISHED},
    // Connectivity
    {"pluginsEnabled", StrId::STR_KINDLE_HELP_PLUGINS},
};

// Rows that open a screen or run something, by their action.
constexpr ActionHelp kActions[] = {
    {SettingAction::Language, StrId::STR_KINDLE_HELP_LANGUAGE},
    {SettingAction::KeyboardLayouts, StrId::STR_KINDLE_HELP_KEYBOARDS},
    {SettingAction::ClockSettings, StrId::STR_KINDLE_HELP_CLOCK},
    {SettingAction::About, StrId::STR_KINDLE_HELP_ABOUT},
    {SettingAction::UiFont, StrId::STR_KINDLE_HELP_UI_FONT},
    {SettingAction::TextSettings, StrId::STR_KINDLE_HELP_TEXT_SETTINGS},
    {SettingAction::DownloadFonts, StrId::STR_KINDLE_HELP_MANAGE_FONTS},
    {SettingAction::CustomiseStatusBar, StrId::STR_KINDLE_HELP_STATUS_BAR},
    {SettingAction::HomeButton, StrId::STR_KINDLE_HELP_TWO_FINGER_TAP},
    {SettingAction::ControlsPower, StrId::STR_KINDLE_HELP_POWER_BUTTON},
    {SettingAction::ControlsSide, StrId::STR_KINDLE_HELP_PAGE_BUTTONS},
    {SettingAction::ControlsTouch, StrId::STR_KINDLE_HELP_TAPS_AND_GESTURES},
    {SettingAction::RefreshLibrary, StrId::STR_KINDLE_HELP_REFRESH_LIBRARY},
    {SettingAction::ClearCache, StrId::STR_KINDLE_HELP_CLEAR_CACHE},
    {SettingAction::Network, StrId::STR_KINDLE_HELP_WIFI},
    {SettingAction::KindleWifi, StrId::STR_KINDLE_HELP_WIFI},
    {SettingAction::KOReaderSync, StrId::STR_KINDLE_HELP_SYNC},
    {SettingAction::OPDSBrowser, StrId::STR_KINDLE_HELP_OPDS},
    {SettingAction::Plugins, StrId::STR_KINDLE_HELP_PLUGINS},
    {SettingAction::KindleMaintenance, StrId::STR_KINDLE_HELP_MAINTENANCE},
    {SettingAction::KindleReadingGoal, StrId::STR_KINDLE_HELP_READING_GOAL},
    {SettingAction::KindleHomePet, StrId::STR_KINDLE_HELP_HOME_PET},
};

}  // namespace

// SettingsActivity::rebuildRowItems() patch (tools/build.py): the row's
// second line, or nullptr.
const char* kindleSettingHelp(const SettingInfo& s) {
  if (s.key) {
    for (const auto& row : kKeys) {
      if (std::strcmp(row.key, s.key) == 0) return I18N.get(row.help);
    }
    return nullptr;
  }
  if (s.action == SettingAction::None) return nullptr;
  for (const auto& row : kActions) {
    if (row.action == s.action) return I18N.get(row.help);
  }
  return nullptr;
}
