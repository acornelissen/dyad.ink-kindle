#!/usr/bin/env python3
"""Build CrossPoint Reader for the Kindle Paperwhite 3 without PlatformIO.

The firmware normally builds the desktop simulator with PlatformIO's "native"
platform. This script compiles the same source set (firmware src/, lib/, the
FreeInk SDK libraries the simulator uses, and this repo's host HAL) with an ARM
cross compiler and links one static binary.

Usage:
  tools/build.py --firmware ../crosspoint-reader --deps ../deps \\
                 --sysroot ~/kindle-sysroot --tc ~/kindle-tc/kindle- [-j N]

  --deps     folder holding ArduinoJson (v7.4.2), AnimatedGIF and QRCode checkouts
  --sysroot  include/{fbink.h,openssl/} and lib/{libfbink.a,libssl.a,libcrypto.a}
  --tc       prefix of the compiler wrappers: <tc>cc, <tc>c++, <tc>ar
"""

import argparse
import hashlib
import concurrent.futures as futures
import os
import shlex
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent  # crosspoint-kindle

DEFINES = [
    "SIMULATOR",
    "CROSSPOINT_KINDLE_PW3",
    "SIMULATOR_DEVICE_METALIO_EINK4_PLUS",
    "FREEINK_DEVICE_METALIO_EINK4_PLUS=1",
    "BOARD_HAS_PSRAM",
    # FreeType's auto-hinter, as the device firmware's platformio.ini [base]
    # has it (the simulator leaves it out): TtfEpdFont asks for Auto hinting
    # so stems of the TTF/OTF book fonts survive its 50% ink threshold, and
    # without the module it logs "Auto hinting unavailable" and draws unhinted.
    "FREEINK_FONT_ENABLE_AUTOHINT=1",
    # CFF outlines (PostScript-flavoured .otf, as most fonts embedded in EPUBs
    # are), also as the device build: links FreeType's cff, psaux, pshinter
    # and psnames modules, which are otherwise compiled empty.
    "FREEINK_FONT_ENABLE_CFF=1",
    "CROSSPOINT_SIMULATOR_PROJECT_WEBSERVER",
    "ENABLE_SERIAL_LOG",
    "LOG_LEVEL=2",
    "EINK_DISPLAY_SINGLE_BUFFER_MODE=1",
    "MINIZ_NO_ZLIB_COMPATIBLE_NAMES=1",
    "XML_GE=0",
    "XML_CONTEXT_BYTES=1024",
    "USE_UTF8_LONG_NAMES=1",
    "PNG_MAX_BUFFERED_PIXELS=16416",
    "DISABLE_FS_H_WARNING=1",
    "DESTRUCTOR_CLOSES_FILE=1",
    "ARDUINOJSON_ENABLE_ARDUINO_STRING=1",
    "PLATFORMIO=60118",
]

# Firmware files the simulator excludes (firmware update paths).
SRC_EXCLUDE = {
    "network/FirmwareFlasher.cpp",
    "network/OtaBootSwitch.cpp",
    "network/OtaUpdater.cpp",
    "platform/skip_efuse_blk_check.c",
    "platform/S31NimbleMemory.cpp",
}

# Every change this port makes to the firmware itself, as exact text edits:
# file -> [(old, new)]. The build compiles from build/fw, a hard-link mirror of
# the firmware checkout in which only these files are real (edited) copies, so
# the checkout itself is never modified. If the firmware changes and an `old`
# string no longer matches, the build stops and names the file (pinned
# firmware revision: see tools/setup.sh). Injected code is marked "Kindle".
SOURCE_PATCHES = {
    "src/activities/UiTabListActivity.cpp": [
        # Dyadell (dyad.ink 776ab55d): tabs with no grey band or pill; the active tab
        # underlined, thicker while the tabs have the focus; the rule on the page's
        # margins. Sizes in whole panel pixels (KindleGeometry.h).
        ('#include "components/UITheme.h"\n',
         '#include "components/UITheme.h"\n'
         '#include "KindleDyadellTheme.h"  // Kindle\n'
         '#include "KindleGeometry.h"     // Kindle\n'),
        ('  // Focus/flash states keep the pill instead of falling back to an unset\n'
         '  // (blank) style.\n',
         '  const bool dyadell = metrics.listSelectionStyle == static_cast<int>(fui::SelectionStyle::Bar);  // Kindle\n'
         '  if (dyadell) {\n'
         '    tabStyles.selected = tabStyles.normal;\n'
         '    tabProps.selectedUnderline = static_cast<uint8_t>(kindle_geometry::crispPx(tabsFocused ? 4 : 2));\n'
         '  }\n'
         '  // Focus/flash states keep the pill instead of falling back to an unset\n'
         '  // (blank) style.\n'),
        ('  if (tabsFocused && !metrics.tabPillFullSlot) {\n',
         '  if (tabsFocused && !metrics.tabPillFullSlot && !dyadell) {  // Kindle: no band under Dyadell\n'),
        ('  screen.target().fill(fui::Rect{tabRect.x, static_cast<int16_t>(tabRect.bottom() - divider), tabRect.width, divider},\n'
         '                       fui::Paint::solid(fui::Color::Black));\n',
         "  if (dyadell) {  // Kindle: the header rule's margins and thickness\n"
         '    const int rule = kindle_geometry::crispPx(1);\n'
         '    const int margin = KindleDyadellTheme::margin();\n'
         '    screen.target().fill(fui::Rect{static_cast<int16_t>(margin), static_cast<int16_t>(tabRect.bottom() - rule),\n'
         '                                   static_cast<int16_t>(renderer.getScreenWidth() - 2 * margin), static_cast<int16_t>(rule)},\n'
         '                         fui::Paint::solid(fui::Color::Black));\n'
         '  } else {\n'
         '    screen.target().fill(fui::Rect{tabRect.x, static_cast<int16_t>(tabRect.bottom() - divider), tabRect.width, divider},\n'
         '                         fui::Paint::solid(fui::Color::Black));\n'
         '  }\n'),
        # Tabs at least 9 mm tall (src/KindleTouch.h).
        ('constexpr int16_t TOUCH_TAB_BAR_HEIGHT = 50;\n',
         'constexpr kindle_touch::Px TOUCH_TAB_BAR_HEIGHT{50};  // Kindle: at least 9 mm\n'),
        ('#include "components/UITheme.h"\n',
         '#include "components/UITheme.h"\n#include "KindleTouch.h"  // Kindle\n'),
    ],
    # Tap flash (src/KindleScreen.h flash): a release on a control shows it
    # inverted, quickly, before its action runs (the user's choice: a flash
    # on release, no touch-down highlight).
    "src/components/UiAppHost.cpp": [
        ('  result.routed = true;\n  result.event = route(result.snap);\n',
         '  result.routed = true;\n'
         '  if (result.snap.touchReleased && result.snap.touchX >= 0 && !result.snap.longPress) {  // Kindle\n'
         '    fui::Rect hit{};\n'
         '    if (app.kindleTapTarget(result.snap.touchX, result.snap.touchY, hit))\n'
         '      kindleTouchFlash(hit.x, hit.y, hit.width, hit.height, 0);\n'
         '  }\n'
         '  result.event = route(result.snap);\n'),
        ('#include "UiAppHost.h"\n',
         '#include "UiAppHost.h"\n\nvoid kindleTouchFlash(int x, int y, int w, int h, int outline);  // Kindle: HalDisplay.cpp\n'),
    ],
    "src/components/OptionPopup.h": [
        ('        const freeink::ui::ActionEvent event = interactions.routePublished(snap);\n',
         '        if (snap.touchReleased && snap.touchX >= 0) {  // Kindle: tap flash on a choice\n'
         '          freeink::ui::Rect hit{};\n'
         '          if (interactions.kindleTapTargetPublished(snap.touchX, snap.touchY, hit) &&\n'
         '              hit.height < kindleMinTouchSize() * 3)  // a choice, not the dialog chrome\n'
         '            kindleTouchFlash(hit.x, hit.y, hit.width, hit.height, 0);\n'
         '        }\n'
         '        const freeink::ui::ActionEvent event = interactions.routePublished(snap);\n'),
        # Dyadell (Bar focus): the focused choice as a square black fill with white
        # text, not the grey dither, which blurs when scaled to the panel.
        ('      fui::setStyleRadius(props.buttonStyles, theme.listRowRadius);\n'
         '    }\n',
         '      fui::setStyleRadius(props.buttonStyles, theme.listRowRadius);\n'
         '    }\n'
         '    if (theme.listSelectionStyle == fui::SelectionStyle::Bar) {  // Kindle\n'
         '      props.buttonStyles = fui::defaultButtonStyles();\n'
         '      props.buttonStyles.focused = props.buttonStyles.selected;\n'
         '      fui::setStyleRadius(props.buttonStyles, 0);\n'
         '    }\n'),
        # Choices at least 9 mm tall (src/KindleTouch.cpp).
        ('    props.buttonHeight =\n        fui::clampI16(target.lineHeight(fui::GfxRendererTarget::FONT_BODY) + metrics.optionPopupSelectionVPadding * 2);\n',
         '    props.buttonHeight = fui::clampI16(std::max<int>(  // Kindle: at least 9 mm\n        kindleMinTouchSize(),\n        target.lineHeight(fui::GfxRendererTarget::FONT_BODY) + metrics.optionPopupSelectionVPadding * 2));\n'),
        ('#include "components/UiAppHelpers.h"\n',
         '#include "components/UiAppHelpers.h"\n\nint16_t kindleMinTouchSize();  // Kindle: src/KindleTouch.cpp (9 mm)\n'
         'void kindleTouchFlash(int x, int y, int w, int h, int outline);  // Kindle: HalDisplay.cpp\n'),
    ],
    "src/activities/reader/DictionaryDefinitionActivity.cpp": [
        # Dyadell: the headword takes no full stop.
        ('  GUI.drawHeader(renderer, Rect{contentX, contentY + metrics.topPadding, contentWidth, metrics.headerHeight},\n'
         '                 content.headword.c_str(), counter[0] ? counter : nullptr);\n',
         '  KindleDyadellTheme::nextTitleIsName();  // Kindle\n'
         '  GUI.drawHeader(renderer, Rect{contentX, contentY + metrics.topPadding, contentWidth, metrics.headerHeight},\n'
         '                 content.headword.c_str(), counter[0] ? counter : nullptr);\n'),
        ('#include "DictionaryDefinitionActivity.h"\n',
         '#include "DictionaryDefinitionActivity.h"\n'
         '\n'
         '#include "KindleDyadellTheme.h"  // Kindle\n'),
    ],
    "src/components/CatalogScreens.cpp": [
        # Dyadell (plan step 12): a catalogue's header is the theme's, its title a
        # name (no full stop), as dyad.ink's drawCatalogHeader. With a Search button
        # the firmware's header stays, so the button keeps working.
        ('#include "icons/headerIcons.h"\n',
         '#include "icons/headerIcons.h"\n'
         '#include <cstring>\n\n#include "CrossPointSettings.h"  // Kindle\n#include "KindleDyadellTheme.h"  // Kindle\n'),
        ('  const auto& metrics = UITheme::getInstance().getMetrics();\n'
         '  const auto& theme = screen.theme();\n'
         '  fui::HeaderProps header;\n',
         '  const auto& metrics = UITheme::getInstance().getMetrics();\n'
         '  if (SETTINGS.uiTheme == CrossPointSettings::KINDLE_DYADELL && trailingAction == fui::NO_ACTION) {  // Kindle\n'
         '    if (!title || strcmp(title, tr(STR_PLUGINS)) != 0) KindleDyadellTheme::nextTitleIsName();\n'
         '    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight}, title);\n'
         '    screen.setContentMarginFromScreen(catalogContentMargin());\n'
         '    return;\n'
         '  }\n'
         '  const auto& theme = screen.theme();\n'
         '  fui::HeaderProps header;\n'),
    ],
    "src/components/UiAppHelpers.h": [
        # The label slot (group labels, header battery) takes Archivo's label face
        # under Dyadell (src/KindleDyadellFonts.h).
        ('#include <I18n.h>\n',
         '#include <I18n.h>\n'
         '\n'
         'int kindleDyadellLabelFontId();  // Kindle: src/KindleDyadellFonts.cpp\n'),
        ('  target.setFont(freeink::ui::GfxRendererTarget::FONT_LABEL, SMALL_FONT_ID);\n',
         '  target.setFont(freeink::ui::GfxRendererTarget::FONT_LABEL, kindleDyadellLabelFontId());  // Kindle\n'),
    ],
    "src/SdCardFontSystem.h": [
        # Dyadell (src/KindleDyadellFonts.cpp) swaps the built-in UI faces; the
        # caller then runs applyUiFont() under the render lock.
        ('  bool applyUiFont(GfxRenderer& renderer, const char* name);\n',
         '  bool applyUiFont(GfxRenderer& renderer, const char* name);\n'
         '  // Kindle: the built-in UI faces applyUiFont() restores and falls back to.\n'
         '  void kindleSetBuiltinUiFonts(const EpdFontFamily& small, const EpdFontFamily& ui10, const EpdFontFamily& ui12) {\n'
         '    builtinUiFonts_[0] = &small;\n'
         '    builtinUiFonts_[1] = &ui10;\n'
         '    builtinUiFonts_[2] = &ui12;\n'
         '  }\n'),
    ],
    # Board name reported to the web UI and logs.
    "src/network/FirmwareBoardTag.cpp": [
        ("#if FREEINK_DEVICE_X4PRO\n",
         '#if CROSSPOINT_KINDLE_PW3\n#define CROSSPOINT_BOARD_NAME "kindle"\n'
         "#elif FREEINK_DEVICE_X4PRO\n"),
    ],
    # Home menu: add "Exit CrossPoint..." as the last entry, behind a
    # confirmation (it sits under Settings and is easy to hit). Firmware on a
    # real e-reader never exits; an app on a Kindle has to. On a bare system
    # (no Kindle UI to go back to, exiting leaves a dead screen) there is no
    # such entry: "Restart" lives in Settings > System (SettingsActivity.cpp
    # below). Bare with CPK_USB_TRANSFER=1 (environment only) Home ends with
    # "USB transfer" (icon UIIcon::Usb, see LyraTheme.cpp below): after a
    # confirmation and a last frame (KindleUsbTransfer.cpp) the process exits
    # with status 12, kindle_system::kUsbTransferExitStatus; the system that
    # started it offers the storage over USB. File transfer (and Calibre
    # behind it) shows on a bare system only with the servers allowed
    # (kindleNoFileTransfer: no trusted CPK_WIFI_CMD hides it; KindleNet.h).
    "src/activities/home/HomeActivity.cpp": [
        ('#include "fontIds.h"\n',
         '#include "fontIds.h"\n'
         '#include "KindleGetBooksActivity.h"\n'
         '#include "KindlePowerActivity.h"\n'),
        ("  int count = 4;  // File Browser, Library, File transfer, Settings\n",
         "  int count = kindle_home::kCount;  // Kindle: five fixed rows (src/KindleGetBooks.h)\n"),
        ("  if (slotItem() != HomeMenuItem::NONE) {\n    count++;\n  }\n  return count;\n",
         "  return count;\n"),
        ("    const int menuIndex = selectorIndex - static_cast<int>(recentBooks.size());\n",
         "    const int menuIndex = selectorIndex - static_cast<int>(recentBooks.size());\n"
         "    if (kindle_home::rowAt(menuIndex) == kindle_home::Row::Power) {\n"
         "      // Kindle: Power (Sleep, restarts, Exit to Kindle).\n"
         "      if (auto power = makeUniqueNoThrow<KindlePowerActivity>(renderer, mappedInput)) {\n"
         "        startActivityForResult(std::move(power), nullptr);\n"
         "      }\n"
         "      return;\n"
         "    }\n"),
        ("      case HomeMenuItem::FILE_TRANSFER:\n        onFileTransferOpen();\n",
         "      case HomeMenuItem::FILE_TRANSFER:  // Kindle: the Get books row\n"
         "        if (auto hub = makeUniqueNoThrow<KindleGetBooksActivity>(renderer, mappedInput)) {\n"
         "          startActivityForResult(std::move(hub), nullptr);\n"
         "        }\n"),
        ("  std::vector<const char*> menuItems = {tr(STR_BROWSE_FILES), tr(STR_LIBRARY), tr(STR_FILE_TRANSFER),\n"
         "                                        tr(STR_SETTINGS_TITLE)};\n"
         "  std::vector<UIIcon> menuIcons = {Folder, Library, Transfer, Settings};\n"
         "\n"
         "  if (slotItem() != HomeMenuItem::NONE) {\n"
         "    menuItems.insert(menuItems.begin() + 2, hasPlugins ? tr(STR_PLUGINS) : tr(STR_OPDS_BROWSER));\n"
         "    menuIcons.insert(menuIcons.begin() + 2, hasPlugins ? Plugins : Book);\n"
         "  }\n",
         "  // Kindle: the five fixed rows, from src/KindleGetBooks.h.\n"
         "  std::vector<const char*> menuItems;\n"
         "  std::vector<UIIcon> menuIcons;\n"
         "  for (const auto row : kindle_home::kRows) {\n"
         "    switch (row) {\n"
         "      case kindle_home::Row::Library:\n"
         "        menuItems.push_back(tr(STR_LIBRARY));\n        menuIcons.push_back(Library);\n        break;\n"
         "      case kindle_home::Row::BrowseFiles:\n"
         "        menuItems.push_back(tr(STR_BROWSE_FILES));\n        menuIcons.push_back(Folder);\n        break;\n"
         "      case kindle_home::Row::GetBooks:\n"
         '        menuItems.push_back("Get books");\n        menuIcons.push_back(Transfer);\n        break;\n'
         "      case kindle_home::Row::Settings:\n"
         "        menuItems.push_back(tr(STR_SETTINGS_TITLE));\n        menuIcons.push_back(Settings);\n        break;\n"
         "      case kindle_home::Row::Power:\n"
         '        menuItems.push_back("Power");\n        menuIcons.push_back(Power);\n        break;\n'
         "    }\n"
         "  }\n"),
        # Dyadell Home (src/KindleDyadellHome.cpp): each visit picks where
        # the pet stands; a tap on the pet opens its picker.
        ('#include "KindlePowerActivity.h"\n',
         '#include "KindlePowerActivity.h"\n'
         '#include "KindlePetPickerActivity.h"\n'
         'void kindleDyadellHomeVisit();                        // Kindle: KindleDyadellHome.cpp\n'
         'bool kindleDyadellHomePetRect(int& x, int& y, int& w, int& h);\n'
         'bool kindleDyadellHomeCardRect(int& x, int& y, int& w, int& h);\n'
         'void kindleTouchFlash(int x, int y, int w, int h, int outline);  // Kindle: HalDisplay.cpp\n'),
        ("  hasContinueReading = !recentBooks.empty();\n",
         "  hasContinueReading = !recentBooks.empty();\n"
         "  kindleDyadellHomeVisit();  // Kindle\n"),
        ("  int touchedBook = -1;\n  const auto coverTouch",
         "  {  // Kindle: the Home pet opens its picker\n"
         "    int petX = 0, petY = 0, petW = 0, petH = 0, petCol = -1;\n"
         "    if (kindleDyadellHomePetRect(petX, petY, petW, petH)) {\n"
         "      const auto petTouch = mappedInput.colTouch(petCol, petX, petW, 1, petY, petY + petH, petW);\n"
         "      if (petTouch != MappedInputManager::RowTouch::None) {\n"
         "        if (petTouch != MappedInputManager::RowTouch::Down) {\n"
         "          kindleTouchFlash(petX, petY, petW, petH, 0);\n"
         "          if (auto picker = makeUniqueNoThrow<KindlePetPickerActivity>(renderer, mappedInput)) {\n"
         "            startActivityForResult(std::move(picker), nullptr);\n"
         "          }\n"
         "        }\n"
         "        return;\n"
         "      }\n"
         "    }\n"
         "  }\n"
         "  int touchedBook = -1;\n  const auto coverTouch"),
        # Tap flash (src/KindleScreen.h): the card gets a black frame (its
        # cover keeps its grays), a row is inverted.
        ("    if (coverTouch != MappedInputManager::RowTouch::Down) {\n      selectorIndex = touchedBook;\n",
         "    if (coverTouch != MappedInputManager::RowTouch::Down) {\n"
         "      {  // Kindle: tap flash\n"
         "        int fx = content.x + metrics.contentSidePadding + touchedBook * coverColumnWidth, fy = metrics.homeTopPadding;\n"
         "        int fw = coverColumnWidth, fh = metrics.homeCoverTileHeight;\n"
         "        kindleDyadellHomeCardRect(fx, fy, fw, fh);\n"
         "        kindleTouchFlash(fx, fy, fw, fh, 4);\n"
         "      }\n"
         "      selectorIndex = touchedBook;\n"),
        ("    if (menuTouch != MappedInputManager::RowTouch::Down) {  // no touch-down highlight, as above\n",
         "    if (menuTouch != MappedInputManager::RowTouch::Down) {  // no touch-down highlight, as above\n"
         "      kindleTouchFlash(metrics.contentSidePadding, menuTop + menuRow * (menuRowHeight + metrics.menuSpacing),\n"
         "                       content.width - 2 * metrics.contentSidePadding, menuRowHeight, 0);  // Kindle: tap flash\n"),
        # Home rows: the gap below a row is that row's, so no tap between rows
        # is lost (docs/dyadell-touch-audit.md).
        ('  const auto menuTouch = mappedInput.rowTouch(menuRow, menuTop, menuRowHeight + metrics.menuSpacing, renderedMenuCount,\n                                              0, INT32_MAX, menuRowHeight);\n',
         '  const auto menuTouch = mappedInput.rowTouch(menuRow, menuTop, menuRowHeight + metrics.menuSpacing, renderedMenuCount,\n                                              0, INT32_MAX, menuRowHeight + metrics.menuSpacing);  // Kindle\n'),
    ],
    # Cover Grid leaves UI theme (plan step 5): no Get books or Power there.
    # The firmware hides it on boards without PSRAM and shows a saved Cover
    # Grid as Lyra (the settings load clamps the value), so say "none".
    "src/components/UITheme.cpp": [
        ("bool UITheme::supportsCoverGrid() { return HalMemory::getPsramHeap().totalBytes > 0; }\n",
         "bool UITheme::supportsCoverGrid() { return false; }  // Kindle: Cover Grid removed (plan step 5)\n"),
        # Dyadell (plan step 12, src/KindleDyadellTheme.*) takes Cover Grid's
        # value 4: a saved Cover Grid now opens Dyadell.
        ('#include "components/themes/lyra/LyraTheme.h"\n',
         '#include "components/themes/lyra/LyraTheme.h"\n#include "KindleDyadellTheme.h"  // Kindle\n'),
        ("  if (type == CrossPointSettings::COVER_GRID && !supportsCoverGrid()) type = CrossPointSettings::LYRA;\n",
         "  // Kindle: value 4 is Dyadell here, not Cover Grid.\n"),
        ("    case CrossPointSettings::UI_THEME::COVER_GRID:\n    case CrossPointSettings::UI_THEME::LYRA: {",
         "    case CrossPointSettings::UI_THEME::KINDLE_DYADELL: {  // Kindle\n"
         "      auto theme = makeUniqueNoThrow<KindleDyadellTheme>();\n"
         "      if (!theme) {\n"
         "        LOG_ERR(\"UI\", \"OOM: Dyadell theme\");\n"
         "        return;\n"
         "      }\n"
         "      currentTheme = std::move(theme);\n"
         "      currentMetrics = &KindleDyadellTheme::metrics();\n"
         "      LOG_DBG(\"UI\", \"Using Dyadell theme\");\n"
         "      break;\n"
         "    }\n"
         "    case CrossPointSettings::UI_THEME::LYRA: {"),
        # Dyadell's Archivo faces follow the theme (applied by the activity loop).
        ('#include "KindleDyadellTheme.h"  // Kindle\n',
         '#include "KindleDyadellTheme.h"  // Kindle\n'
         '#include "KindleDyadellFonts.h"  // Kindle\n'),
        ('  // Kindle: value 4 is Dyadell here, not Cover Grid.\n',
         '  // Kindle: value 4 is Dyadell here, not Cover Grid.\n'
         '  kindleDyadellFontsWanted(type == CrossPointSettings::KINDLE_DYADELL);\n'),
        # Touch targets at least 9 mm in every theme (src/KindleTouch.cpp):
        # menu rows, tabs and keyboard keys from the metrics.
        ('    if (hintsHidden) {\n      adjustedMetrics.buttonHintsHeight = 0;\n    }\n',
         '    if (hintsHidden) {\n      adjustedMetrics.buttonHintsHeight = 0;\n    }\n    kindleTouchMetrics(adjustedMetrics);  // Kindle: 9 mm targets\n'),
        ('const ThemeMetrics& UITheme::getMetrics() const {\n',
         'void kindleTouchMetrics(ThemeMetrics& m);  // Kindle: src/KindleTouch.cpp\n\nconst ThemeMetrics& UITheme::getMetrics() const {\n'),
    ],
    # Touch sizes for every theme (9 mm, src/KindleTouch.h) and Dyadell's
    # list tokens (src/KindleDyadellTheme.cpp kindleThemeTokens).
    "src/components/UIThemeTokens.h": [
        ('#include "UITheme.h"\n',
         '#include "UITheme.h"\n\nvoid kindleThemeTokens(freeink::ui::ThemeTokens& tokens);  // Kindle: KindleDyadellTheme.cpp\n'),
        ("  tokens.bodyText.bold = metrics.listTitleBold;\n",
         "  tokens.bodyText.bold = metrics.listTitleBold;\n  kindleThemeTokens(tokens);  // Kindle\n"),
    ],
    # Dyadell's focus (plan step 12): a bar beside the focused row and its
    # label in bold, no fill, from dyad.ink's SDK commit ba964271 (the Bar
    # selection style only; its capitals and label-font headings are not
    # taken). The bar is 4 px: whole panel pixels at 125%.
    "freeink-sdk/libs/ui/FreeInkUI/include/FreeInkUICore.h": [
        # The control a release at (x, y) activates, for the tap flash
        # (src/KindleScreen.h flash; UiAppHost.cpp, OptionPopup.h patches).
        ('  // Index of the interaction currently under a held touch (-1 when none).\n',
         '  // Kindle: the rect of the control a release at (x, y) activates.\n'
         '  bool kindleTapTargetPublished(int16_t x, int16_t y, Rect &out) const {\n'
         '    const uint8_t slot = published_.load(std::memory_order_acquire);\n'
         '    const int16_t i = findTouch(slot, x, y, InputTouch);\n'
         '    if (i < 0) return false;\n'
         '    out = interactions_[slot][i].rect;\n'
         '    return true;\n'
         '  }\n\n'
         '  // Index of the interaction currently under a held touch (-1 when none).\n'),
        ("  Triangle,   // rows keep their normal style; triangle marker\n",
         "  Triangle,   // rows keep their normal style; triangle marker\n"
         "  Bar,        // Kindle: a bar beside the label, label bold (dyad.ink)\n"),
        # Group labels in tracked capitals in the label font (dyad.ink SDK ba964271).
        ('  SelectionStyle listSelectionStyle = SelectionStyle::InvertFill;\n',
         '  SelectionStyle listSelectionStyle = SelectionStyle::InvertFill;\n'
         '  bool listHeaderCaps = false;  // Kindle: group labels in tracked capitals, label font\n'),
        # A tap in the gap between two targets goes to the nearest one within
        # touchGapSlop px (set by src/KindleDyadellTheme.cpp kindleThemeTokens), so
        # no tap between rows, keys or tabs is lost (docs/dyadell-touch-audit.md).
        # A release with no position (-1: a swipe) is never moved onto a
        # target (tests/kindle_touch_slop_test.cpp).
        ('struct ThemeTokens {\n',
         "// Kindle: see findTouch. 0 = exact hits only (the SDK's behaviour).\ninline int16_t touchGapSlop = 0;\n\nstruct ThemeTokens {\n"),
        ('      if (interaction.rect.contains(x, y))\n        return i;\n    }\n    return -1;\n  }\n',
         '      if (interaction.rect.contains(x, y))\n        return i;\n    }\n    // Kindle: no exact hit, so the nearest target within touchGapSlop px\n    // (newest first on a tie, as above). Not for a release with no position\n    // (x or y < 0: a swipe or drag), which must activate nothing.\n    if (x < 0 || y < 0)\n      return -1;\n    int16_t nearest = -1;\n    int32_t nearestDist = static_cast<int32_t>(touchGapSlop) + 1;\n    for (int16_t i = static_cast<int16_t>(count_[slot]) - 1; i >= 0 && touchGapSlop > 0; --i) {\n      const Interaction &interaction = interactions[i];\n      if (hasState(interaction.state, StateDisabled))\n        continue;\n      const bool acceptsTouchFallback =\n          kind != InputLongPress && kind != InputDrag &&\n          acceptsInput(interaction.inputMask, InputTouch);\n      if (!acceptsInput(interaction.inputMask, kind) && !acceptsTouchFallback)\n        continue;\n      const Rect &r = interaction.rect;\n      if (r.width <= 0 || r.height <= 0)\n        continue;\n      const int32_t right = static_cast<int32_t>(r.x) + r.width - 1;\n      const int32_t bottom = static_cast<int32_t>(r.y) + r.height - 1;\n      const int32_t dx = x < r.x ? r.x - x : (x > right ? x - right : 0);\n      const int32_t dy = y < r.y ? r.y - y : (y > bottom ? y - bottom : 0);\n      const int32_t dist = dx > dy ? dx : dy;\n      if (dist < nearestDist) {\n        nearest = i;\n        nearestDist = dist;\n      }\n    }\n    return nearest;\n  }\n'),
    ],
    "freeink-sdk/libs/ui/FreeInkUI/include/FreeInkApp.h": [
        ('  bool touchActive() const { return interactions_.activeIndex() >= 0; }\n',
         '  bool touchActive() const { return interactions_.activeIndex() >= 0; }\n'
         '  bool kindleTapTarget(int16_t x, int16_t y, Rect &out) const {  // Kindle: tap flash\n'
         '    return interactions_.kindleTapTargetPublished(x, y, out);\n'
         '  }\n'),
        ("      case SelectionStyle::Underline:\n",
         "      case SelectionStyle::Bar:  // Kindle (dyad.ink ba964271)\n"
         "        styles.selected = styles.normal; // the bar and the bold label show it\n"
         "        styles.active = styles.normal;\n"
         "        if (themed.selectionMarker == SelectionMarker::None) {\n"
         "          themed.selectionMarker = SelectionMarker::Bar;\n"
         "          themed.markerThickness = 4;\n"
         "          themed.markerInset = static_cast<int16_t>(theme_.listSidePadding > 12 ? theme_.listSidePadding - 12 : 0);\n"
         "        }\n"
         "        themed.boldSelected = true;\n"
         "        break;\n"
         "      case SelectionStyle::Underline:\n"),
        ('    if (textStyleUnset(themed.headerText))\n'
         '      themed.headerText = theme_.smallText;\n',
         '    if (textStyleUnset(themed.headerText)) {\n'
         '      themed.headerText = theme_.smallText;\n'
         '      if (theme_.listHeaderCaps) themed.headerText.font = 3;  // Kindle: GfxRendererTarget::FONT_LABEL\n'
         '    }\n'
         '    if (theme_.listHeaderCaps) themed.headerCaps = true;  // Kindle\n'),
    ],
    "freeink-sdk/libs/ui/FreeInkUI/include/components/lists/list.h": [
        ("  Bitmap, // caller-supplied glyph (markerBitmap/markerAsset) at the left edge\n",
         "  Bitmap, // caller-supplied glyph (markerBitmap/markerAsset) at the left edge\n"
         "  Bar,    // Kindle: a markerThickness-wide bar, the row's height less 8px, at markerInset\n"),
        ("  bool underlineFitsText = false; // label width plus 4px on each side\n",
         "  bool underlineFitsText = false; // label width plus 4px on each side\n"
         "  bool boldSelected = false;      // Kindle: the selected row's label in bold\n"),
        ("    TextStyle labelStyle = props.labelText;\n    labelStyle.bold = labelStyle.bold || item.bold;\n"
         "    const ListRowLayout layout = measureListRow(",
         "    TextStyle labelStyle = props.labelText;\n    labelStyle.bold = labelStyle.bold || item.bold ||\n"
         "                      (props.boldSelected && props.selectedIndex == static_cast<int16_t>(i));  // Kindle\n"
         "    const ListRowLayout layout = measureListRow("),
        ("      } else if (props.selectionMarker == SelectionMarker::Bitmap) {\n",
         "      } else if (props.selectionMarker == SelectionMarker::Bar) {  // Kindle\n"
         "        const int16_t barH = static_cast<int16_t>(row.height > 12 ? row.height - 8 : row.height);\n"
         "        frame.target().fill(Rect{static_cast<int16_t>(row.x + props.markerInset),\n"
         "                                 static_cast<int16_t>(row.y + (row.height - barH) / 2),\n"
         "                                 props.markerThickness, barH},\n"
         "                            props.markerPaint);\n"
         "      } else if (props.selectionMarker == SelectionMarker::Bitmap) {\n"),
        ('  bool headerUnderline = true;\n',
         '  bool headerUnderline = true;\n'
         '  bool headerCaps = false;  // Kindle: tracked ASCII capitals (dyad.ink)\n'),
        ("namespace freeink {\nnamespace ui {\n\nstruct ListItem {\n",
         "namespace freeink {\nnamespace ui {\n\n"
         "// Kindle (dyad.ink ba964271): a group label in tracked capitals, a hair\n"
         "// space (U+200A) between letters and each space tripled; at most what\n"
         "// fits in out. Returns out, or text unchanged when caps is false.\n"
         "inline const char* kindleHeaderCaps(const char* text, const bool caps, char (&out)[160]) {\n"
         "  if (!text || !caps) return text;\n"
         "  size_t n = 0;\n"
         "  for (size_t k = 0; text[k] && n + 8 < sizeof(out); ++k) {\n"
         "    const char c = text[k];\n"
         "    if (c == ' ') {\n"
         "      out[n++] = ' ';\n"
         "      out[n++] = ' ';\n"
         "      out[n++] = ' ';\n"
         "      continue;\n"
         "    }\n"
         "    if (k > 0 && text[k - 1] != ' ' && static_cast<unsigned char>(c) < 0x80) {\n"
         "      out[n++] = '\\xE2';\n"
         "      out[n++] = '\\x80';\n"
         "      out[n++] = '\\x8A';\n"
         "    }\n"
         "    out[n++] = (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;\n"
         "  }\n"
         "  out[n] = '\\0';\n"
         "  return out;\n"
         "}\n\n"
         "struct ListItem {\n"),
        ("      frame.target().text(headerRow, item.label, props.headerText);\n",
         "      char caps[160];  // Kindle\n"
         "      frame.target().text(headerRow, kindleHeaderCaps(item.label, props.headerCaps, caps), props.headerText);\n"),
        ("      frame.target().text(headerRow, item.sectionHeading, props.headerText);\n",
         "      char caps[160];  // Kindle\n"
         "      frame.target().text(headerRow, kindleHeaderCaps(item.sectionHeading, props.headerCaps, caps),\n"
         "                          props.headerText);\n"),
    ],
    # Bare system with the servers off: no File transfer row on Home
    # (KindleNet.h), so the row index <-> item mapping skips it. The Cover
    # Grid theme's tab bar leaves out its File transfer tab the same way.
    # Home's five fixed rows (plan step 5; src/KindleGetBooks.h, tested):
    # Library, Browse files, Get books, Settings, Power. File transfer, OPDS
    # and plugins moved into Get books, so returning from them focuses it.
    "src/activities/home/HomeActivity.h": [
        ("#pragma once\n", "#pragma once\n\n#include \"KindleGetBooks.h\"  // Kindle: Home rows\n"),
        ("  static int menuItemToIndex(HomeMenuItem item, HomeMenuItem slot) {\n",
         "  static int menuItemToIndex(HomeMenuItem item, HomeMenuItem) {  // Kindle: kindle_home rows\n"
         "    using kindle_home::Row;\n"
         "    switch (item) {\n"
         "      case HomeMenuItem::LIBRARY:\n        return kindle_home::indexOf(Row::Library);\n"
         "      case HomeMenuItem::FILE_BROWSER:\n        return kindle_home::indexOf(Row::BrowseFiles);\n"
         "      case HomeMenuItem::SETTINGS_MENU:\n        return kindle_home::indexOf(Row::Settings);\n"
         "      case HomeMenuItem::FILE_TRANSFER:\n      case HomeMenuItem::OPDS_BROWSER:\n      case HomeMenuItem::PLUGINS:\n"
         "        return kindle_home::indexOf(Row::GetBooks);\n"
         "      default:\n        return 0;\n"
         "    }\n"
         "  }\n"
         "  static int upstreamMenuItemToIndex(HomeMenuItem item, HomeMenuItem slot) {  // unused\n"),
        ("  static HomeMenuItem indexToMenuItem(int idx, HomeMenuItem slot) {\n",
         "  static HomeMenuItem indexToMenuItem(int idx, HomeMenuItem) {  // Kindle: kindle_home rows\n"
         "    switch (kindle_home::rowAt(idx)) {\n"
         "      case kindle_home::Row::Library:\n        return HomeMenuItem::LIBRARY;\n"
         "      case kindle_home::Row::BrowseFiles:\n        return HomeMenuItem::FILE_BROWSER;\n"
         "      case kindle_home::Row::GetBooks:\n        return HomeMenuItem::FILE_TRANSFER;  // opens Get books\n"
         "      case kindle_home::Row::Settings:\n        return HomeMenuItem::SETTINGS_MENU;\n"
         "      default:\n        return HomeMenuItem::NONE;  // Power: handled in loop()\n"
         "    }\n"
         "  }\n"
         "  static HomeMenuItem upstreamIndexToMenuItem(int idx, HomeMenuItem slot) {  // unused\n"),
    ],
    "src/components/CoverGridHomeUi.cpp": [
        ('#include "CoverGridHomeUi.h"\n',
         '#include "CoverGridHomeUi.h"\n\nbool kindleNoFileTransfer();  // Kindle HAL: bare with the servers off (tools/build.py)\n'),
        ("    if (i == 2 && slotTab == SlotTab::NONE) continue;\n",
         "    if ((i == 2 && slotTab == SlotTab::NONE) || (i == 3 && kindleNoFileTransfer())) continue;  // Kindle\n"),
        ("    const int icon = self.slotTab == SlotTab::NONE && index >= 2 ? index + 1 : index;\n",
         "    // Kindle: the icon of the index-th tab shown (the slot and, bare with the\n"
         "    // servers off, File transfer may be left out).\n"
         "    int icon = 0;\n"
         "    for (int i = 0, shown = 0; i < 5; ++i) {\n"
         "      if ((i == 2 && self.slotTab == SlotTab::NONE) || (i == 3 && kindleNoFileTransfer())) continue;\n"
         "      if (shown++ == index) {\n"
         "        icon = i;\n"
         "        break;\n"
         "      }\n"
         "    }\n"),
    ],
    # Settings rows by device (src/KindleSettingsRows.h, kindle_rows::shown,
    # tests/kindle_rows_test.cpp): every action row goes through addAction,
    # which drops the rows this Kindle cannot use (the firmware's Wi-Fi
    # networks on bare or with the network off; Sync, OPDS and Manage fonts
    # with the network off; the firmware update rows always). Connectivity
    # gains the port's "Wi-Fi" first (bare, trusted CPK_WIFI_CMD: the
    # saved-networks screen, src/KindleWifiActivity.cpp) and "Maintenance
    # access" last (bare, trusted CPK_MAINT_CMD: src/KindleMaintenanceActivity.cpp).
    "src/activities/settings/SettingsActivity.h": [
        ("  ControlsTouch,\n  About,\n",
         "  ControlsTouch,\n  About,\n  KindleWifi,         // Kindle (tools/build.py)\n"
         "  KindleMaintenance,  // Kindle (tools/build.py)\n"
         "  KindleReadingGoal,  // Kindle: Dyadell Home (src/KindleDyadellHome.cpp)\n"
         "  KindleHomePet,      // Kindle: Dyadell Home (src/KindlePetPickerActivity.cpp)\n"),
    ],
    "src/activities/settings/SettingsActivity.cpp": [
        ('#include "fontIds.h"\n',
         '#include "fontIds.h"\n#include "KindleMaintAccess.h"\n#include "KindleMaintenanceActivity.h"\n'
         '#include "KindleSettingsRows.h"\n#include "KindleWifi.h"\n#include "KindleWifiActivity.h"\n'
         '#include "KindlePetPickerActivity.h"\n'
         '\n// Kindle: Dyadell Home (src/KindleDyadellHome.cpp).\n'
         'int kindleHomeGoalMinutes();\nvoid kindleHomeSetGoalMinutes(int minutes);\nint kindleHomePet();\n'
         '\nnamespace {\n'
         '// Kindle: the action rows this Kindle can use (src/KindleSettingsRows.h).\n'
         'bool kindleShowsAction(SettingAction action) {\n'
         '  using kindle_rows::Row;\n'
         '  Row row = Row::Other;\n'
         '  switch (action) {\n'
         '    case SettingAction::Network: row = Row::FirmwareWifi; break;\n'
         '    case SettingAction::KindleWifi: row = Row::PortWifi; break;\n'
         '    case SettingAction::KOReaderSync: row = Row::Sync; break;\n'
         '    case SettingAction::OPDSBrowser: row = Row::Opds; break;\n'
         '    case SettingAction::DownloadFonts: row = Row::Fonts; break;\n'
         '    case SettingAction::CheckForUpdates:\n'
         '    case SettingAction::SdFirmwareUpdate: row = Row::Updates; break;\n'
         '    case SettingAction::KindleMaintenance: row = Row::Maintenance; break;\n'
         '    case SettingAction::ControlsSide: row = Row::PageButtons; break;  // only with page keys\n'
         '    case SettingAction::KindleReadingGoal:\n'
         '    case SettingAction::KindleHomePet:  // only Dyadell\'s Home shows them\n'
         '      return SETTINGS.uiTheme == CrossPointSettings::KINDLE_DYADELL;\n'
         '    default: return true;\n'
         '  }\n'
         '  return kindle_rows::shown(row, kindle_rows::current());\n'
         '}\n'
         '// Kindle: Display rows under headings (src/KindleSettingsRows.h).\n'
         'kindle_rows::DisplayGroup kindleDisplayGroup(const SettingInfo& s) {\n'
         '  return kindle_rows::displayGroup(s.key, s.type == SettingType::ACTION &&  // with the theme\n'
         '                                              (s.action == SettingAction::UiFont || s.action == SettingAction::KindleHomePet));\n'
         '}\n'
         '}  // namespace\n'),
        # Library gains Show hidden files and Show file extensions (from
        # System) and Clear reading cache (from Reader).
        ("      setting.valuePtr == &CrossPointSettings::moveFinishedToReadFolder) {\n",
         "      setting.valuePtr == &CrossPointSettings::moveFinishedToReadFolder ||\n"
         "      setting.valuePtr == &CrossPointSettings::showHiddenFiles ||  // Kindle\n"
         "      setting.valuePtr == &CrossPointSettings::showFileExtensions) {\n"),
        ("  addAction(SettingsSection::Reader, StrId::STR_CLEAR_READING_CACHE, SettingAction::ClearCache);\n\n"
         "  addAction(SettingsSection::Library, StrId::STR_LIBRARY_REBUILD, SettingAction::RefreshLibrary);\n",
         "\n  addAction(SettingsSection::Library, StrId::STR_LIBRARY_REBUILD, SettingAction::RefreshLibrary);\n"
         "  addAction(SettingsSection::Library, StrId::STR_CLEAR_READING_CACHE, SettingAction::ClearCache);  // Kindle\n"),
        # Display: grouped (Light, Sleep, Pages, Appearance), each group under
        # a heading; an unknown upstream row goes last.
        ("  addAction(SettingsSection::General, StrId::STR_ABOUT, SettingAction::About);\n  rebuildRowItems();\n",
         "  addAction(SettingsSection::General, StrId::STR_ABOUT, SettingAction::About);\n"
         "  if (section == SettingsSection::Display) {  // Kindle\n"
         "    std::stable_sort(settings.begin(), settings.end(), [](const SettingInfo& a, const SettingInfo& b) {\n"
         "      return kindleDisplayGroup(a) < kindleDisplayGroup(b);\n"
         "    });\n"
         "  }\n"
         "  rebuildRowItems();\n"),
        ("    item.actionValue = static_cast<int16_t>(i);\n    rowItems_.push_back(item);\n",
         "    item.actionValue = static_cast<int16_t>(i);\n"
         "    if (section == SettingsSection::Display &&  // Kindle: a heading over each group\n"
         "        (i == 0 || kindleDisplayGroup(settings[i - 1]) != kindleDisplayGroup(settings[i]))) {\n"
         "      item.sectionHeading = kindle_rows::displayHeading(kindleDisplayGroup(settings[i]));\n"
         "    }\n"
         "    rowItems_.push_back(item);\n"),
        # Rows that open a screen end in "›" (Refresh library runs in place).
        ("      rowValues_[i] = settingValueText(setting);\n",
         "      rowValues_[i] = settingValueText(setting);\n"
         "      if (setting.type == SettingType::ACTION && setting.action == SettingAction::KindleReadingGoal) {\n"
         "        const int goal = kindleHomeGoalMinutes();  // Kindle\n"
         "        rowValues_[i] = goal > 0 ? std::to_string(goal) + \" min\" : std::string(\"Off\");\n"
         "      }\n"
         "      if (setting.type == SettingType::ACTION && setting.action == SettingAction::KindleHomePet) {\n"
         "        static const char* const kPets[] = {\"None\", \"Howard\", \"Bernard\", \"Benny\"};  // Kindle\n"
         "        rowValues_[i] = kPets[std::clamp(kindleHomePet(), 0, 3)];\n"
         "      }\n"
         "      if (setting.type == SettingType::ACTION && setting.action != SettingAction::RefreshLibrary &&\n"
         "          rowValues_[i].empty()) {\n"
         "        rowValues_[i] = \"\\u203A\";  // Kindle\n"
         "      }\n"),
        ("constexpr size_t EXTRA_ROWS_PER_SECTION = 6;\n",
         "constexpr size_t EXTRA_ROWS_PER_SECTION = 9;  // Kindle: + Wi-Fi, Maintenance access, goal, pet\n"),
        ("    if (target == section) settings.push_back(SettingInfo::Action(name, action));\n",
         "    if (target == section && kindleShowsAction(action)) settings.push_back(SettingInfo::Action(name, action));\n"),
        ("  addAction(SettingsSection::Network, StrId::STR_WIFI_NETWORKS, SettingAction::Network);\n",
         "  addAction(SettingsSection::Network, StrId::STR_NONE_OPT, SettingAction::KindleWifi);  // Kindle: first\n"
         "  addAction(SettingsSection::Network, StrId::STR_WIFI_NETWORKS, SettingAction::Network);\n"),
        ("  addAction(SettingsSection::Network, StrId::STR_PLUGINS, SettingAction::Plugins);\n",
         "  addAction(SettingsSection::Network, StrId::STR_PLUGINS, SettingAction::Plugins);\n"
         "  addAction(SettingsSection::Network, StrId::STR_NONE_OPT, SettingAction::KindleMaintenance);  // Kindle: last\n"
         "  addAction(SettingsSection::Reader, StrId::STR_KINDLE_READING_GOAL, SettingAction::KindleReadingGoal);  // Kindle\n"
         "  addAction(SettingsSection::Display, StrId::STR_NONE_OPT, SettingAction::KindleHomePet);  // Kindle\n"),
        ("    item.label = I18N.get(settings[i].nameId);\n",
         "    item.label = settings[i].action == SettingAction::KindleWifi          ? \"Wi-Fi\"\n"
         "                 : settings[i].action == SettingAction::KindleMaintenance ? \"Maintenance access\"\n"
         "                 : settings[i].action == SettingAction::KindleHomePet     ? \"Home pet\"\n"
         "                                                                          : I18N.get(settings[i].nameId);\n"),
        ("      case SettingAction::About:\n",
         "      case SettingAction::KindleWifi:\n"
         "        if (!kindle_wifi::available()) break;  // checked again: the helper may change\n"
         "        if (auto activity = makeUniqueNoThrow<KindleWifiActivity>(renderer, mappedInput)) {\n"
         "          startActivityForResult(std::move(activity), nullptr);\n"
         "        } else {\n"
         '          LOG_ERR("SETTINGS", "OOM: KindleWifiActivity");\n'
         "        }\n"
         "        break;\n"
         "      case SettingAction::KindleMaintenance:\n"
         "        if (!kindle_maint::available()) break;  // checked again\n"
         "        if (auto activity = makeUniqueNoThrow<KindleMaintenanceActivity>(renderer, mappedInput)) {\n"
         "          startActivityForResult(std::move(activity), nullptr);\n"
         "        } else {\n"
         '          LOG_ERR("SETTINGS", "OOM: KindleMaintenanceActivity");\n'
         "        }\n"
         "        break;\n"
         "      case SettingAction::KindleReadingGoal:\n"
         "        startActivityForResult(\n"
         "            std::make_unique<IntervalSelectionActivity>(renderer, mappedInput, \"KindleReadingGoal\",\n"
         "                                                        StrId::STR_KINDLE_READING_GOAL, kindleHomeGoalMinutes(), 0,\n"
         "                                                        120, 5, 15, StrId::STR_SLEEP_TIMER_VALUE_FORMAT),\n"
         "            [this](const ActivityResult& result) {\n"
         "              if (!result.isCancelled) kindleHomeSetGoalMinutes(std::get<IntervalResult>(result.data).value);\n"
         "              requestUpdate();\n"
         "            });\n"
         "        break;\n"
         "      case SettingAction::KindleHomePet:\n"
         "        if (auto activity = makeUniqueNoThrow<KindlePetPickerActivity>(renderer, mappedInput)) {\n"
         "          startActivityForResult(std::move(activity), nullptr);\n"
         "        }\n"
         "        break;\n"
         "      case SettingAction::About:\n"),
        # Help lines (plan step 8): a short line of help under each row
        # (src/KindleSettingHelp.cpp).
        ('                                                                          : I18N.get(settings[i].nameId);\n'
         '    item.actionValue = static_cast<int16_t>(i);\n',
         '                                                                          : I18N.get(settings[i].nameId);\n'
         '    item.subtitle = kindleSettingHelp(settings[i]);  // Kindle\n'
         '    item.actionValue = static_cast<int16_t>(i);\n'),
        ('void SettingsActivity::rebuildRowItems() {\n',
         'const char* kindleSettingHelp(const SettingInfo& s);  // Kindle: src/KindleSettingHelp.cpp\n'
         '\n'
         'void SettingsActivity::rebuildRowItems() {\n'),
    ],
    # Clock: no "Sync clock now" (the last row): the Kindle keeps its own
    # time, and the firmware's sync sets an ESP32 clock.
    "src/activities/settings/ClockSettingsActivity.h": [
        ("  int listCount() const override { return ITEM_COUNT; }\n",
         "  int listCount() const override { return ITEM_COUNT - 1; }  // Kindle: no Sync clock now (last)\n"),
    ],
    "src/activities/settings/ClockSettingsActivity.cpp": [
        ("  props.count = ITEM_COUNT;\n", "  props.count = listCount();  // Kindle: no Sync clock now\n"),
    ],
    # Setting rows (not actions) that do nothing on this Kindle: the power
    # button's settings where powerd owns sleep (src/KindleSettingsRows.h).
    # UI only, as upstream's own probes: the keys stay in the settings file.
    "src/SettingsList.h": [
        ("inline bool isHiddenOnDevice(const SettingInfo& s) {\n",
         "bool kindleHidesSetting(const char* key);  // Kindle (src/KindleSettingsRows.cpp)\n"
         "inline bool isHiddenOnDevice(const SettingInfo& s) {\n"
         "  if (kindleHidesSetting(s.key)) return true;  // Kindle (tools/build.py)\n"),
        # The theme list: Dyadell in Cover Grid's place (value 4), always offered.
        ("                                     StrId::STR_THEME_ROUNDEDRAFF, StrId::STR_THEME_COVER_GRID};\n"
         "  const size_t count = UITheme::supportsCoverGrid() ? std::size(VALUES) : std::size(VALUES) - 1;\n",
         "                                     StrId::STR_THEME_ROUNDEDRAFF, StrId::STR_KINDLE_THEME_DYADELL};  // Kindle\n"
         "  const size_t count = std::size(VALUES);  // Kindle: Dyadell, value 4\n"),
    ],
    # Bare system: the firmware's Wi-Fi picker never shows. Every feature that
    # opens it (OPDS, KOReader sync, fonts, plugins, clock sync, ...) gets
    # the port's "Connecting to Wi-Fi…" step instead (src/KindleWifiConnect.cpp:
    # the reader's link through the CPK_WIFI_CMD helper, KindleLink.h), and
    # goes on where the picker would have returned "connected". No scan, no
    # password, no credential store.
    "src/activities/network/WifiSelectionActivity.cpp": [
        ('#include "util/PluginEvents.h"\n',
         '#include "util/PluginEvents.h"\n#include "KindleWifiConnect.h"\n'
         '\nbool kindleBare();  // Kindle HAL: no Amazon framework\n'),
        ("void WifiSelectionActivity::onEnter() {\n  Activity::onEnter();\n",
         "void WifiSelectionActivity::onEnter() {\n  Activity::onEnter();\n"
         "  if (kindleBare()) {  // Kindle (tools/build.py)\n"
         "    kindle_connect::enter();\n"
         "    requestUpdate();\n"
         "    return;\n"
         "  }\n"),
        ("void WifiSelectionActivity::onExit() {\n  Activity::onExit();\n",
         "void WifiSelectionActivity::onExit() {\n  Activity::onExit();\n"
         "  if (kindleBare()) {  // Kindle\n"
         "    kindle_connect::exit();\n"
         "    return;\n"
         "  }\n"),
        ("void WifiSelectionActivity::loop() {\n",
         "void WifiSelectionActivity::loop() {\n"
         "  if (kindleBare()) {  // Kindle\n"
         "    switch (kindle_connect::loop(mappedInput)) {\n"
         "      case kindle_connect::Step::Connected:\n"
         "        // Station mode and the address, as the firmware's own join leaves\n"
         "        // them: Calibre's server checks the mode, the screens show the\n"
         "        // address (KindleServe.h).\n"
         "        WiFi.mode(WIFI_STA);\n"
         "        connectedIP = WiFi.localIP().toString().c_str();\n"
         "        selectedSSID = WiFi.SSID().c_str();\n"
         "        onComplete(true);\n"
         "        return;\n"
         "      case kindle_connect::Step::Cancelled:\n"
         "        onComplete(false);\n"
         "        return;\n"
         "      case kindle_connect::Step::Redraw:\n"
         "        requestUpdate();\n"
         "        return;\n"
         "      case kindle_connect::Step::Waiting:\n"
         "        return;\n"
         "    }\n"
         "    return;\n"
         "  }\n"),
        ("void WifiSelectionActivity::render(RenderLock&&) {\n",
         "void WifiSelectionActivity::render(RenderLock&&) {\n"
         "  if (kindleBare()) {  // Kindle\n"
         "    kindle_connect::render(renderer, mappedInput);\n"
         "    return;\n"
         "  }\n"),
    ],
    # Bare system: the firmware's Wi-Fi credential file (plain text on the
    # shared FAT drive) is never read or written; the helper keeps the saved
    # networks in a root-only store. Hides PersistableStore's two calls.
    "src/WifiCredentialStore.h": [
        ("  bool fromJson(JsonVariantConst doc);\n",
         "  bool fromJson(JsonVariantConst doc);\n"
         "  // Kindle (tools/build.py): refused on a bare system.\n"
         "  bool loadFromFile();\n"
         "  bool saveToFile() const;\n"),
    ],
    "src/WifiCredentialStore.cpp": [
        ("#include <algorithm>\n",
         "#include <algorithm>\n\n"
         "bool kindleBare();  // Kindle HAL: no Amazon framework\n\n"
         "// Kindle (tools/build.py): no credential file on a bare system.\n"
         "bool WifiCredentialStore::loadFromFile() {\n"
         "  if (kindleBare()) return false;\n"
         "  return PersistableStore<WifiCredentialStore>::loadFromFile();\n"
         "}\n\n"
         "bool WifiCredentialStore::saveToFile() const {\n"
         "  if (kindleBare()) return false;\n"
         "  return PersistableStore<WifiCredentialStore>::saveToFile();\n"
         "}\n"),
    ],
    # Bare system: KOReader sync without leaking the account (src/KindleKosync.h,
    # KindleKosync.cpp). The credential file lives in the image (root only),
    # not on the shared FAT drive; a copy found there is wiped, never read.
    # Hides PersistableStore's two calls, as for WifiCredentialStore.
    "lib/KOReaderSync/KOReaderCredentialStore.h": [
        ("  bool fromJson(JsonVariantConst doc);\n",
         "  bool fromJson(JsonVariantConst doc);\n"
         "  // Kindle (tools/build.py): bare = a private file (KindleKosync.cpp).\n"
         "  bool loadFromFile();\n"
         "  bool saveToFile() const;\n"),
    ],
    # Bare system: the OPDS catalogue list and OAuth tokens kept in the image
    # too (src/KindleOpds.h, KindleOpds.cpp), not on the shared drive; copies
    # found there are wiped, never read. Same two declarations as above.
    "src/OpdsServerStore.h": [
        ("  bool fromJson(JsonVariantConst doc);\n",
         "  bool fromJson(JsonVariantConst doc);\n"
         "  // Kindle (tools/build.py): bare = a private file (KindleOpds.cpp).\n"
         "  bool loadFromFile();\n"
         "  bool saveToFile() const;\n"),
    ],
    "src/OpdsTokenStore.h": [
        ("  bool fromJson(JsonVariantConst doc);\n",
         "  bool fromJson(JsonVariantConst doc);\n"
         "  // Kindle (tools/build.py): bare = a private file (KindleOpds.cpp).\n"
         "  bool loadFromFile();\n"
         "  bool saveToFile() const;\n"),
    ],
    # Bare: https only (a URL without a scheme means https); anything else
    # gives an empty base URL, so no request is built (KindleKosync.h).
    "lib/KOReaderSync/KOReaderCredentialStore.cpp": [
        ("#include <base64.h>\n",
         "#include <base64.h>\n\n"
         "// Kindle (tools/build.py): bare = https only (KindleKosync.cpp).\n"
         "std::string kindleKosyncBaseUrl(const std::string& setting, const std::string& upstream);\n"),
        ("  while (!url.empty() && url.back() == '/') {\n    url.pop_back();\n  }\n\n  return url;\n",
         "  while (!url.empty() && url.back() == '/') {\n    url.pop_back();\n  }\n\n"
         "  return kindleKosyncBaseUrl(serverUrl, url);  // Kindle\n"),
    ],
    # Bare: the account key kept in bookmark and reading-session files on the
    # shared drive is a digest, not "user@server".
    "src/sync/SyncRequest.cpp": [
        ("std::string SyncRequest::account() { return KOREADER_STORE.getUsername() + \"@\" + KOREADER_STORE.getBaseUrl(); }\n",
         "bool kindleBare();                // Kindle HAL: no Amazon framework\n"
         "std::string kindleSyncAccount();  // Kindle (KindleKosync.cpp)\n\n"
         "std::string SyncRequest::account() {\n"
         "  if (kindleBare()) return kindleSyncAccount();  // Kindle (tools/build.py)\n"
         "  return KOREADER_STORE.getUsername() + \"@\" + KOREADER_STORE.getBaseUrl();\n"
         "}\n"),
    ],
    # Bare: a refused (not https) server shows its reason instead of bringing
    # Wi-Fi up.
    "src/activities/reader/KOReaderSyncActivity.cpp": [
        ('#include "util/PluginHttp.h"\n',
         '#include "util/PluginHttp.h"\n\n'
         "const char* kindleKosyncRefused();  // Kindle (KindleKosync.cpp)\n"),
        ("  // Past this point every path uses WiFi.\n",
         "  // Kindle (tools/build.py): bare, https only.\n"
         "  if (!pluginEventsOnly) {\n"
         "    if (const char* refused = kindleKosyncRefused()) {\n"
         "      state = SYNC_FAILED;\n"
         "      statusMessage = refused;\n"
         "      requestUpdate();\n"
         "      return;\n"
         "    }\n"
         "  }\n\n"
         "  // Past this point every path uses WiFi.\n"),
    ],
    "src/activities/settings/KOReaderAuthActivity.cpp": [
        ('#include "network/WifiPowerSaveGuard.h"\n',
         '#include "network/WifiPowerSaveGuard.h"\n\n'
         "const char* kindleKosyncRefused();  // Kindle (KindleKosync.cpp)\n"),
        ("  Activity::onEnter();\n\n  // Check if already connected\n",
         "  Activity::onEnter();\n\n"
         "  // Kindle (tools/build.py): bare, https only.\n"
         "  if (const char* refused = kindleKosyncRefused()) {\n"
         "    state = FAILED;\n"
         "    errorMessage = refused;\n"
         "    requestUpdate();\n"
         "    return;\n"
         "  }\n\n"
         "  // Check if already connected\n"),
    ],
    # Kindle one-time steps (tap page-turn defaults, Library re-index; see
    # src/KindleSettings.cpp) right after the saved settings load.
    # Reader menu in groups (src/KindleReaderMenu.h, tested): Go home first,
    # then Go to, This page, Display and More, each under a heading in the
    # list menu; the toolbar's More panel (buildMoreActions) shares the order.
    # Rows that open a screen end in "›".
    "src/activities/reader/EpubReaderMenuActivity.h": [
        ("    DICTIONARY\n  };\n",
         "    DICTIONARY,\n    JUMP_BACK,  // Kindle: Back to previous place (KindleReaderJumpBack.cpp)\n"
         "    SEARCH  // Kindle: search inside the book (KindleBookSearchActivity.cpp)\n  };\n"),
        ("  static constexpr size_t MAX_MENU_ITEMS = 19;\n",
         "  static constexpr size_t MAX_MENU_ITEMS = 21;  // Kindle: + Back to previous place, Search\n"),
        ("    MenuAction action;\n    StrId labelId;\n  };\n",
         "    MenuAction action;\n    StrId labelId;\n"
         "    const char* heading = nullptr;  // Kindle: group heading (KindleReaderMenu.h)\n  };\n"),
    ],
    "src/activities/reader/EpubReaderMenuActivity.cpp": [
        ('#include "ReaderUtils.h"\n',
         '#include "ReaderUtils.h"\n#include "KindleReaderMenu.h"\n'),
        ("    item.label = I18N.get(menuItems[i].labelId);\n",
         "    item.label = kindle_reader_menu::label(menuItems[i].action, I18N.get(menuItems[i].labelId));\n"),
        ("    item.actionValue = static_cast<int16_t>(i);\n    menuRowItems[i] = item;\n",
         "    item.actionValue = static_cast<int16_t>(i);\n"
         "    item.sectionHeading = menuItems[i].heading;  // Kindle\n"
         "    if (kindle_reader_menu::opensScreen(menuItems[i].action)) item.value = \"\\u203A\";\n"
         "    menuRowItems[i] = item;\n"),
        ("  items.push_back({MenuAction::TEXT_SETTINGS, StrId::STR_TEXT_SETTINGS});\n}\n",
         "  items.push_back({MenuAction::TEXT_SETTINGS, StrId::STR_TEXT_SETTINGS});\n"
         "  items.push_back({MenuAction::SEARCH, StrId::STR_SEARCH});  // Kindle\n"
         "  if (kindle_reader_menu::canGoBack()) items.push_back({MenuAction::JUMP_BACK, StrId::STR_NONE_OPT});  // Kindle\n"
         "  kindle_reader_menu::arrange(items);  // Kindle (tools/build.py)\n}\n"),
        # Dyadell: the book's title takes no full stop.
        ('  GUI.drawHeader(renderer, UITheme::getInstance().getHeaderRect(renderer, true, false), title.c_str());\n',
         '  KindleDyadellTheme::nextTitleIsName();  // Kindle\n'
         '  GUI.drawHeader(renderer, UITheme::getInstance().getHeaderRect(renderer, true, false), title.c_str());\n'),
        ('#include "EpubReaderMenuActivity.h"\n',
         '#include "EpubReaderMenuActivity.h"\n'
         '\n'
         '#include "KindleDyadellTheme.h"  // Kindle\n'),
    ],
    # Delete book cache asks first (both the list menu and the More panel end
    # here); the book is laid out again next time and the place is kept.
    # Back to previous place (src/KindleReaderJumpBack.cpp, dyad.ink's
    # src/dyadink/JumpBack.h copied unchanged): the reader notes each page
    # shown and its own re-layout moves; the menu row returns to the page
    # before the last jump.
    "src/activities/reader/EpubReaderActivity.h": [
        ('#include "ReaderToolbarUi.h"\n',
         '#include "ReaderToolbarUi.h"\n#include "dyadink/JumpBack.h"\n'),
        ("  void clearDeferredReposition();\n",
         "  void clearDeferredReposition();\n"
         "  // Kindle (tools/build.py, src/KindleReaderJumpBack.cpp): Back to previous place.\n"
         "  jump_back::Tracker kindleJumpBack;\n"
         "  int kindleJumpBackRepositionedSpine = -1;  // the reader's own move after a re-layout\n"
         "  int kindleJumpBackRepositionedPage = -1;\n"
         "  void kindleNoteShownForJumpBack(int pageCount);\n"
         "  void kindleGoBack();\n"
         "  // Kindle: a footnote opens in a popup (src/KindleReaderNote.cpp); false = follow it.\n"
         "  bool kindleOpenNote(const std::string& href);\n"),
    ],
    "src/activities/reader/EpubReaderActivity.cpp": [
        # Dyadell Home (src/KindleDyadellHome.cpp): closing the book saves
        # where it was left, for Home's "Where you stopped", and flushes
        # today's reading. Under ActivityManager's render lock, before the
        # section goes.
        ("  if (footnoteDepth > 0 && epub) saveLinkStack();\n\n  section.reset();\n",
         "  if (footnoteDepth > 0 && epub) saveLinkStack();\n"
         "  if (section) {  // Kindle\n"
         "    kindleHomeSavePlace(epub.get(), section.get(), currentSpineIndex,\n"
         "                        kindleChapterMinutesLeft(section->estimatedTotalPages(), section->currentPage));\n"
         "  } else {\n"
         "    kindleHomeSavePlace(nullptr, nullptr, 0, -1);  // flushes the reading only\n"
         "  }\n"
         "\n  section.reset();\n"),
        ("EpubReaderActivity::~EpubReaderActivity() {\n",
         "int kindleChapterMinutesLeft(float estimatedPages, int page);  // Kindle: KindleReaderExtras.cpp\n"
         "void kindleHomeSavePlace(const Epub* epub, Section* section, int spine, int minutesLeft);  // Kindle\n"
         "\nEpubReaderActivity::~EpubReaderActivity() {\n"),
        # Footnote popup (plan step 9): the only footnote on the page, the
        # picker's choice and a tapped footnote link show the note over the
        # page; "Go to note" in it is the old jump.
        ("  if (currentPageFootnotes.size() == 1) {\n    navigateToHref(currentPageFootnotes[0].href, true);\n",
         "  if (currentPageFootnotes.size() == 1) {\n"
         "    if (!kindleOpenNote(currentPageFootnotes[0].href)) navigateToHref(currentPageFootnotes[0].href, true);\n"),
        ("    const auto& footnoteResult = std::get<FootnoteResult>(result.data);\n"
         "    navigateToHref(footnoteResult.href, true);\n",
         "    const auto& footnoteResult = std::get<FootnoteResult>(result.data);\n"
         "    if (kindleOpenNote(footnoteResult.href)) return;  // Kindle: the popup\n"
         "    navigateToHref(footnoteResult.href, true);\n"),
        ("      if (link) {\n        navigateToHref(link->href, true);\n",
         "      if (link) {\n        if (!kindleOpenNote(link->href)) navigateToHref(link->href, true);  // Kindle\n"),
        ('    LOG_DBG("ERS", "No pages to render");\n',
         '    LOG_DBG("ERS", "No pages to render");\n'
         "    kindleNoteShownForJumpBack(0);  // Kindle: reading on through an empty chapter is not a jump\n"),
        ("    lastRenderCompleteMs = millis();\n    markPageRendered();\n  }\n",
         "    lastRenderCompleteMs = millis();\n    markPageRendered();\n  }\n"
         "  kindleNoteShownForJumpBack(static_cast<int>(section->pageCount));  // Kindle\n"),
        ("    if (newPage != section->currentPage) {\n      section->currentPage = newPage;\n      changed = true;\n    }\n",
         "    if (newPage != section->currentPage) {\n      section->currentPage = newPage;\n      changed = true;\n"
         "      kindleJumpBackRepositionedSpine = currentSpineIndex;  // Kindle: not a jump\n"
         "      kindleJumpBackRepositionedPage = newPage;\n    }\n"),
        ("    case EpubReaderMenuActivity::MenuAction::GO_HOME: {\n",
         "    case EpubReaderMenuActivity::MenuAction::JUMP_BACK:  // Kindle\n"
         "      kindleGoBack();\n"
         "      break;\n"
         "    case EpubReaderMenuActivity::MenuAction::SEARCH: {  // Kindle: from the page being read\n"
         "      uint32_t offset = 0;\n"
         "      {\n"
         "        RenderLock lock;\n"
         "        if (section) {\n"
         "          offset = section->getVisibleTextOffsetForPage(section->currentPage).value_or(0);\n"
         "        } else if (cachedSpineIndex == currentSpineIndex) {\n"
         "          offset = cachedVisibleTextOffset.value_or(0);\n"
         "        }\n"
         "      }\n"
         "      startActivityForResult(\n"
         "          std::make_unique<KindleBookSearchActivity>(renderer, mappedInput, epub, currentSpineIndex, offset),\n"
         "          progressChangeResultHandler);\n"
         "      break;\n"
         "    }\n"
         "    case EpubReaderMenuActivity::MenuAction::GO_HOME: {\n"),
        ('I18N.get(moreItems[row].labelId) : "";',
         'kindle_reader_menu::label(moreItems[row].action, I18N.get(moreItems[row].labelId)) : "";'),
        ('#include "BookFontSystem.h"\n',
         '#include "BookFontSystem.h"\n#include "KindleBookSearchActivity.h"\n#include "KindleReaderMenu.h"\n#include "activities/util/ConfirmationActivity.h"\n'
         '#include "dyadink/util/PageTurn.h"\n'
         "// Kindle: time left in the chapter and the edge mark (src/KindleReaderExtras.cpp).\n"
         "void kindleSetChapterTimeLeft(float estimatedPages, int page);\n"
         "void kindleClearChapterTimeLeft();\n"
         "void kindleDrawChapterEdge(const GfxRenderer& renderer, int page, int count, int textHeight);\n"),
        # Time left in the chapter beside its page count, and the chapter edge
        # mark (plan step 10; src/KindleReaderExtras.*, tested). The status bar
        # is drawn with every page, so the mark goes with it.
        ("  GUI.drawStatusBar(renderer, bookProgress, currentPage, pageCount, title, 0, textYOffset, true, currentPageBookmarked,\n"
         "                    section ? section->isBuilding() : false);\n}\n",
         "  if (section) kindleSetChapterTimeLeft(section->estimatedTotalPages(), section->currentPage);  // Kindle\n"
         "  GUI.drawStatusBar(renderer, bookProgress, currentPage, pageCount, title, 0, textYOffset, true, currentPageBookmarked,\n"
         "                    section ? section->isBuilding() : false);\n"
         "  kindleClearChapterTimeLeft();  // Kindle: other readers draw no time left\n"
         "  if (section) kindleDrawChapterEdge(renderer, currentPage, static_cast<int>(pageCount), buildViewportHeight);\n}\n"),
        # Chapter-edge page turns (dyad.ink PageTurn.h c5ff9ad0, copied to
        # src/dyadink/util/, tested): a forward turn at the end of a partial
        # cache builds on instead of skipping the rest of the chapter, and an
        # empty chapter is clamped to its start (a backward turn into one
        # asked for page 65535 and kept it, so turning back stayed there).
        ("    if (section->currentPage < section->pageCount - 1 || section->isBuilding()) {\n"
         "      section->currentPage++;",
         "    if (page_turn::forwardStaysInSection(section->currentPage, section->pageCount,\n"
         "                                         section->isBuilding() || section->isPartial())) {  // Kindle\n"
         "      section->currentPage++;"),
        ("  if (!section->isBuilding() && section->pageCount > 0 &&\n"
         "      section->currentPage >= static_cast<int>(section->pageCount)) {\n"
         "    section->currentPage = section->pageCount - 1;\n  }\n",
         "  if (!section->isBuilding()) {  // Kindle: an empty chapter too (PageTurn.h)\n"
         "    section->currentPage = page_turn::clampToSection(section->currentPage, section->pageCount);\n  }\n"),
        ("    case EpubReaderMenuActivity::MenuAction::DELETE_CACHE: {\n"
         "      {\n        RenderLock lock;\n",
         "    case EpubReaderMenuActivity::MenuAction::DELETE_CACHE: {\n"
         "      // Kindle (tools/build.py): ask first.\n"
         "      auto confirm = makeUniqueNoThrow<ConfirmationActivity>(\n"
         '          renderer, mappedInput, "Delete book cache?",\n'
         '          "The book is laid out again when it next opens. Your reading position is kept.", "Cancel",\n'
         '          "Delete");\n'
         "      if (!confirm) return;\n"
         "      startActivityForResult(std::move(confirm), [this](const ActivityResult& result) {\n"
         "      if (result.isCancelled) return;\n"
         "      {\n        RenderLock lock;\n"),
        ("            LOG_ERR(\"ERS\", \"Failed to save progress before cache clear\");\n"
         "          }\n        }\n      }\n      onGoHome();\n      return;\n    }\n",
         "            LOG_ERR(\"ERS\", \"Failed to save progress before cache clear\");\n"
         "          }\n        }\n      }\n      onGoHome();\n      });\n      return;\n    }\n"),
        # Dyadell: a calm message page, not a popup or a bare line, when a chapter
        # cannot be built or a page cannot load (dyad.ink).
        ('    renderer.clearScreen();\n'
         '    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");\n'
         '    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);\n'
         '    GUI.drawPopup(renderer, message ? message : tr(STR_INDEX_FAILED));\n',
         '    renderer.clearScreen();\n'
         '    const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");\n'
         '    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);\n'
         '    if (!message && SETTINGS.uiTheme == CrossPointSettings::KINDLE_DYADELL) {  // Kindle\n'
         '      KindleDyadellTheme::drawMessagePage(renderer, tr(STR_KINDLE_BOOK_WONT_OPEN), tr(STR_KINDLE_BOOK_WONT_OPEN_BODY));\n'
         '      renderer.displayBuffer();\n'
         '      automaticPageTurnActive = false;\n'
         '      return;\n'
         '    }\n'
         '    GUI.drawPopup(renderer, message ? message : tr(STR_INDEX_FAILED));\n'),
        ('        renderer.drawCenteredText(UI_12_FONT_ID, 300, tr(STR_PAGE_LOAD_ERROR), true, EpdFontFamily::BOLD);\n',
         '        if (SETTINGS.uiTheme == CrossPointSettings::KINDLE_DYADELL) {  // Kindle\n'
         '          KindleDyadellTheme::drawMessagePage(renderer, tr(STR_KINDLE_PAGE_WONT_LOAD), tr(STR_KINDLE_PAGE_WONT_LOAD_BODY));\n'
         '        } else {\n'
         '          renderer.drawCenteredText(UI_12_FONT_ID, 300, tr(STR_PAGE_LOAD_ERROR), true, EpdFontFamily::BOLD);\n'
         '        }\n'),
        ('#include "EpubReaderActivity.h"\n',
         '#include "EpubReaderActivity.h"\n'
         '\n'
         '#include "KindleDyadellTheme.h"  // Kindle\n'),
    ],
    # Progress saves: rename replaces the old file atomically on the
    # Kindle's filesystems (POSIX), unlike SdFat's; removing it first left a
    # window with no saved position at all.
    "src/activities/reader/ProgressFile.h": [
        ("  Storage.remove(finalPath.c_str());\n  if (!Storage.rename(tmpPath.c_str(), finalPath.c_str())) {",
         "  // Kindle (tools/build.py): rename replaces it atomically; no remove first.\n"
         "  if (!Storage.rename(tmpPath.c_str(), finalPath.c_str())) {"),
    ],
    "src/main.cpp": [
        # A fast-loop screen waits up to 5 ms for input instead of spinning
        # (kindleBusyWait, src/HalGPIO.cpp); the reader's build still yields.
        ("    yield();                             // Give FreeRTOS a chance to run tasks, but return immediately\n",
         "    kindleBusyWait(activityManager.isReaderActivity());  // Kindle: not a 1 kHz spin\n"),
        # Keep-awake holds (File transfer, Calibre, Wi-Fi selection, the
        # keyboard) count only while a touch or a server request came
        # recently (src/KindleAwakeHold.h); left open they held the Kindle
        # awake until the battery ran out.
        ("  if (userInput || activityManager.preventAutoSleep() || debugWifiConnecting ||\n",
         "  // Kindle: called every frame (it records the input), so not after ||.\n"
         "  if (kindleHoldAwake(userInput, activityManager.preventAutoSleep()) || userInput || debugWifiConnecting ||\n"),
        # Home > Power > Sleep: sleep as for a power-button sleep click.
        ("  } else if (mappedInputManager.powerSleepClick()) {\n    enterDeepSleep();\n",
         "  } else if (mappedInputManager.powerSleepClick() || kindleTakeSleepRequest()) {  // Kindle: Power > Sleep\n"
         "    enterDeepSleep();\n"),
        ("  SETTINGS.loadFromFile();\n  // Push the saved timezone",
         "  SETTINGS.loadFromFile();\n  kindleApplySettingsDefaultsOnce();\n  // Push the saved timezone"),
        # Bare: Sync on sleep through the reader's own link (KindleKosync.cpp):
        # one time cap (kSleepSyncCapMs) for joining and every request, the
        # firmware's 20% battery rule, and the link down again before the
        # suspend however the sync ends. The firmware's join (saved networks
        # from its credential store, off on bare) is not used there.
        ("// Sync On Sleep: syncs the book the reader was showing.",
         "bool kindleBare();             // Kindle HAL: no Amazon framework\n"
         "bool kindleSleepSyncBegin();   // Kindle (KindleKosync.cpp)\n"
         "void kindleSleepSyncEnd();     // Kindle (KindleKosync.cpp)\n\n"
         "// Sync On Sleep: syncs the book the reader was showing."),
        ("  if (!joinWifiForSleep(false)) return;\n",
         "  // Kindle (tools/build.py): bare = the reader's link under one time cap.\n"
         "  struct KindleSleepSyncEnd {\n"
         "    ~KindleSleepSyncEnd() {\n"
         "      if (kindleBare()) kindleSleepSyncEnd();\n"
         "    }\n"
         "  } kindleSleepSyncEndGuard;\n"
         "  if (kindleBare()) {\n"
         "    uint16_t battery = 0;\n"
         "    if (powerManager.readBatteryPercentage(battery) && battery < 20) {\n"
         "      LOG_INF(\"SLP\", \"Sync on sleep skipped: battery %u%% is below 20%%\", battery);\n"
         "      return;\n"
         "    }\n"
         "    if (!kindleSleepSyncBegin()) return;\n"
         "  } else if (!joinWifiForSleep(false)) {\n"
         "    return;\n"
         "  }\n"),
        ("\nvoid enterDeepSleep(bool fromTimeout = false) {",
         "\nvoid kindleApplySettingsDefaultsOnce();  // Kindle HAL (KindleSettings.cpp)\n"
         "bool kindleTakeSleepRequest();  // Kindle HAL: Home > Power > Sleep\n"
         "bool kindleHoldAwake(bool userInput, bool hold);  // Kindle (KindleAwakeHold.cpp)\n"
         "void kindleBusyWait(bool readerBuilding);  // Kindle HAL (HalGPIO.cpp)\n"
         "void kindleIdleWait();  // Kindle HAL (HalGPIO.cpp)\n"
         "void enterDeepSleep(bool fromTimeout = false) {"),
        # Idle (3 s without input): instead of waking every 10 ms to look for
        # a button, block until the touchscreen or power key has an event, or
        # 500 ms pass (cover sensor, clock, timers). Saves CPU wakeups.
        ("      const unsigned long idleStart = millis();\n"
         "      while (millis() - idleStart < 50) {\n"
         "        delay(10);\n"
         "        if (gpio.rawInputActive() || gpio.consumeTouchEdge()) break;\n"
         "      }\n",
         "      kindleIdleWait();\n"),
        # Dyadell's Archivo faces (src/KindleDyadellFonts.*): the label and title
        # faces, and the UI set for the theme, before the font system starts.
        ('#include <builtinFonts/all.h>\n',
         '#include <builtinFonts/all.h>\n'
         '#include "KindleDyadellFonts.h"  // Kindle\n'),
        ('  sdFontSystem.begin(renderer, smallFontFamily, ui10FontFamily, ui12FontFamily);\n',
         "  kindleDyadellFontsBegin();  // Kindle: sdFontSystem.begin() with the theme's UI faces\n"),
    ],
    # Kindle reader touch layout. Swipes work as in stock CrossPoint (sideways
    # = pages, bottom-edge up = menu). Taps; strips are 1/12 of the height:
    #   top strip:    centre third = light (ActivityManager), corners = pages
    #   bottom strip: centre third = reader menu, corners = pages
    #   (Home is the two-finger tap, handled in the HAL)
    #   elsewhere:    left third = previous page, rest = next page
    "src/activities/reader/ReaderUtils.h": [
        # Kindle: taps always turn pages, alongside swipes. "Swipe only" is
        # the firmware default, so a reset settings file would otherwise
        # silently drop tap page turns.
        ("inline bool gestureAllowsTap(const uint8_t gesture) {\n"
         "  return gesture == CrossPointSettings::TAP_AND_SWIPE || gesture == CrossPointSettings::TAP_ONLY ||\n"
         "         gesture == CrossPointSettings::INVERTED_TAP;\n"
         "}\n",
         "inline bool gestureAllowsTap(const uint8_t gesture) {\n"
         "  (void)gesture;  // Kindle: always (see tools/build.py)\n"
         "  return true;\n"
         "}\n"),
        # Swipe up from the bottom edge also opens the menu (the menu lives at
        # the bottom), alongside the bottom-centre tap.
        ("  if (SETTINGS.showReaderMenu == CrossPointSettings::READER_MENU_SWIPE_UP && input.wasReaderMenuSwipeUp()) {\n",
         "  if (input.wasReaderMenuSwipeUp()) {  // Kindle: whatever showReaderMenu says\n"),
        ("  const int zoneWidth = width / 3;\n  const int zoneHeight = height / 3;\n"
         "  return x >= zoneWidth && x < width - zoneWidth && y >= zoneHeight && y < height - zoneHeight;\n",
         "  // Kindle: the bottom-centre third of the bottom strip opens the menu.\n"
         "  return y >= height - height / 12 && x >= width / 3 && x < width - width / 3;\n"),
        ("  const int width = renderer.getScreenWidth();\n  const int height = renderer.getScreenHeight();\n"
         "  // Reserve the centered reader-menu tap target",
         "  const int width = renderer.getScreenWidth();\n  const int height = renderer.getScreenHeight();\n"
         "  // Kindle: bottom-centre = menu (isTouchMenuTap), top-centre = light\n"
         "  // (ActivityManager). The strip corners turn pages like the page below.\n"
         "  const bool kTop = y < height / 12, kBottom = y >= height - height / 12;\n"
         "  const bool kCentre = x >= width / 3 && x < width - width / 3;\n"

         "  if ((kBottom || kTop) && kCentre) return result;\n"
         "  // Reserve the centered reader-menu tap target"),
        ("  if (reserveReaderMenuTap && SETTINGS.showReaderMenu == CrossPointSettings::READER_MENU_TAP && x >= width / 3 &&\n"
         "      x < width - width / 3 && y >= height / 3 && y < height - height / 3) {\n",
         "  // Kindle: no centre menu zone (the menu is the bottom strip).\n"
         "  if (false && reserveReaderMenuTap) {\n"),
    ],
    # Light: a tap on the top-centre third of the top strip, on any screen
    # (stock CrossPoint: a tap on the status bar of a few screens). The corners
    # stay free for the header back arrow in menus and turn pages in the
    # reader. Also tells the HAL which screen is showing (the left-edge Back
    # strip is for menus only, not the reader or keyboard).
    #
    # Bare system: every push and every screen that closes is reported
    # (src/KindleLink.cpp): the screen a "Connecting to Wi-Fi…" step was
    # pushed over owns the reader's Wi-Fi link, which goes down when that
    # screen closes, whether or not the feature disconnected; File transfer
    # and Calibre close their firewall and servers first (KindleServe.h).
    # File transfer goes Home on a bare system with the servers off.
    "src/activities/ActivityManager.cpp": [
        ('#include "ActivityManager.h"\n',
         '#include "ActivityManager.h"\n\nvoid kindleSetActivity(const char* name, bool reader);  // Kindle HAL\n'
         'void kindleActivityPushedOver(const void* parent);  // Kindle (KindleLink.cpp)\n'
         'void kindleActivityExiting(const void* activity);   // Kindle (KindleLink.cpp)\n'
         'bool kindleBare();                                  // Kindle HAL\n'
         'bool kindleNoFileTransfer();                        // Kindle HAL: bare, servers off\n'),
        ("          stackActivities.back()->onExit();\n",
         "          kindleActivityExiting(stackActivities.back().get());  // Kindle\n"
         "          stackActivities.back()->onExit();\n"),
        ("        stackActivities.push_back(std::move(currentActivity));\n",
         "        stackActivities.push_back(std::move(currentActivity));\n"
         "        kindleActivityPushedOver(stackActivities.back().get());  // Kindle\n"),
        ("    currentActivity->onExit();\n    currentActivity.reset();\n",
         "    kindleActivityExiting(currentActivity.get());  // Kindle\n"
         "    currentActivity->onExit();\n    currentActivity.reset();\n"),
        # Dyadell's breadcrumb follows the screen stack (dyad.ink f97663a4).
        ('#include "ActivityManager.h"\n\n',
         '#include "ActivityManager.h"\n\n#include "dyadink/Breadcrumbs.h"  // Kindle\n'),
        ("        stackActivities.pop_back();\n        LOG_DBG(\"ACT\", \"Popped from activity stack",
         "        stackActivities.pop_back();\n        breadcrumbs::pop();  // Kindle\n"
         "        LOG_DBG(\"ACT\", \"Popped from activity stack"),
        ("      } else if (pendingAction == PendingAction::Push) {\n",
         "        breadcrumbs::reset(pendingActivity->isHomeActivity());  // Kindle\n"
         "      } else if (pendingAction == PendingAction::Push) {\n"),
        ("        HeaderBackTapTarget::clear();\n        LOG_DBG(\"ACT\", \"Pushed",
         "        HeaderBackTapTarget::clear();\n"
         "        // Kindle: Home and the reading page draw no titled header; name them\n"
         "        // so the pushed screen's breadcrumb says where Back goes.\n"
         "        if (stackActivities.back()->isHomeActivity()) breadcrumbs::noteTitle(tr(STR_HOME_SHORTCUT));\n"
         "        if (stackActivities.back()->isReaderActivity()) breadcrumbs::noteTitle(tr(STR_BOOK));\n"
         "        breadcrumbs::push();  // Kindle\n"
         "        LOG_DBG(\"ACT\", \"Pushed"),
        ("void ActivityManager::goToFileTransfer() {\n",
         "void ActivityManager::goToFileTransfer() {\n"
         "  if (kindleNoFileTransfer()) {  // Kindle: bare with the servers off\n"
         "    goHome();\n"
         "    return;\n"
         "  }\n"),
        ("void ActivityManager::goToJoinNetwork() {\n",
         "void ActivityManager::goToJoinNetwork() {\n"
         "  if (kindleNoFileTransfer()) {  // Kindle: as goToFileTransfer\n"
         "    goHome();\n"
         "    return;\n"
         "  }\n"),
        ("  if (currentActivity && pendingAction == PendingAction::None) {\n    if (!currentActivity->isHomeActivity() && mappedInput.wasHomeGesture()) {",
         "  if (currentActivity && pendingAction == PendingAction::None) {\n"
         "    // Kindle: the reading page itself, not screens stacked over a book\n"
         "    // (they get the left Back strip like any menu).\n"
         "    kindleSetActivity(currentActivity->name.c_str(), isForegroundReader());\n"
         "    if (!currentActivity->isHomeActivity() && mappedInput.wasHomeGesture()) {"),
        ("    if (mappedInput.hasTouch() && (currentActivity->name == \"Home\" || currentActivity->name == \"FileBrowser\" ||\n"
         "                                   currentActivity->name == \"Settings\" || currentActivity->name == \"SettingsList\" ||\n"
         "                                   currentActivity->name == \"NetworkModeSelection\")) {",
         "    if (mappedInput.hasTouch()) {"),
        ("      statusBarTap = mappedInput.wasScreenTapped(tx, ty) && ty < 44 && !HeaderBackTapTarget::contains(tx, ty);",
         "      statusBarTap = mappedInput.wasScreenTapped(tx, ty) && ty < renderer.getScreenHeight() / 12 &&\n"
         "                     !HeaderBackTapTarget::contains(tx, ty) &&\n"
         "                     tx >= renderer.getScreenWidth() / 3 &&\n"
         "                     tx < renderer.getScreenWidth() - renderer.getScreenWidth() / 3;"),
        # Swap the UI faces when the theme changed, under the render lock as the
        # UI font recovery below does.
        ('#include "dyadink/Breadcrumbs.h"  // Kindle\n',
         '#include "dyadink/Breadcrumbs.h"  // Kindle\n'
         '#include "KindleDyadellFonts.h"  // Kindle\n'),
        ('void ActivityManager::loop() {\n',
         'void ActivityManager::loop() {\n'
         '  if (kindleDyadellFontsPoll()) {  // Kindle\n'
         '    refreshSharedUiThemeTokens(makeUiTarget(renderer));\n'
         '    requestUpdate();\n'
         '  }\n'),
    ],
    # Kindle system and jailbreak folders at the top of the drive: left out of
    # the Library and hidden in Browse Files. Keep both lists the same, and
    # bump the .kindle-library-N marker in src/KindleSettings.cpp when they
    # change. (Dot files and folders are already skipped by the Library;
    # Browse Files hides them unless "show hidden files" is on.)
    "lib/LibraryIndex/LibraryBuilder.cpp": [
        ('  constexpr std::string_view ROOTS[] = {"fonts", "dictionaries", "plugins", "sleep", "sleep-overlay"};\n',
         '  constexpr std::string_view ROOTS[] = {"fonts", "dictionaries", "plugins", "sleep", "sleep-overlay",\n'
         '                                       // Kindle system and jailbreak folders\n'
         '                                       "audible", "screenshots", "system", "voice", "extensions",\n'
         '                                       "koreader", "apps", "mrpackages", "mesquito", "libkh"};\n'),
    ],
    "src/activities/home/FileBrowserActivity.cpp": [
        ("    if ((!SETTINGS.showHiddenFiles && fileNameBuffer[0] == '.') ||\n"
         "        strcmp(fileNameBuffer.get(), \"System Volume Information\") == 0) {\n",
         "    if ((!SETTINGS.showHiddenFiles && fileNameBuffer[0] == '.') ||\n"
         "        strcmp(fileNameBuffer.get(), \"System Volume Information\") == 0 ||\n"
         "        (isDirectory && basepath == \"/\" && kindleIsSystemFolder(fileNameBuffer.get()))) {\n"),
        ("void FileBrowserActivity::loadFiles() {\n",
         "// Kindle system folders at the top of the drive, hidden from Browse Files.\n"
         "static bool kindleIsSystemFolder(const char* name) {\n"
         "  for (const char* folder : {\"audible\", \"fonts\", \"screenshots\", \"system\", \"voice\",\n"
         "                             \"extensions\", \"koreader\", \"apps\", \"mrpackages\", \"mesquito\", \"libkh\"}) {\n"
         "    if (strcasecmp(name, folder) == 0) return true;\n"
         "  }\n"
         "  return false;\n"
         "}\n\n"
         "void FileBrowserActivity::loadFiles() {\n"),
        # Dyadell: a folder's name takes no full stop (dyad.ink), nor the root's.
        ('  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, folderName.c_str());\n',
         '  // Kindle: the root is "Kindle" here, a name too.\n'
         '  if (mode != Mode::PickFirmware) KindleDyadellTheme::nextTitleIsName();  // Kindle\n'
         '  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, folderName.c_str());\n'),
        ('#include "FileBrowserActivity.h"\n',
         '#include "FileBrowserActivity.h"\n'
         '\n'
         '#include "KindleDyadellTheme.h"  // Kindle\n'),
        # Dyadell (dyad.ink 776ab55d): the path footer's rule and text on the page's
        # margins, the rule as thick as the header's.
        ('    screen.target().fill(fui::Rect{band.x, band.y, band.width, 3}, fui::Paint::solid(fui::Color::Black));\n',
         '    const bool dyadell = SETTINGS.uiTheme == CrossPointSettings::KINDLE_DYADELL;  // Kindle\n'
         '    const int dyMargin = KindleDyadellTheme::margin();\n'
         '    const int pathLeft = dyadell ? dyMargin : band.x + metrics.contentSidePadding;\n'
         '    if (dyadell) {\n'
         '      screen.target().fill(fui::Rect{static_cast<int16_t>(dyMargin), band.y,\n'
         '                                     static_cast<int16_t>(renderer.getScreenWidth() - 2 * dyMargin),\n'
         '                                     static_cast<int16_t>(kindle_geometry::crispPx(1))},\n'
         '                           fui::Paint::solid(fui::Color::Black));\n'
         '    } else {\n'
         '      screen.target().fill(fui::Rect{band.x, band.y, band.width, 3}, fui::Paint::solid(fui::Color::Black));\n'
         '    }\n'),
        ('    const int pathMaxWidth = band.width - metrics.contentSidePadding * 2;\n',
         '    const int pathMaxWidth =\n'
         '        dyadell ? renderer.getScreenWidth() - 2 * dyMargin : band.width - metrics.contentSidePadding * 2;  // Kindle\n'),
        ('    renderer.drawText(SMALL_FONT_ID, band.x + metrics.contentSidePadding, pathY, pathDisplay);\n',
         '    renderer.drawText(SMALL_FONT_ID, pathLeft, pathY, pathDisplay);  // Kindle: pathLeft\n'),
        ('#include "KindleDyadellTheme.h"  // Kindle\n',
         '#include "KindleDyadellTheme.h"  // Kindle\n'
         '#include "KindleGeometry.h"      // Kindle\n'),
    ],
    # Password fields (InputType::Password; Settings > "Wi-Fi" (bare) types a
    # Wi-Fi password here, src/KindleWifiActivity.cpp):
    # the typed text is not left behind in freed memory. The field's buffer
    # is reserved up front, so typing never moves it (the copy a move leaves
    # behind is never wiped); on OK the text goes out in one heap buffer
    # (moves only pass its pointer on, so the receiver wipes the one copy)
    # and the field and the by-value copy are zeroed; on any exit the field
    # is zeroed. Other input types are unchanged.
    "src/activities/util/KeyboardEntryActivity.cpp": [
        ("namespace {\n\nconstexpr fui::ActionId ACTION_KEY = 1;\n",
         "namespace {\n\n"
         "// Kindle (tools/build.py): zero a password's whole buffer, also past its end.\n"
         "void kindleWipe(std::string& s) {\n"
         "  s.resize(s.capacity(), '\\0');\n"
         "  volatile char* p = &s[0];\n"
         "  for (size_t i = 0; i < s.size(); ++i) p[i] = '\\0';\n"
         "  s.clear();\n"
         "}\n\n"
         "constexpr fui::ActionId ACTION_KEY = 1;\n"),
        ("  Activity::onEnter();\n  cursorPos = text.length();\n",
         "  Activity::onEnter();\n"
         "  // Kindle: room for the longest password, so typing never reallocates.\n"
         "  if (inputType == InputType::Password) text.reserve(std::max<size_t>(maxLength, 64) + 1);\n"
         "  cursorPos = text.length();\n"),
        ("void KeyboardEntryActivity::onExit() { Activity::onExit(); }\n",
         "void KeyboardEntryActivity::onExit() {\n"
         "  if (inputType == InputType::Password) kindleWipe(text);  // Kindle\n"
         "  Activity::onExit();\n"
         "}\n"),
        ("void KeyboardEntryActivity::onComplete(std::string text) {\n"
         "  setResult(KeyboardResult{std::move(text)});\n",
         "void KeyboardEntryActivity::onComplete(std::string text) {\n"
         "  if (inputType == InputType::Password) {\n"
         "    // Kindle: one heap buffer (never the inline one, whose bytes a move\n"
         "    // copies and leaves behind) carries the text to the receiver.\n"
         "    std::string out;\n"
         "    out.reserve(std::max<size_t>(text.size(), 64) + 1);\n"
         "    out.assign(text);\n"
         "    kindleWipe(text);\n"
         "    kindleWipe(this->text);\n"
         "    cursorPos = 0;\n"
         "    setResult(KeyboardResult{std::move(out)});\n"
         "    finish();\n"
         "    return;\n"
         "  }\n"
         "  setResult(KeyboardResult{std::move(text)});\n"),
    ],
    # Reader Screen Margin: the firmware stops at 40 px per side, made for 4"
    # screens. On the 10.2" Scribe that leaves lines far too long to read
    # comfortably, so allow up to 250 (the setting is a uint8_t). Same step;
    # the option list just gets longer.
    "src/CrossPointSettings.h": [
        ("static constexpr uint8_t SCREEN_MARGIN_MAX = 40;",
         "static constexpr uint8_t SCREEN_MARGIN_MAX = 250;  // Kindle: 40 upstream (tools/build.py)"),
        # Sleep screen layouts (plan step 11, src/KindleSleepScreen.cpp): three
        # values after upstream's, so a saved number keeps its meaning.
        ("    COVER_TRANSPARENT = 8,\n    SLEEP_SCREEN_MODE_COUNT\n",
         "    COVER_TRANSPARENT = 8,\n"
         "    KINDLE_SLEEP_BOOK_INFO = 9,   // Kindle: src/KindleSleepScreen.cpp\n"
         "    KINDLE_SLEEP_HIGHLIGHT = 10,  // Kindle\n"
         "    KINDLE_SLEEP_ROTATE = 11,     // Kindle\n"
         "    SLEEP_SCREEN_MODE_COUNT\n"),
        # Dyadell (plan step 12): Cover Grid's value, the default for new files.
        ("  enum UI_THEME { CLASSIC = 0, LYRA = 1, LYRA_3_COVERS = 2, ROUNDEDRAFF = 3, COVER_GRID = 4 };\n",
         "  enum UI_THEME {\n"
         "    CLASSIC = 0,\n"
         "    LYRA = 1,\n"
         "    LYRA_3_COVERS = 2,\n"
         "    ROUNDEDRAFF = 3,\n"
         "    COVER_GRID = 4,\n"
         "    KINDLE_DYADELL = 4,  // Kindle: Dyadell takes Cover Grid's value (src/KindleDyadellTheme.h)\n"
         "  };\n"),
        ("  uint8_t uiTheme = LYRA;\n", "  uint8_t uiTheme = KINDLE_DYADELL;  // Kindle: LYRA upstream\n"),
    ],
    # Sleep screen layouts: the labels of the port's three values
    # (i18n/english-additions.yaml).
    "src/SettingsList.cpp": [
        ("    values[CrossPointSettings::COVER_TRANSPARENT] = StrId::STR_COVER_TRANSPARENT;\n",
         "    values[CrossPointSettings::COVER_TRANSPARENT] = StrId::STR_COVER_TRANSPARENT;\n"
         "    values[CrossPointSettings::KINDLE_SLEEP_BOOK_INFO] = StrId::STR_KINDLE_SLEEP_BOOK_INFO;  // Kindle\n"
         "    values[CrossPointSettings::KINDLE_SLEEP_HIGHLIGHT] = StrId::STR_KINDLE_SLEEP_HIGHLIGHT;  // Kindle\n"
         "    values[CrossPointSettings::KINDLE_SLEEP_ROTATE] = StrId::STR_KINDLE_SLEEP_ROTATE;        // Kindle\n"),
    ],
    # Sleep screen layouts (plan step 11; src/KindleSleepScreen.cpp): the
    # firmware's screen is drawn by kindleEnterFirmware (upstream's onEnter
    # body), then the If found footer over any fresh screen; Book info,
    # Highlight and Rotate draw in kindleRenderLayout; a cover screen with no
    # cover draws the jacket.
    "src/activities/boot_sleep/SleepActivity.h": [
        ("  void renderBlankSleepScreen() const;\n",
         "  void renderBlankSleepScreen() const;\n"
         "  // Kindle: src/KindleSleepScreen.cpp\n"
         "  void kindleEnterFirmware();\n"
         "  void kindleRenderLayout() const;\n"
         "  void kindleRenderNoCover() const;\n"
         "  void kindleDrawIfFoundFooter() const;\n"),
    ],
    "src/activities/boot_sleep/SleepActivity.cpp": [
        ("void SleepActivity::onEnter() {\n  Activity::onEnter();\n\n",
         "void SleepActivity::onEnter() {\n  Activity::onEnter();\n"
         "  kindleEnterFirmware();      // Kindle: upstream's onEnter\n"
         "  kindleDrawIfFoundFooter();  // Kindle: src/KindleSleepScreen.cpp\n"
         "}\n\n"
         "void SleepActivity::kindleEnterFirmware() {\n"),
        ("    default:\n      return renderDefaultSleepScreen();\n  }\n}\n\nbool SleepActivity::renderCustomSleepBmp",
         "    case CrossPointSettings::SLEEP_SCREEN_MODE::KINDLE_SLEEP_BOOK_INFO:  // Kindle\n"
         "    case CrossPointSettings::SLEEP_SCREEN_MODE::KINDLE_SLEEP_HIGHLIGHT:\n"
         "    case CrossPointSettings::SLEEP_SCREEN_MODE::KINDLE_SLEEP_ROTATE:\n"
         "      return kindleRenderLayout();\n"
         "    default:\n      return renderDefaultSleepScreen();\n  }\n}\n\nbool SleepActivity::renderCustomSleepBmp"),
        ("    default:\n      renderNoCoverSleepScreen = &SleepActivity::renderDefaultSleepScreen;\n",
         "    default:  // Kindle: a book with no cover sleeps on its jacket\n"
         "      renderNoCoverSleepScreen = &SleepActivity::kindleRenderNoCover;\n"),
    ],
    # Bare system: a catalogue fetch or download that curl refused (TLS not
    # trusted, no CA certificates, too large, not http/https) says why on
    # the error screen instead of the firmware's "Failed to parse feed" (an
    # empty answer looks like a bad feed). Words only (src/KindleFetch.cpp).
    # Framework mode keeps the firmware's text.
    "src/activities/CatalogActivity.cpp": [
        ("void CatalogActivity::fail(const StrId message, const std::string& detail) {\n"
         "  state = State::ERROR;\n",
         "bool kindleBare();                      // Kindle HAL (tools/build.py)\n"
         "const char* kindleTakeFetchFailure();  // Kindle (src/KindleFetch.cpp)\n"
         "\n"
         "void CatalogActivity::fail(const StrId message, const std::string& detail) {\n"
         "  state = State::ERROR;\n"
         "  // Kindle: a refused fetch names its reason (bare system only).\n"
         "  const char* refused = kindleTakeFetchFailure();\n"
         "  if (refused && kindleBare()) {\n"
         "    const StrId shown = message == StrId::STR_PARSE_FEED_FAILED ? StrId::STR_FEED_UNREACHABLE : message;\n"
         "    errorMessage = std::string(I18N.get(shown)) + \" (\" + refused + \")\";\n"
         "    requestUpdate();\n"
         "    return;\n"
         "  }\n"),
    ],
    # The framebuffer byte index was 16-bit: fine for 800x480 (48 KB), but it
    # wraps on the Kindle's larger buffer, scattering book images.
    "lib/Epub/Epub/converters/DirectPixelWriter.h": [
        ("const uint16_t byteIndex = static_cast<uint16_t>(sy * displayWidthBytes + (phyX >> 3));",
         "const uint32_t byteIndex = static_cast<uint32_t>(sy * displayWidthBytes + (phyX >> 3));"),
    ],
    # Two-finger tap (the Home key here, KindleInput.cpp) is always Home: it
    # is the one way back from any screen, so its tap action is not a
    # setting. Double tap stays configurable; long press never fires (longer
    # two-finger holds do nothing), so Settings > Controls > Home button
    # shows only "Double tap".
    # The selection highlight is a black bar with white text (InvertFill),
    # not Lyra's light pill: that is a 1-bit LightGray dither, and scaled up
    # to the panel (125% PW3, 200% Scribe) it turns to a muddy moire behind
    # the text. Pure black and white also suits the fast (GL16) refresh a
    # tap uses. Lyra Extended copies these metrics; popups and confirm
    # dialogs follow with a black pill.
    "src/components/themes/lyra/LyraTheme.h": [
        ("                                 .listSelectionStyle = 1,  // light pill\n",
         "                                 .listSelectionStyle = 0,  // Kindle: invert fill (a dither blurs when scaled)\n"),
    ],
    # Home draws its own selection (rows and the recent-book tile), also a
    # LightGray dither: black there too, with white text and icons
    # (drawIcon gains a colour, default black, so other callers keep theirs).
    "lib/GfxRenderer/GfxRenderer.h": [
        ("  void drawIcon(const uint8_t bitmap[], int x, int y, int size) const;\n",
         "  void drawIcon(const uint8_t bitmap[], int x, int y, int size, bool black = true) const;  // Kindle: colour\n"),
    ],
    "lib/GfxRenderer/GfxRenderer.cpp": [
        ("void GfxRenderer::drawIcon(const uint8_t bitmap[], const int x, const int y, const int size) const {\n",
         "void GfxRenderer::drawIcon(const uint8_t bitmap[], const int x, const int y, const int size, const bool black) const {\n"),
        ("        drawPixel(x + (size - 1 - row), y + col, true);\n",
         "        drawPixel(x + (size - 1 - row), y + col, black);\n"),
    ],
    # Home icons for "USB transfer" and "Power": the firmware has a UIIcon::Usb (used by
    # the network mode list) but Lyra's Home rows draw only the icons below,
    # so it would have none. src/KindleUsbIcon.h holds the 32x32 Lucide "usb"
    # glyph in the Home icon format. Lyra3Covers inherits this drawButtonMenu;
    # Classic and RoundedRaff draw no row icons; the Cover Grid tab bar has a
    # fixed list of five tabs (no Exit / USB transfer tab), see docs/manual.md.
    "src/components/themes/lyra/LyraTheme.cpp": [
        ('#include "components/icons/wifi.h"\n',
         '#include "components/icons/wifi.h"\n#include "KindleUsbIcon.h"\n#include "KindlePowerIcon.h"\n'),
        ("    case UIIcon::Blocks:\n      return BlocksIcon;\n    default:\n",
         "    case UIIcon::Blocks:\n      return BlocksIcon;\n    case UIIcon::Usb:\n      return KindleUsbIcon;\n"
         "    case UIIcon::Power:\n      return KindlePowerIcon;\n    default:\n"),
        ("      renderer.fillRoundedRect(tileX, tileY, tileWidth, hPaddingInSelection, cornerRadius, true, true, false, false,\n"
         "                               Color::LightGray);\n"
         "      renderer.fillRectDither(tileX, tileY + hPaddingInSelection, hPaddingInSelection,\n"
         "                              LyraMetrics::values.homeCoverHeight, Color::LightGray);\n"
         "      renderer.fillRectDither(tileX + hPaddingInSelection + coverWidth, tileY + hPaddingInSelection,\n"
         "                              tileWidth - hPaddingInSelection - coverWidth, LyraMetrics::values.homeCoverHeight,\n"
         "                              Color::LightGray);\n"
         "      renderer.fillRoundedRect(tileX, tileY + LyraMetrics::values.homeCoverHeight + hPaddingInSelection, tileWidth,\n"
         "                               hPaddingInSelection, cornerRadius, false, false, true, true, Color::LightGray);\n",
         "      // Kindle: a black outline, not a LightGray dither fill (it blurs when\n"
         "      // scaled to the panel); the text stays black.\n"
         "      renderer.drawRoundedRect(tileX, tileY, tileWidth, tileHeight, 4, cornerRadius, true);\n"),
        ("      renderer.fillRoundedRect(tileRect.x, tileRect.y, tileRect.width, tileRect.height, cornerRadius, Color::LightGray);\n",
         "      renderer.fillRoundedRect(tileRect.x, tileRect.y, tileRect.width, tileRect.height, cornerRadius, Color::Black);\n"),
        ("        renderer.drawIcon(iconBitmap, textX, textY, mainMenuIconSize);\n",
         "        renderer.drawIcon(iconBitmap, textX, textY, mainMenuIconSize, !selected);\n"),
        ("    renderer.drawText(UI_12_FONT_ID, textX, textY, label, true);\n",
         "    renderer.drawText(UI_12_FONT_ID, textX, textY, label, !selected);\n"),
        # Home rows drawn at the adjusted height (at least 9 mm, src/KindleTouch.cpp),
        # the one HomeActivity's touch rows use.
        ('    Rect tileRect = Rect{rect.x + LyraMetrics::values.contentSidePadding,\n                         rect.y + i * (LyraMetrics::values.menuRowHeight + LyraMetrics::values.menuSpacing), tileWidth,\n                         LyraMetrics::values.menuRowHeight};\n\n    const bool selected = selectedIndex == i;\n\n    if (selected) {\n      renderer.fillRoundedRect(tileRect.x, tileRect.y, tileRect.width, tileRect.height, cornerRadius, Color::Black);\n    }\n\n    std::string labelStr = buttonLabel(i);\n    const char* label = labelStr.c_str();\n    int textX = tileRect.x + 16;\n    const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);\n    const int textY = tileRect.y + (LyraMetrics::values.menuRowHeight - lineHeight) / 2;\n',
         '    Rect tileRect = Rect{rect.x + LyraMetrics::values.contentSidePadding,\n                         rect.y + i * (UITheme::getInstance().getMetrics().menuRowHeight + UITheme::getInstance().getMetrics().menuSpacing), tileWidth,\n                         UITheme::getInstance().getMetrics().menuRowHeight};\n\n    const bool selected = selectedIndex == i;\n\n    if (selected) {\n      renderer.fillRoundedRect(tileRect.x, tileRect.y, tileRect.width, tileRect.height, cornerRadius, Color::Black);\n    }\n\n    std::string labelStr = buttonLabel(i);\n    const char* label = labelStr.c_str();\n    int textX = tileRect.x + 16;\n    const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);\n    const int textY = tileRect.y + (UITheme::getInstance().getMetrics().menuRowHeight - lineHeight) / 2;\n'),
    ],
    "src/components/themes/lyra/Lyra3CoversTheme.cpp": [
        ("        renderer.fillRoundedRect(tileX, tileY, tileWidth, hPaddingInSelection, cornerRadius, true, true, false, false,\n"
         "                                 Color::LightGray);\n"
         "        renderer.fillRectDither(tileX, tileY + hPaddingInSelection, hPaddingInSelection,\n"
         "                                Lyra3CoversMetrics::values.homeCoverHeight, Color::LightGray);\n"
         "        renderer.fillRectDither(tileX + tileWidth - hPaddingInSelection, tileY + hPaddingInSelection,\n"
         "                                hPaddingInSelection, Lyra3CoversMetrics::values.homeCoverHeight, Color::LightGray);\n"
         "        renderer.fillRoundedRect(tileX, tileY + Lyra3CoversMetrics::values.homeCoverHeight + hPaddingInSelection,\n"
         "                                 tileWidth, dynamicTitleBoxHeight, cornerRadius, false, false, true, true,\n"
         "                                 Color::LightGray);\n",
         "        // Kindle: a black outline, not a LightGray dither fill (it blurs when\n"
         "        // scaled to the panel); the text stays black.\n"
         "        renderer.drawRoundedRect(tileX, tileY, tileWidth,\n"
         "                                 hPaddingInSelection + Lyra3CoversMetrics::values.homeCoverHeight + dynamicTitleBoxHeight,\n"
         "                                 4, cornerRadius, true);\n"),
    ],
    # Home > Power (src/KindlePowerActivity.cpp) gets its own Home icon, the
    # Lucide "power" glyph (src/KindlePowerIcon.h, LyraTheme.cpp above).
    # Time left in the chapter after its page count, e.g. "12/30 · 8 min"
    # (plan step 10; empty until the pace is known, and outside the EPUB reader).
    "src/components/themes/BaseTheme.cpp": [
        ("void BaseTheme::drawStatusBar(GfxRenderer& renderer, const float bookProgress, const int currentPage,\n",
         "const char* kindleChapterTimeLeft();  // Kindle: src/KindleReaderExtras.cpp\n\n"
         "void BaseTheme::drawStatusBar(GfxRenderer& renderer, const float bookProgress, const int currentPage,\n"),
        ("    char progressStr[32];\n", "    char progressStr[48];  // Kindle: room for the time left\n"),
        ('      snprintf(progressStr, sizeof(progressStr), "%d/%d  %.0f%%", currentPage, pageCount, bookProgress);\n',
         '      snprintf(progressStr, sizeof(progressStr), "%d/%d%s  %.0f%%", currentPage, pageCount, kindleChapterTimeLeft(),\n'
         "               bookProgress);\n"),
        ('      snprintf(progressStr, sizeof(progressStr), "%d/%d", currentPage, pageCount);\n',
         '      snprintf(progressStr, sizeof(progressStr), "%d/%d%s", currentPage, pageCount, kindleChapterTimeLeft());\n'),
        # The label slot as in UiAppHelpers.h.
        ('#include "BaseTheme.h"\n',
         '#include "BaseTheme.h"\n'
         '\n'
         'int kindleDyadellLabelFontId();  // Kindle: src/KindleDyadellFonts.cpp\n'),
        ('  ui.target.setFont(fui::GfxRendererTarget::FONT_LABEL, SMALL_FONT_ID);\n',
         '  ui.target.setFont(fui::GfxRendererTarget::FONT_LABEL, kindleDyadellLabelFontId());  // Kindle\n'),
        # Home rows drawn at the adjusted height (at least 9 mm, src/KindleTouch.cpp),
        # the one HomeActivity's touch rows use.
        ('    const int tileY = BaseMetrics::values.verticalSpacing + rect.y +\n                      static_cast<int>(i) * (BaseMetrics::values.menuRowHeight + BaseMetrics::values.menuSpacing);\n\n    const bool selected = selectedIndex == i;\n\n    if (selected) {\n      renderer.fillRect(rect.x + BaseMetrics::values.contentSidePadding, tileY,\n                        rect.width - BaseMetrics::values.contentSidePadding * 2, BaseMetrics::values.menuRowHeight);\n    } else {\n      renderer.drawRect(rect.x + BaseMetrics::values.contentSidePadding, tileY,\n                        rect.width - BaseMetrics::values.contentSidePadding * 2, BaseMetrics::values.menuRowHeight);\n    }\n\n    std::string labelStr = buttonLabel(i);\n    const char* label = labelStr.c_str();\n    const int textWidth = renderer.getTextWidth(UI_10_FONT_ID, label);\n    const int textX = rect.x + (rect.width - textWidth) / 2;\n    const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);\n    const int textY =\n        tileY + (BaseMetrics::values.menuRowHeight - lineHeight) / 2;  // vertically centered assuming y is top of text\n',
         '    const int tileY = BaseMetrics::values.verticalSpacing + rect.y +\n                      static_cast<int>(i) * (UITheme::getInstance().getMetrics().menuRowHeight + UITheme::getInstance().getMetrics().menuSpacing);\n\n    const bool selected = selectedIndex == i;\n\n    if (selected) {\n      renderer.fillRect(rect.x + BaseMetrics::values.contentSidePadding, tileY,\n                        rect.width - BaseMetrics::values.contentSidePadding * 2, UITheme::getInstance().getMetrics().menuRowHeight);\n    } else {\n      renderer.drawRect(rect.x + BaseMetrics::values.contentSidePadding, tileY,\n                        rect.width - BaseMetrics::values.contentSidePadding * 2, UITheme::getInstance().getMetrics().menuRowHeight);\n    }\n\n    std::string labelStr = buttonLabel(i);\n    const char* label = labelStr.c_str();\n    const int textWidth = renderer.getTextWidth(UI_10_FONT_ID, label);\n    const int textX = rect.x + (rect.width - textWidth) / 2;\n    const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);\n    const int textY =\n        tileY + (UITheme::getInstance().getMetrics().menuRowHeight - lineHeight) / 2;  // vertically centered assuming y is top of text\n'),
        # Header buttons (Back, Search, Rebuild): tap areas at least 9 mm
        # (src/KindleTouch.cpp); the drawn boxes keep their size.
        ('  props.leadingSize = headerButtonSize;\n',
         '  props.leadingSize = headerButtonSize;\n  props.minTouchSize = std::max<int16_t>(props.minTouchSize, kindleMinTouchSize());  // Kindle: 9 mm\n'),
        ('void BaseTheme::applyHeaderStatus(',
         'int16_t kindleMinTouchSize();  // Kindle: src/KindleTouch.cpp (9 mm)\n\nvoid BaseTheme::applyHeaderStatus('),
    ],
    # Customise status bar gains "Chapter edge mark" (plan step 10), off by
    # default, kept in the port's own file (src/KindleReaderExtras.cpp), not in
    # settings.json, so the web settings page shows no row without a label.
    "src/activities/settings/StatusBarSettingsActivity.h": [
        ("  static constexpr int MAX_STATUS_BAR_ITEMS = 8;\n",
         "  static constexpr int MAX_STATUS_BAR_ITEMS = 9;  // Kindle: + Chapter edge mark\n"),
    ],
    "src/activities/settings/StatusBarSettingsActivity.cpp": [
        ("  ITEM_XTC_STATUS_BAR,\n  ITEM_CLOCK,", "  ITEM_XTC_STATUS_BAR,\n  ITEM_KINDLE_EDGE,  // Kindle\n  ITEM_CLOCK,"),
        ("    StrId::STR_XTC_STATUS_BAR,\n    StrId::STR_CLOCK,\n",
         "    StrId::STR_XTC_STATUS_BAR,\n    StrId::STR_CHAPTER,  // Kindle: label set in onEnter\n    StrId::STR_CLOCK,\n"),
        ("const int verticalPreviewTextPadding = 40;\n}  // namespace\n",
         "const int verticalPreviewTextPadding = 40;\n}  // namespace\n\n"
         "// Kindle: src/KindleReaderExtras.cpp\nbool kindleChapterEdgeOn();\nvoid kindleToggleChapterEdge();\n"),
        ("    rowItems_[i].actionValue = static_cast<int16_t>(i);\n  }\n}\n",
         "    rowItems_[i].actionValue = static_cast<int16_t>(i);\n  }\n"
         "  rowItems_[ITEM_KINDLE_EDGE].label = \"Chapter edge mark\";  // Kindle: no firmware string\n}\n"),
        ("    case ITEM_CLOCK:\n      SETTINGS.statusBarClock = (SETTINGS.statusBarClock + 1) % STATUS_BAR_CLOCK_ITEMS;\n      break;\n",
         "    case ITEM_CLOCK:\n      SETTINGS.statusBarClock = (SETTINGS.statusBarClock + 1) % STATUS_BAR_CLOCK_ITEMS;\n      break;\n"
         "    case ITEM_KINDLE_EDGE:  // Kindle: saved in its own file\n      kindleToggleChapterEdge();\n      return;\n"),
        ("  GUI.setCheckboxRow(rowItems_[ITEM_BATTERY], SETTINGS.statusBarBattery);\n",
         "  GUI.setCheckboxRow(rowItems_[ITEM_BATTERY], SETTINGS.statusBarBattery);\n"
         "  GUI.setCheckboxRow(rowItems_[ITEM_KINDLE_EDGE], kindleChapterEdgeOn());  // Kindle\n"),
    ],
    "src/components/themes/BaseTheme.h": [
        ("  Usb,\n  Blocks\n};\n", "  Usb,\n  Blocks,\n  Power  // Kindle: Home > Power\n};\n"),
    ],
    # File transfer and Calibre wireless on a bare system (KindleServe.h,
    # KindleServeRules.h): no "Create hotspot" row (an open network anyone
    # nearby could join; softAP is refused there too, WiFi.h). The servers
    # listen only while the screen is open, behind the Wi-Fi helper's
    # firewall: the screen says so and when it closes by itself; a refusal
    # (e.g. an open network) or a lost link shows its reason instead of the
    # address; the idle timer closes the screen. Framework mode: unchanged.
    "src/activities/network/NetworkModeSelectionActivity.cpp": [
        ('#include "components/UiAppHelpers.h"\n',
         '#include "components/UiAppHelpers.h"\n\nbool kindleBare();  // Kindle HAL: no Amazon framework (tools/build.py)\n'),
        ("    if (row.mode == NetworkMode::OPDS_BROWSER && opdsOnHome) continue;\n",
         "    if (row.mode == NetworkMode::OPDS_BROWSER && opdsOnHome) continue;\n"
         "    if (row.mode == NetworkMode::CREATE_HOTSPOT && kindleBare()) continue;  // Kindle: no hotspot\n"),
    ],
    "src/activities/network/CrossPointWebServerActivity.h": [
        ("  // Set when Back or Home is seen while an upload holds handleClient().\n",
         "  // Kindle, bare: why the servers are not open (shown instead of the address).\n"
         "  std::string kindleServeError;\n"
         "  bool kindleServeWasOpen = false;\n"
         "  bool kindleCheckServe();\n"
         "  void kindleRenderServeError() const;\n\n"
         "  // Set when Back or Home is seen while an upload holds handleClient().\n"),
    ],
    "src/activities/network/CrossPointWebServerActivity.cpp": [
        ('#include "util/TaskWatchdog.h"\n',
         '#include "util/TaskWatchdog.h"\n\n'
         "// Kindle (tools/build.py, src/KindleServe.cpp): bare system only.\n"
         "bool kindleBare();\n"
         "int kindleServeStatus();  // 1 open, 2 closed by the idle timer, 3 failed\n"
         "std::string kindleServeReason(bool* wasOpen);\n"
         "std::string kindleServeIdleText();\n"
         "int kindleTakeWebStartMode();  // KindleGetBooksActivity.cpp: -1 = the mode picker\n"
         "static bool kindleDirectMode = false;  // opened from Get books in one mode\n"),
        # Get books opens Wi-Fi transfer or Calibre straight away (plan step 5):
        # no mode picker (it offered Create hotspot), and leaving goes Home.
        ("  // Launch network mode selection subactivity\n",
         "  // Kindle: Get books asked for one mode.\n"
         "  if (const int kindleMode = kindleTakeWebStartMode(); kindleMode >= 0) {\n"
         "    kindleDirectMode = true;\n"
         "    onNetworkModeSelected(static_cast<NetworkMode>(kindleMode));\n"
         "    return;\n"
         "  }\n"
         "  kindleDirectMode = false;\n"
         "  // Launch network mode selection subactivity\n"),
        ("          state = WebServerActivityState::MODE_SELECTION;\n\n"
         "          startActivityForResult(std::make_unique<NetworkModeSelectionActivity>(renderer, mappedInput),\n",
         "          state = WebServerActivityState::MODE_SELECTION;\n"
         "          if (kindleDirectMode) {  // Kindle: from Get books, back goes Home\n"
         "            onGoHome();\n"
         "            return;\n"
         "          }\n\n"
         "          startActivityForResult(std::make_unique<NetworkModeSelectionActivity>(renderer, mappedInput),\n"),
        ("  webServer->begin(renderer);\n\n  if (webServer->isRunning()) {\n",
         "  webServer->begin(renderer);\n\n"
         "  // Kindle, bare: the helper refused to open the firewall, or no server\n"
         "  // could listen: say why instead of showing an address.\n"
         "  if (kindleBare() && webServer->isRunning() && !kindleCheckServe()) return;\n\n"
         "  if (webServer->isRunning()) {\n"),
        ("void CrossPointWebServerActivity::loop() {\n  // Handle different states\n  if (state == WebServerActivityState::SERVER_RUNNING) {\n",
         "// Kindle, bare: true while the servers are open. Closed by the idle timer:\n"
         "// the screen goes Home. Failed (refused, link lost): the reason is shown.\n"
         "bool CrossPointWebServerActivity::kindleCheckServe() {\n"
         "  const int status = kindleServeStatus();\n"
         "  if (status == 1) return true;\n"
         "  if (status == 2) {\n"
         "    onGoHome();\n"
         "    return false;\n"
         "  }\n"
         "  kindleServeError = status == 3 ? kindleServeReason(&kindleServeWasOpen) : \"could not start\";\n"
         "  webServer.reset();\n"
         "  state = WebServerActivityState::SERVER_RUNNING;\n"
         "  requestUpdate();\n"
         "  return false;\n"
         "}\n\n"
         "void CrossPointWebServerActivity::kindleRenderServeError() const {\n"
         "  const auto& metrics = UITheme::getInstance().getMetrics();\n"
         "  const int height10 = renderer.getLineHeight(UI_10_FONT_ID);\n"
         "  int y = (renderer.getScreenHeight() - height10 * 3) / 2;\n"
         "  renderer.drawCenteredText(UI_10_FONT_ID, y,\n"
         "                            kindleServeWasOpen ? \"File transfer closed\" : \"Could not open file transfer\", true,\n"
         "                            EpdFontFamily::BOLD);\n"
         "  y += height10 + metrics.verticalSpacing;\n"
         "  renderer.drawCenteredText(UI_10_FONT_ID, y, kindleServeError.c_str(), true);\n"
         "  const auto labels = mappedInput.mapLabels(tr(STR_EXIT), \"\", \"\", \"\");\n"
         "  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);\n"
         "}\n\n"
         "void CrossPointWebServerActivity::loop() {\n"
         "  // Kindle, bare: idle timer, lost link (src/KindleServe.cpp).\n"
         "  if (kindleBare() && state == WebServerActivityState::SERVER_RUNNING && webServer && !kindleCheckServe()) return;\n"
         "  // Handle different states\n  if (state == WebServerActivityState::SERVER_RUNNING) {\n"),
        ("    if (state == WebServerActivityState::SERVER_RUNNING) {\n"
         "      GUI.drawSubHeader(renderer, Rect{0, metrics.topPadding + metrics.headerHeight, pageWidth, metrics.tabBarHeight},\n"
         "                        connectedSSID.c_str());\n",
         "    if (state == WebServerActivityState::SERVER_RUNNING && kindleBare() && !kindleServeError.empty()) {\n"
         "      kindleRenderServeError();  // Kindle\n"
         "    } else if (state == WebServerActivityState::SERVER_RUNNING) {\n"
         "      GUI.drawSubHeader(renderer, Rect{0, metrics.topPadding + metrics.headerHeight, pageWidth, metrics.tabBarHeight},\n"
         "                        connectedSSID.c_str());\n"),
        ("    renderer.drawCenteredText(SMALL_FONT_ID, startY, hostnameUrl.c_str(), true);\n",
         "    renderer.drawCenteredText(SMALL_FONT_ID, startY, hostnameUrl.c_str(), true);\n"
         "    if (kindleBare()) {  // Kindle: who can reach it, and for how long\n"
         "      startY += height10 + metrics.verticalSpacing * 2;\n"
         "      renderer.drawCenteredText(UI_10_FONT_ID, startY, \"Open to devices on this network\", true,\n"
         "                                EpdFontFamily::BOLD);\n"
         "      startY += height10;\n"
         "      renderer.drawCenteredText(SMALL_FONT_ID, startY, kindleServeIdleText().c_str(), true);\n"
         "    }\n"),
    ],
    "src/activities/network/CalibreConnectActivity.h": [
        ("  bool exitRequested = false;\n",
         "  bool exitRequested = false;\n"
         "  std::string kindleServeError;  // Kindle, bare: why the servers are not open\n"
         "  bool kindleCheckServe();\n"),
    ],
    "src/activities/network/CalibreConnectActivity.cpp": [
        ('#include "util/TaskWatchdog.h"\n',
         '#include "util/TaskWatchdog.h"\n\n'
         "// Kindle (tools/build.py, src/KindleServe.cpp): bare system only.\n"
         "bool kindleBare();\n"
         "int kindleServeStatus();  // 1 open, 2 closed by the idle timer, 3 failed\n"
         "std::string kindleServeReason(bool* wasOpen);\n"
         "std::string kindleServeIdleText();\n"),
        ("  webServer->begin(renderer);\n\n  if (webServer->isRunning()) {\n",
         "  webServer->begin(renderer);\n\n"
         "  if (kindleBare() && webServer->isRunning() && !kindleCheckServe()) return;  // Kindle\n\n"
         "  if (webServer->isRunning()) {\n"),
        ("void CalibreConnectActivity::loop() {\n",
         "// Kindle, bare: true while the servers are open. Closed by the idle timer:\n"
         "// the screen closes. Failed (refused, link lost): the reason is shown.\n"
         "bool CalibreConnectActivity::kindleCheckServe() {\n"
         "  const int status = kindleServeStatus();\n"
         "  if (status == 1) return true;\n"
         "  if (status == 2) {\n"
         "    exitRequested = true;\n"
         "    return false;\n"
         "  }\n"
         "  kindleServeError = status == 3 ? kindleServeReason(nullptr) : \"could not start\";\n"
         "  webServer.reset();\n"
         "  state = CalibreConnectState::ERROR;\n"
         "  requestUpdate();\n"
         "  return false;\n"
         "}\n\n"
         "void CalibreConnectActivity::loop() {\n"
         "  if (kindleBare() && state == CalibreConnectState::SERVER_RUNNING && webServer) kindleCheckServe();  // Kindle\n"),
        ("    renderer.drawCenteredText(UI_12_FONT_ID, top, tr(STR_CONNECTION_FAILED), true, EpdFontFamily::BOLD);\n",
         "    renderer.drawCenteredText(UI_12_FONT_ID, top, tr(STR_CONNECTION_FAILED), true, EpdFontFamily::BOLD);\n"
         "    if (kindleBare() && !kindleServeError.empty()) {  // Kindle: the reason\n"
         "      renderer.drawCenteredText(UI_10_FONT_ID, top + renderer.getLineHeight(UI_12_FONT_ID) + metrics.verticalSpacing,\n"
         "                                kindleServeError.c_str(), true);\n"
         "    }\n"),
        ("    const auto labels = mappedInput.mapLabels(tr(STR_EXIT), \"\", \"\", \"\");\n"
         "    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);\n    if (statusOnly) {\n",
         "    if (kindleBare()) {  // Kindle: who can reach it, and for how long\n"
         "      int ky = pageHeight - metrics.buttonHintsHeight - height * 2 - metrics.verticalSpacing * 2;\n"
         "      renderer.drawText(SMALL_FONT_ID, metrics.contentSidePadding, ky, \"Open to devices on this network\", true,\n"
         "                        EpdFontFamily::BOLD);\n"
         "      ky += height;\n"
         "      renderer.drawText(SMALL_FONT_ID, metrics.contentSidePadding, ky, kindleServeIdleText().c_str());\n"
         "    }\n"
         "    const auto labels = mappedInput.mapLabels(tr(STR_EXIT), \"\", \"\", \"\");\n"
         "    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);\n    if (statusOnly) {\n"),
    ],
    "src/MappedInputManager.cpp": [
        ('    if (HeaderBackTapTarget::contains(tapX, tapY)) {\n      rememberTouchHeldTime();\n',
         '    if (HeaderBackTapTarget::contains(tapX, tapY)) {\n'
         '      // Kindle: tap flash on the crumb (once a tap: kindleTouchFlash drops a repeat).\n'
         '      kindleTouchFlash(HeaderBackTapTarget::x, HeaderBackTapTarget::y, HeaderBackTapTarget::w,\n'
         '                       HeaderBackTapTarget::h, 0);\n'
         '      rememberTouchHeldTime();\n'),
        ('#include "MappedInputManager.h"\n',
         '#include "MappedInputManager.h"\n\nvoid kindleTouchFlash(int x, int y, int w, int h, int outline);  // Kindle: HalDisplay.cpp\n'),
        ("                                        static_cast<HomeButtonAction>(SETTINGS.homeButtonTapAction),\n",
         "                                        HomeButtonAction::Home,  // Kindle: two-finger tap is always Home\n"),
    ],
    "src/activities/settings/HomeButtonSettingsActivity.h": [
        ("  int listCount() const override { return GESTURE_COUNT; }\n",
         "  int listCount() const override { return 1; }  // Kindle: Double tap only (FIELDS[1])\n"),
    ],
    "src/activities/settings/HomeButtonSettingsActivity.cpp": [
        ("  const auto field = home_button::FIELDS[index];\n",
         "  const auto field = home_button::FIELDS[index + 1];  // Kindle: Double tap only\n"),
        ("  optionPopup.show(home_button::GESTURE_LABELS[index],",
         "  optionPopup.show(home_button::GESTURE_LABELS[index + 1],"),
        ("    rows[i].label = I18N.get(home_button::GESTURE_LABELS[i]);\n",
         "    rows[i].label = I18N.get(home_button::GESTURE_LABELS[i + 1]);  // Kindle: Double tap only\n"),
        ("    const uint8_t value = SETTINGS.*home_button::FIELDS[i];\n",
         "    const uint8_t value = SETTINGS.*home_button::FIELDS[i + 1];\n"),
    ],
    "freeink-sdk/libs/ui/FreeInkUI/include/FreeInkUIGfxRenderer.h": [
        # Every hit area at least 9 mm (src/KindleTouch.h): components expand
        # their tap rect to the device context's minTouchSize.
        ('    device.hasTouch = hasTouch_;\n',
         '    device.hasTouch = hasTouch_;\n    if (hasTouch_) device.minTouchSize = kindleMinTouchSize();  // Kindle\n'),
        ('#include <FreeInkUI.h>\n',
         '#include <FreeInkUI.h>\n\nint16_t kindleMinTouchSize();  // Kindle: src/KindleTouch.cpp (9 mm)\n'),
    ],
    "freeink-sdk/libs/ui/FreeInkUI/include/components/overlays/option-dialog.h": [
        # Kindle: the gap between two choices is split between them, so a tap there
        # is a choice, not the popup's chrome guard (docs/dyadell-touch-audit.md).
        ('    bp.enabled = option.enabled;\n    button(frame, optionRect, bp);\n',
         '    bp.enabled = option.enabled;\n    {  // Kindle: split the gap between neighbours\n      const int16_t before = static_cast<int16_t>(i > first ? props.gap / 2 : 0);\n      const int16_t after = static_cast<int16_t>(i + 1 < first + shown ? props.gap - props.gap / 2 : 0);\n      bp.hitPadding = props.verticalOptions ? Insets{before, 0, after, 0} : Insets{0, after, 0, before};\n    }\n    button(frame, optionRect, bp);\n'),
    ],
    "src/components/UiSliderDialog.h": [
        # The slider, -/+ and Confirm at least 9 mm (src/KindleTouch.cpp).
        ('  const int16_t bandHeight = touch ? 56 : 24;\n',
         '  const int16_t bandHeight = touch ? std::max<int16_t>(56, kindleMinTouchSize()) : 24;  // Kindle\n'),
        ('  props.buttonHeight =\n      fui::clampI16(screen.target().lineHeight(theme.bodyText.font) + metrics.optionPopupSelectionVPadding * 2);\n',
         '  props.buttonHeight = fui::clampI16(std::max<int>(  // Kindle: at least 9 mm\n      touch ? kindleMinTouchSize() : 0,\n      screen.target().lineHeight(theme.bodyText.font) + metrics.optionPopupSelectionVPadding * 2));\n'),
        ('#include "fontIds.h"\n',
         '#include "fontIds.h"\n\nint16_t kindleMinTouchSize();  // Kindle: src/KindleTouch.cpp (9 mm)\n'),
    ],
    "src/activities/reader/ReaderToolbarUi.cpp": [
        # The reader toolbar: chapter buttons and tool row at least 9 mm, a knob
        # you can see (3 mm, was 16 px = 1.7 mm on the PW3) (src/KindleTouch.h).
        ('constexpr int16_t kScrubButton = 36;  // chapter step buttons (square)\nconstexpr int16_t kScrubKnob = 16;    // round knob on the 2px progress track\n',
         'constexpr kindle_touch::Px kScrubButton{36};  // chapter step buttons (square); Kindle: 9 mm\nconstexpr kindle_touch::Mm kScrubKnob{3.0f};  // round knob on the 2px progress track; Kindle: 3 mm\n'),
        ('constexpr int16_t kToolRowH = 80;\n',
         'constexpr kindle_touch::Px kToolRowH{80};  // Kindle: at least 9 mm\n'),
        ('#include "CrossPointSettings.h"\n',
         '#include "CrossPointSettings.h"\n#include "KindleTouch.h"  // Kindle\n'),
    ],
    "src/activities/util/FrontlightPanelActivity.cpp": [
        # The light panel's sliders, -/+, switch and quick tiles at least 9 mm
        # (src/KindleTouch.h).
        ('constexpr int16_t kSliderRowHeight = 56;  // the pill itself (finger-sized)\nconstexpr int16_t kQuickControlSize = kSliderRowHeight;\n',
         'constexpr kindle_touch::Px kSliderRowHeight{56};  // the pill itself (finger-sized); Kindle: 9 mm\nconstexpr kindle_touch::Px kQuickControlSize = kSliderRowHeight;\n'),
        ('#include "CrossPointSettings.h"\n',
         '#include "CrossPointSettings.h"\n#include "KindleTouch.h"  // Kindle\n'),
    ],
    "src/activities/reader/EpubReaderUtils.h": [
        # Links: 2 mm of finger slop and a 6 mm floor on the width, from the panel
        # (was 6 px and 28 px, 0.6 and 3 mm on the PW3) (src/KindleTouch.cpp).
        ('  constexpr int TOUCH_SLOP = 6;\n  constexpr int MIN_TOUCH_WIDTH = 28;\n',
         '  const int TOUCH_SLOP = std::max(6, kindleMmToLogical(2.0f));        // Kindle: 2 mm\n  const int MIN_TOUCH_WIDTH = std::max(28, kindleMmToLogical(6.0f));  // Kindle: 6 mm\n'),
        ('#include <optional>\n',
         '#include <algorithm>\n#include <optional>\n\nint kindleMmToLogical(float mm);  // Kindle: src/KindleTouch.cpp\n'),
    ],
    "src/components/themes/roundedraff/RoundedRaffTheme.cpp": [
        # Home rows at least 9 mm (src/KindleTouch.cpp); drawn and touched at this height.
        ('int RoundedRaffTheme::getMenuRowHeight(const GfxRenderer& renderer) const {\n'
         '  return renderer.getLineHeight(kTitleFontId) + 20;  // 10px top + 10px bottom\n',
         'int16_t kindleMinTouchSize();  // Kindle: src/KindleTouch.cpp\n\n'
         'int RoundedRaffTheme::getMenuRowHeight(const GfxRenderer& renderer) const {\n'
         '  return std::max<int>(kindleMinTouchSize(),  // Kindle: at least 9 mm\n'
         '                       renderer.getLineHeight(kTitleFontId) + 20);  // 10px top + 10px bottom\n'),
    ],
    "src/activities/settings/SettingsListActivity.cpp": [
        # Settings rows (sections and settings) at least 9 mm (src/KindleTouch.cpp).
        ('  props.rowHeight = static_cast<int16_t>(std::max<int16_t>(textHeight, ICON_SIZE) + 2 * paddingY);\n',
         '  props.rowHeight = static_cast<int16_t>(std::max<int>(  // Kindle: at least 9 mm\n      mappedInput.hasTouch() ? kindleMinTouchSize() : 0, std::max<int16_t>(textHeight, ICON_SIZE) + 2 * paddingY));\n'),
        ('#include "components/UiAppHelpers.h"\n',
         '#include "components/UiAppHelpers.h"\n\nint16_t kindleMinTouchSize();  // Kindle: src/KindleTouch.cpp (9 mm)\n'),
    ],
    "freeink-sdk/libs/ui/FreeInkUI/include/components/controls/header.h": [
        # Two trailing buttons (Library's Rebuild and Search): with taps of at least
        # 9 mm the centred expansions overlap and the later one took part of the
        # other's icon. Each widens away from its neighbour instead, so they meet
        # in the middle of the 4 px gap between them.
        ('    action.minTouchSize = props.minTouchSize;\n    button(frame, Rect{static_cast<int16_t>(trailingAnchor - btnW), trailingY, btnW, btnH}, action);\n    const bool hasAdjacentTrailing = props.trailingAdjacentIcon && props.trailingAdjacentAction != NO_ACTION;\n',
         '    action.minTouchSize = props.minTouchSize;\n    const bool hasAdjacentTrailing = props.trailingAdjacentIcon && props.trailingAdjacentAction != NO_ACTION;\n    if (hasAdjacentTrailing && props.minTouchSize > btnW + 2)  // Kindle\n      action.hitPadding = Insets{0, static_cast<int16_t>(props.minTouchSize - btnW - 2), 0, 2};\n    button(frame, Rect{static_cast<int16_t>(trailingAnchor - btnW), trailingY, btnW, btnH}, action);\n'),
        ('      adjacent.minTouchSize = props.minTouchSize;\n',
         '      adjacent.minTouchSize = props.minTouchSize;\n      if (props.minTouchSize > btnH + 2)  // Kindle: see above\n        adjacent.hitPadding = Insets{0, 2, 0, static_cast<int16_t>(props.minTouchSize - btnH - 2)};\n'),
    ],
}

MIRROR_SKIP = {".git", "test", ".pio", "docs"}

# New firmware files, copied unchanged from dyad.ink (MIT, same origin as
# CrossPoint): {path in the mirror: path in this repo}. They go into the
# mirror next to the files they include, so the firmware's own library
# compiles them. A release that ships a file of the same name stops the
# build (look at upstream's version first).
MIRROR_ADDS = {
    # In-book search (src/KindleBookSearchActivity.cpp), dyad.ink f83c10ff.
    "lib/Epub/Epub/VisibleTextScanner.h": "dyadink/lib/Epub/Epub/VisibleTextScanner.h",
    "lib/Epub/Epub/VisibleTextScanner.cpp": "dyadink/lib/Epub/Epub/VisibleTextScanner.cpp",
    "lib/Epub/Epub/PhraseMatcher.h": "dyadink/lib/Epub/Epub/PhraseMatcher.h",
    "lib/Epub/Epub/PhraseMatcher.cpp": "dyadink/lib/Epub/Epub/PhraseMatcher.cpp",
    # Footnote popup (src/KindleReaderNote.cpp), dyad.ink 04994b31: the note
    # extractor, every read of book HTML bounded (tests/kindle_note_test.cpp).
    "src/dyadink/NoteText.h": "dyadink/src/dyadink/NoteText.h",
    "src/dyadink/NoteText.cpp": "dyadink/src/dyadink/NoteText.cpp",
}


def check_patch_keys():
    """A repeated SOURCE_PATCHES key silently drops the earlier entry: refuse it."""
    import ast
    tree = ast.parse((HERE / "tools/build.py").read_text())
    for node in ast.walk(tree):
        if isinstance(node, ast.Assign) and any(getattr(t, "id", None) == "SOURCE_PATCHES" for t in node.targets):
            keys = [k.value for k in node.value.keys]
            dups = sorted({k for k in keys if keys.count(k) > 1})
            if dups:
                sys.exit("SOURCE_PATCHES lists these files twice (merge the entries): %s" % ", ".join(dups))


def mirror_firmware(fw, dst, generated=None):
    """Hard-link the firmware tree into dst; SOURCE_PATCHES files become edited copies.

    generated: {relative path: text} written as whole files (the Kindle i18n output).
    """
    import shutil
    patched = dict(generated or {})
    for rel, edits in SOURCE_PATCHES.items():
        text = (fw / rel).read_text()
        for old, new in edits:
            if old not in text:
                sys.exit("patch anchor missing in %s: %r" % (rel, old))
            text = text.replace(old, new, 1)
        patched[rel] = text
    for dirpath, dirnames, filenames in os.walk(fw):
        dirnames[:] = [d for d in dirnames if d not in MIRROR_SKIP]
        rel_dir = Path(dirpath).relative_to(fw)
        (dst / rel_dir).mkdir(parents=True, exist_ok=True)
        for f in filenames:
            rel = (rel_dir / f).as_posix()
            src, out = Path(dirpath) / f, dst / rel_dir / f
            same = out.exists() and out.stat().st_ino == src.stat().st_ino
            if rel in patched:
                if same:
                    out.unlink()  # never write through a hard link
                if not out.exists() or out.read_text() != patched[rel]:
                    out.write_text(patched[rel])
                continue
            if same:
                continue
            if out.exists() or out.is_symlink():
                out.unlink()
            try:
                os.link(src, out)
            except OSError:
                shutil.copy2(src, out)
    for rel, repo_path in MIRROR_ADDS.items():
        if (fw / rel).exists():
            sys.exit("%s is now in the firmware: compare it with %s, then drop it from MIRROR_ADDS"
                     % (rel, repo_path))
        text = (HERE / repo_path).read_text()
        out = dst / rel
        out.parent.mkdir(parents=True, exist_ok=True)  # a folder the firmware lacks
        if not out.exists() or out.read_text() != text:
            out.write_text(text)


def kindle_i18n(fw, work):
    """Generate lib/I18n/* with the English overrides applied; {rel path: text}."""
    import shutil
    sys.path.insert(0, str(HERE / "tools"))
    import i18n_overrides
    src = fw / "lib/I18n/translations"
    trans, gen = work / "translations", work / "gen"
    shutil.rmtree(work, ignore_errors=True)
    trans.mkdir(parents=True)
    gen.mkdir()
    for f in src.glob("*.yaml"):
        shutil.copyfile(f, trans / f.name)
    overrides = HERE / "i18n/english-overrides.yaml"
    try:
        text = i18n_overrides.apply((src / "english.yaml").read_text(encoding="utf-8"),
                                    overrides.read_text(encoding="utf-8"), "i18n/english-overrides.yaml")
        additions = (HERE / "i18n/english-additions.yaml").read_text(encoding="utf-8")
        text = i18n_overrides.add(text, additions, "i18n/english-additions.yaml")
    except ValueError as e:
        sys.exit("i18n overrides:\n%s" % e)
    (trans / "english.yaml").write_text(text, encoding="utf-8")
    # --strip-unused looks for each key in the sources; the port's keys are
    # used in SOURCE_PATCHES text and port files, so name them in one file.
    keep = work / "keep"
    keep.mkdir()
    (keep / "kindle_keys.h").write_text(
        "".join("// %s\n" % k for k in i18n_overrides.parse(additions, "english-additions.yaml")))
    subprocess.check_call([sys.executable, "scripts/gen_i18n.py", str(trans), str(gen), "--strip-unused",
                           "--src-dirs", "src", "lib", str(keep)],
                          cwd=fw, stdout=subprocess.DEVNULL)
    return {"lib/I18n/" + f.name: f.read_text(encoding="utf-8") for f in sorted(gen.iterdir()) if f.is_file()}


SDK_LIBS = [
    "network/JsonSax",
    "network/Opds",
    "network/CatalogList",
    "ui/FreeInkUI",
    "assets/Icons",
    "font/FreeInkFont",
]

SKIP_DIRS = {"examples", "example", "test", "tests", ".git", "tools", "third_party_tests"}


class Lib:
    def __init__(self, name, src_dir, include_dirs, sources, extra_flags=()):
        self.name = name
        self.src_dir = src_dir
        self.include_dirs = include_dirs
        self.sources = sources
        self.extra_flags = list(extra_flags)


def collect(root, exts=(".c", ".cpp", ".cc", ".S")):
    out = []
    if not root.is_dir():
        return out
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = sorted(d for d in dirnames if d not in SKIP_DIRS)
        for f in sorted(filenames):
            if f.endswith(exts):
                out.append(Path(dirpath) / f)
    return out


def platformio_lib(name, path, srcdir=None, includedir=None, only=None, flags=()):
    """Mimic PlatformIO's default library layout rules."""
    if srcdir:
        src = path / srcdir
    elif (path / "src").is_dir():
        src = path / "src"
    else:
        src = path
    inc = []
    if includedir:
        inc.append(path / includedir)
    elif (path / "include").is_dir():
        inc.append(path / "include")
    inc.append(src)
    if src != path:
        inc.append(path)
    sources = collect(src)
    if only:
        sources = [s for s in sources if s.name in only]
    lib_flags = []
    for f in flags:
        # library.json flags are relative to the library folder
        if f.startswith("-I "):
            lib_flags.append("-I" + str(path / f[3:].strip()))
        else:
            lib_flags.append(f)
    return Lib(name, src, inc, sources, lib_flags)


def gather(fw, deps):
    libs = []
    # 1. This repo: host HAL + Arduino/ESP-IDF shims. Its headers must win
    #    over the SDK's device headers, so it goes first on the include path.
    libs.append(platformio_lib("kindle_hal", HERE))
    # Not the repo root itself: on a case-insensitive filesystem (macOS) its
    # VERSION file would be found for the C++ standard header <version>.
    libs[-1].include_dirs.remove(HERE)

    # 2. Firmware lib/ (except the device HAL, which the host HAL replaces).
    import json

    for d in sorted((fw / "lib").iterdir()):
        if not d.is_dir() or d.name in ("hal", "README"):
            continue
        meta = {}
        if (d / "library.json").exists():
            meta = json.loads((d / "library.json").read_text()).get("build", {})
        only = None
        if "srcFilter" in meta:
            only = {f[2:-1] for f in meta["srcFilter"] if f.startswith("+<")}
        lib = platformio_lib(d.name, d, meta.get("srcDir"), meta.get("includeDir"), only,
                             meta.get("flags", []))
        if d.name == "Epub":
            # Same as skip_device_content_protection.py: the host build uses
            # the simulator's binding instead of the device crypto binding.
            lib.sources = [s for s in lib.sources if s.name != "ContentProtection.cpp"]
        libs.append(lib)

    # 3. FreeInk SDK libraries the simulator links.
    for rel in SDK_LIBS:
        d = fw / "freeink-sdk" / "libs" / rel
        meta = json.loads((d / "library.json").read_text()).get("build", {})
        libs.append(platformio_lib(d.name, d, meta.get("srcDir"), meta.get("includeDir"), None,
                                   meta.get("flags", [])))

    # 4. Third-party Arduino libraries.
    libs.append(platformio_lib("ArduinoJson", deps / "ArduinoJson"))
    libs.append(platformio_lib("AnimatedGIF", deps / "AnimatedGIF"))
    libs.append(platformio_lib("QRCode", deps / "QRCode"))

    # 5. The firmware application itself.
    app_sources = [s for s in collect(fw / "src")
                   if s.relative_to(fw / "src").as_posix() not in SRC_EXCLUDE]
    libs.append(Lib("app", fw / "src", [fw / "src", fw / "include"], app_sources))
    return libs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--firmware", type=Path, required=True)
    ap.add_argument("--deps", type=Path, required=True)
    ap.add_argument("--sysroot", type=Path, required=True)
    ap.add_argument("--tc", required=True)
    ap.add_argument("--out", type=Path, default=HERE / "build")
    ap.add_argument("--version", default="kindle-" + (HERE / "VERSION").read_text().strip(),
                    help="version string shown by the firmware (default: from VERSION)")
    ap.add_argument("-j", type=int, default=os.cpu_count() or 4)
    ap.add_argument("-k", action="store_true", help="keep going after compile errors")
    args = ap.parse_args()

    fw = args.firmware.resolve()
    deps = args.deps.resolve()
    sysroot = args.sysroot.resolve()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)

    # Generated sources the PlatformIO pre-scripts would produce. The
    # generators rewrite their outputs every run; put back the old timestamp
    # when the content is unchanged so nothing recompiles needlessly.
    import hashlib
    gen_globs = ["lib/I18n/*.h", "lib/I18n/*.cpp", "src/network/html/*.generated.h"]
    before = {}
    for g in gen_globs:
        for f in fw.glob(g):
            before[f] = (f.stat().st_mtime_ns, hashlib.sha1(f.read_bytes()).digest())
    subprocess.check_call([sys.executable, "scripts/gen_i18n.py", "--strip-unused"], cwd=fw,
                          stdout=subprocess.DEVNULL)
    subprocess.check_call([sys.executable, "scripts/build_html.py"], cwd=fw,
                          stdout=subprocess.DEVNULL)

    for f, (mtime, digest) in before.items():
        if f.exists() and hashlib.sha1(f.read_bytes()).digest() == digest:
            os.utime(f, ns=(mtime, mtime))

    # English with the Kindle's overrides (i18n/english-overrides.yaml):
    # gen_i18n.py runs again on a copy of the translations, and its output
    # goes into the mirror only. The checkout's generated files above stay
    # stock.
    check_patch_keys()
    i18n = kindle_i18n(fw, out / "i18n")

    # Compile from a mirror so SOURCE_PATCHES can touch headers too.
    mirror = out / "fw"
    mirror_firmware(fw, mirror, i18n)
    fw = mirror
    libs = gather(fw, deps)
    includes = []
    for lib in libs:
        for inc in lib.include_dirs:
            if inc not in includes:
                includes.append(inc)
    extra_incs = [
        fw / "freeink-sdk/libs/network/BleKeyboardHost/include",
        fw / "freeink-sdk/libs/book/ContentProtection/include",
        # FetchOrigin.h (header-only, used by Opds since firmware 2.1.0rc). Only
        # the headers: SecureNet's source needs the ESP32 TLS stack, and this
        # repository's src/ has its own ResumableFetch.h/SecureHttpClient.h,
        # which come first in the include order.
        fw / "freeink-sdk/libs/network/SecureNet/include",
        fw / "freeink-sdk/libs/font/FreeInkFont/third_party/stb",
        fw / "freeink-sdk/libs/font/FreeInkFont/third_party/freetype/include",
        sysroot / "include",
    ]
    common = ["-O2", "-g0", "-fno-strict-aliasing", "-ffunction-sections", "-fdata-sections",
              "-Wno-deprecated-declarations", "-Wno-narrowing", "-Wno-unused-command-line-argument",
              "-Wno-date-time"]
    common += ["-D" + d for d in DEFINES]
    common += ['-DCROSSPOINT_VERSION="%s"' % args.version]
    common += ["-I" + str(i) for i in includes + extra_incs]
    cflags = ["-std=gnu11"] + common
    cxxflags = ["-std=gnu++2a"] + common

    jobs = []
    for lib in libs:
        for src in lib.sources:
            rel = src.resolve()
            # A stable name (hash() is randomised per run, so no object was ever reused).
            key = hashlib.sha1(str(rel).encode()).hexdigest()[:12]
            obj = out / "obj" / lib.name / (key + "_" + src.name + ".o")
            is_c = src.suffix == ".c"
            flags = (cflags if is_c else cxxflags) + lib.extra_flags
            cc = args.tc + ("cc" if is_c else "c++")
            jobs.append((lib, src, obj, [cc] + flags + ["-MMD", "-c", str(src), "-o", str(obj)]))

    def up_to_date(obj, cmd):
        dep = obj.with_suffix(".d")
        cmdf = obj.with_suffix(".cmd")
        if not obj.exists() or not dep.exists() or not cmdf.exists():
            return False
        if cmdf.read_text() != " ".join(cmd):
            return False
        t = obj.stat().st_mtime
        text = dep.read_text().replace("\\\n", " ")
        for p in text.split(":", 1)[1].split():
            try:
                if os.stat(p).st_mtime > t:
                    return False
            except FileNotFoundError:
                return False
        return True

    def run(job):
        lib, src, obj, cmd = job
        obj.parent.mkdir(parents=True, exist_ok=True)
        if up_to_date(obj, cmd):
            return job, 0, ""
        p = subprocess.run(cmd, capture_output=True, text=True)
        if p.returncode == 0:
            obj.with_suffix(".cmd").write_text(" ".join(cmd))
        return job, p.returncode, p.stderr

    failed = []
    done = 0
    with futures.ThreadPoolExecutor(max_workers=args.j) as ex:
        for job, rc, err in ex.map(run, jobs):
            done += 1
            if rc != 0:
                failed.append(job)
                print("FAILED %s" % job[1], file=sys.stderr)
                print("\n".join(err.splitlines()[:25]), file=sys.stderr)
                if not args.k:
                    break
    print("compiled %d/%d sources, %d failed" % (done - len(failed), len(jobs), len(failed)))
    if failed:
        sys.exit(1)

    # One archive per library, then link with the app objects directly.
    archives = []
    app_objs = []
    for lib in libs:
        objs = [str(j[2]) for j in jobs if j[0] is lib]
        if not objs:
            continue
        if lib.name in ("app", "kindle_hal"):
            app_objs += objs
            continue
        ar = out / ("lib%s.a" % lib.name)
        if ar.exists():
            ar.unlink()
        subprocess.check_call([args.tc + "ar", "rcs", str(ar)] + objs)
        archives.append(str(ar))

    binary = out / "crosspoint"
    link = ([args.tc + "c++", "-static", "-O2", "-Wl,--gc-sections", "-s", "-o", str(binary)]
            + app_objs + ["-Wl,--start-group"] + archives + ["-Wl,--end-group"]
            + ["-L" + str(sysroot / "lib"), "-lfbink", "-lssl", "-lcrypto", "-lpthread", "-lm"])
    p = subprocess.run(link, capture_output=True, text=True)
    if p.returncode != 0:
        print(p.stderr[-6000:], file=sys.stderr)
        sys.exit(1)
    print("linked %s (%.1f MB)" % (binary, binary.stat().st_size / 1e6))


if __name__ == "__main__":
    main()
