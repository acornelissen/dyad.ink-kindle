# CLAUDE.md

Guidance for AI coding agents (Claude Code and others; `AGENTS.md` links
here) working in this repository. Read `README.md` first, then `docs/install.md` (install),
`docs/manual.md` (usage, touch layout, settings) and `docs/development.md`
(how it works, bare system, build, tests, releases).

## What this repo is

Name: "dyad.ink for Kindle" (was "CrossPoint for Kindle" up to v0.4.1) in
everything users read: docs, the installer page, the zip
(`dyad.ink-kindle-v<VERSION>.zip`), the KUAL menu, the Library entry and
the port's own screens. Paths, file names and variables keep `crosspoint`
(`extensions/crosspoint`, `/mnt/us/crosspoint`, `documents/CrossPoint
Reader.sh`, `CPK_*`) so updates land on existing installs. Upstream names
stay where they name upstream: CrossPoint Reader (the firmware), CrossPoint
Sync, the Calibre plugin.

A port of CrossPoint Reader (ESP32 e-reader firmware) to jailbroken Kindles:
first the Paperwhite 3 (7th gen, i.MX6SL, 1072x1448 portrait, 300 ppi, touch
only), now also the Scribe (1st gen) and, untested, the Paperwhite 2; one
binary for all (README "Test status", `docs/models.md`). It is a fork of `crosspoint-simulator` at `84c3421` (the first
commit): the simulator's host HAL compiles the firmware as a Linux program;
this fork replaces SDL with the Kindle framebuffer (FBInk), evdev input and
sysfs, and cross-compiles one static ARM binary. Changes in the simulator's
own files are marked `Kindle:`; new files are `src/Kindle*`, `kual/`,
`scriptlets/`, `tools/`. Firmware: release `2.1.0` (`67cd59b`; was
`d227038`, 2.1.0rc, up to v0.3.2, and `6e7caa2` up to v0.2.1). Track upstream *releases* only, not development code.

## Build and test

Code copied from dyad.ink (MIT, same origin as CrossPoint) stays unchanged:
port-only headers under `src/dyadink/`, new firmware files under
`dyadink/lib/...` (put into the mirror at the same path by `MIRROR_ADDS` in
`tools/build.py`; the build stops if a firmware release ships a file of that
name), their host tests under `tests/dyadink/` (`run.sh`, through
`tests/gtest/gtest.h`, a few GoogleTest macros, no gtest dependency). The
port file that uses them names the dyad.ink revision.

```sh
tools/setup.sh   # once; pins every dependency
tools/build.py --firmware ../crosspoint-reader --deps ../deps \
               --sysroot ../kindle-sysroot --tc ../kindle-tc/kindle- -j8
tools/package.sh # build/dyad.ink-kindle-v<VERSION>.zip (+ fonts/ from ../fonts-src)
g++ -std=c++17 -Isrc tests/kindle_input_test.cpp -o /tmp/kit && /tmp/kit
g++ -std=c++17 -Isrc tests/kindle_privacy_test.cpp src/KindlePrivacy.cpp -o /tmp/kpt && /tmp/kpt
g++ -std=c++17 -pthread -Isrc tests/kindle_mdns_test.cpp src/KindleMdns.cpp src/KindleServe.cpp src/KindleLink.cpp -o /tmp/kmt && /tmp/kmt
g++ -std=c++17 -pthread -Isrc tests/kindle_net_test.cpp src/KindleMdns.cpp src/KindleServe.cpp src/KindleLink.cpp -o /tmp/knt && /tmp/knt
g++ -std=c++17 -Isrc tests/kindle_suspend_test.cpp -o /tmp/kst && /tmp/kst
g++ -std=c++17 -Isrc tests/kindle_light_test.cpp -o /tmp/klt && /tmp/klt
g++ -std=c++17 -Isrc tests/kindle_power_log_test.cpp -o /tmp/kpl && /tmp/kpl
g++ -std=c++17 -Isrc tests/kindle_cover_gpio_test.cpp -o /tmp/kcg && /tmp/kcg
g++ -std=c++17 -Isrc tests/kindle_flip_test.cpp -o /tmp/kfl && /tmp/kfl
g++ -std=c++17 -Isrc tests/kindle_maint_test.cpp -o /tmp/kma && /tmp/kma
g++ -std=c++17 -Isrc tests/kindle_battery_test.cpp -o /tmp/kba && /tmp/kba
g++ -std=c++17 -Isrc tests/kindle_wifi_test.cpp -o /tmp/kwt && /tmp/kwt
g++ -std=c++17 -Isrc tests/kindle_link_test.cpp -o /tmp/klk && /tmp/klk
g++ -std=c++17 -Isrc tests/kindle_serve_test.cpp -o /tmp/kse && /tmp/kse
g++ -std=c++17 -Isrc tests/kindle_serve_rules_test.cpp -o /tmp/ksr && /tmp/ksr
g++ -std=c++17 -pthread -Itests/serve_stub -Isrc tests/kindle_serve_server_test.cpp src/WebServer.cpp src/WebSocketsServer.cpp src/NetworkClient.cpp -o /tmp/kss && /tmp/kss
g++ -std=c++17 -pthread -Itests/serve_stub -Isrc tests/kindle_serve_framework_test.cpp src/WebServer.cpp src/WebSocketsServer.cpp src/NetworkClient.cpp -o /tmp/ksf && /tmp/ksf
g++ -std=c++17 -Isrc tests/kindle_kosync_test.cpp -o /tmp/kko && /tmp/kko
python3 tests/i18n_overrides_test.py
g++ -std=c++17 -Isrc tests/kindle_opds_test.cpp -o /tmp/kop && /tmp/kop
g++ -std=c++17 -Isrc tests/kindle_rows_test.cpp -o /tmp/krw && /tmp/krw
g++ -std=c++17 -Isrc tests/kindle_reader_menu_test.cpp -o /tmp/krm && /tmp/krm
g++ -std=c++17 -Isrc tests/kindle_awake_test.cpp -o /tmp/kaw && /tmp/kaw
g++ -std=c++17 -Isrc tests/kindle_reader_extras_test.cpp -o /tmp/kre && /tmp/kre
g++ -std=c++17 -Isrc tests/kindle_get_books_test.cpp -o /tmp/kgb && /tmp/kgb
g++ -std=c++17 -Isrc tests/kindle_sleep_screen_test.cpp -o /tmp/ksl && /tmp/ksl
g++ -std=c++17 -Isrc tests/kindle_dyadell_home_test.cpp src/dyadink/LastLine.cpp -o /tmp/kdh && /tmp/kdh
g++ -std=c++17 -Ibuild/fw/freeink-sdk/libs/ui/FreeInkUI/include tests/kindle_touch_slop_test.cpp -o /tmp/kts && /tmp/kts  # after build.py
F=../crosspoint-reader; g++ -std=c++17 -O1 -Idyadink/src -I$F/src -I$F/src/util -I$F/lib/Epub -I$F/lib/Utf8 tests/kindle_note_test.cpp dyadink/src/dyadink/NoteText.cpp $F/src/util/HtmlToPlainText.cpp $F/lib/Epub/Epub/htmlEntities.cpp -o /tmp/kno && /tmp/kno
g++ -std=c++17 -Isrc -Itests/serve_stub tests/kindle_storage_test.cpp src/HalStorage.cpp src/KindlePrivacy.cpp -o /tmp/kst2 && /tmp/kst2
sh tests/dyadink/run.sh ../crosspoint-reader
dash tests/launcher_conf_test.sh
../kindle-tc/kindle-cc -O2 -static -Dwritev=checked_writev tests/kindle_stdio_test.c src/KindleStdioWrite.c -o /tmp/kstd && qemu-arm /tmp/kstd /tmp/kstd.txt
node --test tests/installer/core.test.mjs
python3 tools/site.py --zip build/dyad.ink-kindle-v$(cat VERSION).zip --out build/site
```

Web installer (`installer/`, plain HTML/CSS/ES modules, no build step):
`core.js` holds everything that touches data (manifest rules, drive checks,
download, SHA-256 check, write, read-back), tested in Node against a fake
File System Access drive; `app.js` is the page. It needs Chrome or Edge on a
computer (`showDirectoryPicker`); other browsers get the zip steps. It only
creates or overwrites `documents/CrossPoint Reader.sh` (written last),
`extensions/crosspoint/...` and `fonts/<family>/<file>`, never deletes, and
only in a folder with `documents/` and `system/`. `tools/site.py` builds the
site from a release zip (files/, manifest.json, the zip; same path rules);
`.github/workflows/pages.yml` publishes it, called by `build.yml` after a
release only while the repository variable `PAGES_ENABLED` is `true`.
`tests/installer/e2e.py` runs the page in Chromium with OPFS as the drive
(local only). CSP: self only, no inline script or style.

Fuzzing (Linux clang, e.g. Docker `silkeh/clang:19`; `tests/fuzz/README.md`):
`tests/fuzz/build.sh ../crosspoint-reader ../deps/ArduinoJson /tmp/fz && tests/fuzz/run.sh /tmp/fz /tmp/fuzz-work 1200 3`
drives `WebServer.cpp`, `WebSocketsServer.cpp` and `KindleServeRules.h` with
network input and checks that every path the bare rules allow is safe in
the firmware's view; CI runs each harness 30 s. A finding becomes a unit
test in `kindle_serve_rules_test`/`kindle_serve_server_test` before the fix.

No PlatformIO: `tools/build.py` reproduces the simulator's source set and
flags, plus `FREEINK_FONT_ENABLE_AUTOHINT=1` and `FREEINK_FONT_ENABLE_CFF=1`
from the device build (FreeType's auto-hinter, which `TtfEpdFont` asks for
with TTF/OTF book fonts, and CFF-outline .otf fonts). It compiles from `build/fw`, a hard-link mirror of the firmware in
which only `SOURCE_PATCHES` files are edited copies (headers included); the
firmware checkout is never modified. English text: `i18n/english-overrides.yaml`
(sentence case, Kindle wording) is applied to a copy of the translations
(`tools/i18n_overrides.py`) and `gen_i18n.py` runs again on it; its
`lib/I18n` output goes into the mirror only. The build stops on a key that
english.yaml lacks or a changed printf specifier. New labels from an
upstream release arrive in Title Case until an override is added. Each patch carries its reason. They
cover: board tag; Home's five fixed rows in every theme and mode, Library,
Browse files, Get books, Settings, Power (`src/KindleGetBooks.h`
`kindle_home`, tested; `HomeActivity.h/.cpp`; Power opens
`src/KindlePowerActivity.cpp`, icon `UIIcon::Power` in `BaseTheme.h`, bitmaps in
`LyraTheme.cpp`); Get books (`src/KindleGetBooksActivity.cpp`, rows by device
in `kindle_get_books`, tested): Catalogues with outgoing network, Plugins when
on, Wi-Fi transfer and Calibre with servers allowed (straight into that mode of
`CrossPointWebServerActivity`, no mode picker, so no Create hotspot; leaving
goes Home), USB transfer (bare, `CPK_USB_TRANSFER=1`), else a line saying
how; returning from them focuses Get books; Cover Grid is gone from UI theme
(`UITheme.cpp supportsCoverGrid()` false: a saved Cover Grid loads as Lyra); Settings
rows by device (`src/KindleSettingsRows.h`, `kindle_rows::shown`, tested):
`SettingsActivity.cpp`'s `addAction` drops action rows this Kindle cannot use
(firmware Wi-Fi networks on bare or offline; Sync, OPDS servers and Manage
fonts offline; the firmware update rows always; Controls > Page buttons,
the firmware's Side buttons, without page keys: `kindle_input::hasPageKeys()`);
Library gains Show hidden files and Show file extensions (`sectionFor`) and
Clear reading cache; Display rows are sorted under headings Light, Sleep,
Pages, Appearance (`kindle_rows::displayGroup`, tested; unknown rows last);
action rows that open a screen show "›" as their value; each row has a
help line (`item.subtitle` from `src/KindleSettingHelp.cpp`, by setting key
or action, strings `STR_KINDLE_HELP_*` in `english-additions.yaml`; a new
upstream row has none until added); Clock has no Sync
clock now (`ClockSettingsActivity.h/.cpp`) and adds Connectivity >
"Wi-Fi" first and "Maintenance access" last (bare, trusted helpers);
`SettingsList.h isHiddenOnDevice()` hides the power button's settings where
powerd owns sleep; one-time
Kindle steps after settings load, the idle wait and Power > Sleep (`main.cpp`);
keep-awake holds (File transfer, Calibre, Wi-Fi selection, the keyboard)
that count only while a touch, key or server request came within 10 min
(`main.cpp` patch, `src/KindleAwakeHold.h`, tested; every request, upload
chunk and WebSocket frame calls `kindle_serve::noteRequest()` in both
modes; `CPK_TEST_HOLD_WINDOW_MS` shortens the window); reader touch
zones and always-on page taps (`ReaderUtils.h`); light tap and screen tracking
(`ActivityManager.cpp`); hidden Kindle/jailbreak folders (`LibraryBuilder.cpp`,
`FileBrowserActivity.cpp`, kept in step, plus the `.kindle-library-N` marker in
`KindleSettings.cpp`); a 32-bit framebuffer index (`DirectPixelWriter.h`); Screen Margin up to 250
(`CrossPointSettings.h`, for the Scribe's long lines); bare networking (see
"Wi-Fi link"): the connect step in `WifiSelectionActivity.cpp`, the
credential store off (`WifiCredentialStore.h/.cpp`), no Wi-Fi
transfer or Calibre in Get books with the servers off (`CoverGridHomeUi.cpp`
keeps its patch, unreachable since Cover Grid left), activity
hooks (`ActivityManager.cpp`) and the refused-fetch text
(`CatalogActivity.cpp`); bare KOReader sync (see "KOReader sync"): its
credential store (`KOReaderCredentialStore.h/.cpp`), the account key
(`SyncRequest.cpp`), the refusal on the sync and sign-in screens
(`KOReaderSyncActivity.cpp`, `KOReaderAuthActivity.cpp`) and Sync on sleep
(`main.cpp`); bare OPDS stores (see "OPDS credentials": `OpdsServerStore.h`,
`OpdsTokenStore.h`); two-finger tap always Home
(`MappedInputManager.cpp`, `HomeButtonSettingsActivity.h/.cpp`); the reader
menu in groups (`src/KindleReaderMenu.h`, from dyad.ink's
`ReaderMenuGroups.h`, tested: Go home first, then Go to, This page, Display,
More; an unknown upstream row goes into More before Delete book cache), its
headings and "›" in `EpubReaderMenuActivity.h/.cpp` (the toolbar's More panel
shares the order through `buildMenuItems`), and Delete book cache confirms
(`EpubReaderActivity.cpp`); time left in the chapter after the page count
and the chapter edge mark (`src/KindleReaderExtras.h/.cpp`, tested; dyad.ink
`ReadingPace.h` and `SpreadStatus.h` copied unchanged to `src/dyadink/`):
`renderStatusBar` sets the time left around `GUI.drawStatusBar` (patched
`BaseTheme.cpp` page count) and draws the mark; Customise status bar gains
"Chapter edge mark"; both kept in `/.crosspoint/kindle-reader.txt`, not
settings.json; Back to previous place (`EpubReaderActivity.h/.cpp`
hooks: each page shown, the reader's own re-layout move, the menu action;
glue in `src/KindleReaderJumpBack.cpp`); the footnote popup
(`src/KindleNoteActivity.h`, glue and screen in `src/KindleReaderNote.cpp`;
dyad.ink `NoteText.h/.cpp` unchanged in `dyadink/src/dyadink/`, put into
the mirror by `MIRROR_ADDS`): a tapped footnote link, the only footnote and
the picker's choice show the note over the page; "Go to note" is the old
jump; any other link or an unfound note jumps. The chapter is untrusted:
NoteText scans at most 2 MB, keeps a 16 KB window and returns at most 1200
characters (`tests/kindle_note_test.cpp`, hostile inputs); sleep screen
layouts (`src/KindleSleepScreen.h` rules, tested; drawing in
`KindleSleepScreen.cpp`): Sleep screen gains Book info, Highlight and Rotate
(values 9..11 after upstream's in `CrossPointSettings.h`, labels from
`i18n/english-additions.yaml`: port keys `STR_KINDLE_*`, appended to the
English file, the build stops if english.yaml gains one), `SleepActivity`
`onEnter` split into `kindleEnterFirmware` (upstream's body) and
`kindleDrawIfFoundFooter` (`/if_found.txt`, first 1 KB, 3 lines, drawn only;
shown with `HalDisplay::kindleShowBwBandFrom` so a gray cover keeps its
grays; not on Quick Resume), a cover screen with no cover draws a jacket
(dyad.ink `JacketPattern.h`, `CoverFrame.h`, `Mix.h` unchanged in
`src/dyadink/`), Rotate's last layout in `/.crosspoint/kindle-sleep.txt`;
the Dyadell theme (`src/KindleDyadellTheme.*`, plan step 12 part 1; UI_THEME
value 4, Cover Grid's, as `KINDLE_DYADELL`, the default for new settings
files; label from `english-additions.yaml`): sizes from
`kindle_geometry::mmToLogical`, rules and bars on whole panel pixels
(`crispPx`, `crispFloor`), a breadcrumb header (dyad.ink `Breadcrumbs.h/.cpp`
unchanged in `src/dyadink/`, fed by three `ActivityManager.cpp` edits; a
screen pushed over Home or the reader names it "Home" or "Book") whose
crumb is the header's Back tap target, the SDK's Bar selection style
(`FreeInkUICore.h`, `FreeInkApp.h`, `list.h` patches, from dyad.ink SDK
`ba964271`), group labels in capitals (`UIThemeTokens.h` calls
`kindleThemeTokens`), Home rows with the same bar; part 2: Archivo faces
(`src/fonts/kindle_archivo_<pt>_<weight>.h`, generated by
`tools/make_dyadell_faces.py` = `mise run dyadell-faces`, the firmware's
fontconvert.py, no autohint; OFL in `licenses/`; two sets, the large one
when the zoom is under 138%, sizes and weights from
`docs/dyadell-type-audit.md`) take the three UI font slots while Dyadell is the
theme (`src/KindleDyadellFonts.*`: `main.cpp` starts the font system with
them, a theme change is applied by `ActivityManager::loop` under the
render lock; a UI font from the storage still wins), label and title
faces; the breadcrumb's Back chevron is drawn (a filled shape at capital
height, not the font's tiny "‹"); the breadcrumb and group labels in tracked capitals (`list.h`
`kindleHeaderCaps`, the label font slot in `UiAppHelpers.h`/`BaseTheme.cpp`),
titles with a full stop unless `KindleDyadellTheme::nextTitleIsName()`
(folders, the book in the reader menu, the dictionary headword,
catalogues); the reader's "won't open"/"won't load" message pages
(`drawMessagePage`, `STR_KINDLE_*` strings); option popups focus in black;
tabs underlined, no grey; Browse files' path footer on the margins.
Dyadell's Home (dyad.ink's Open book home, 04994b31; `src/KindleDyadellHome.h`
rules and files, tested in `kindle_dyadell_home_test`; glue and drawing in
`KindleDyadellHome.cpp`): the theme's `drawRecentBookCover` and
`homeCoverThumbHeight` overrides fill a tile as tall as the rows leave
(`metrics()`); its layout is design A, "Bookplate", of the design study
(card with the progress line at the cover's foot, the last sentence as a
pull quote, today's reading and a goal meter at the foot over a hairline
the pet stands on, gaps on a 4 mm step; `footText`, `meterFilled`); the
card's focus bar shows only with page keys; `fitTile` shrinks the cover,
tightens gaps, then drops the page line, the foot and the quote on a short
tile (PW2); the header
on Home (no title, no Back) shows the date as its title and the time
beside the battery; the top row (breadcrumb, time, percentage) is in the
body face (UI_10), a dot between the time and the battery, the battery a light outline with a bolt beside it while
charging. Today's reading
comes from `PaceFollower::lastReadMs` (`kindleReaderPageShown`), the place
from the `~EpubReaderActivity` patch (chapter, page, minutes left, the last
sentence of the page before via dyad.ink `LastLine`); files
`/.crosspoint/kindle-home.txt` (goal, pet), `kindle-home-records.txt`
(dyad.ink `ReadingLog`, `PetStats`), `kindle-home-place.txt`, all read
bounded and strictly (2 KB, absolute path, text tidied), never logged. The
pet (dyad.ink `pet.c`, `PetSprites.h`, `HomePet.h` unchanged in
`src/dyadink/`, drawn at about 0.33 mm a cell) stands on the hairline at a spot picked each visit (`CPK_TEST_PET_SEED`
fixes it for tests); a tap on it (HomeActivity patch, before the tile's)
opens `KindlePetPickerActivity`, as Settings > Display > "Home pet" does;
Reader > "Daily reading goal" (`IntervalSelectionActivity`, 0..120). Both
rows show only while Dyadell is the theme.
Library and catalogues with a Search button keep the firmware header (its
buttons);
Search in Go to
(`src/KindleBookSearchActivity.cpp`, adapted from dyad.ink: one list, help in
each row's second line, a touch stops a scan; the chapter text is untrusted,
see the bounds in its header comment); chapter-edge page turns
(`EpubReaderActivity.cpp`, dyad.ink `PageTurn.h` copied unchanged to
`src/dyadink/util/`, tested): a forward turn at the end of a partial cache
builds on, an empty chapter is clamped to its start. No
vibration motor or tilt page turn: `src/BoardConfig.h` and
`src/HalTiltSensor.h` turn both off, so Settings hides their rows. The
selection highlight is black with white text, not Lyra's LightGray dither,
which blurs when scaled to the panel (`LyraTheme.h` metric; Home rows in
`LyraTheme.cpp`, with a colour for `GfxRenderer::drawIcon`); the selected
recent-book tile gets a 4 px black outline instead (`LyraTheme.cpp`,
`Lyra3CoversTheme.cpp`). An
`old` string that no longer matches stops the build.

Off-device runs: `qemu-arm build/crosspoint` with `CPK_FAKE_FB=<dir>` (frames
as PGM; `CPK_FAKE_PANEL=1860x2480` for a Scribe-sized panel, default PW3), `CROSSPOINT_SIM_SD=<dir>` (storage root) and
`CROSSPOINT_SIM_INPUT_SCRIPT` (scripted taps/swipes in *logical* pixels,
853x1152 portrait on the PW3 at 125%, 930x1240 on the Scribe at its default 200%; times are absolute within a segment, each `WAIT`
starts a segment and matches a log-line regex). Scripted input bypasses
`KindleInput` (the unit test covers that) and keeps the stock idle timing
unless `CPK_TEST_IDLE_WAIT=1`. Other test hooks: `CPK_TEST_SLEEP=1` with
`CPK_POWER_STATE_PATH`/`CPK_HALL_PATH` or `CPK_TEST_COVER` (lid switch
events, e.g. `5000:1,9000:0` = close at 5 s, open at 9 s; in edge mode each
is one move whatever its value; `CPK_TEST_COVER_AFTER_WAKE` = the same for
the process after the wake), `CPK_TEST_POWER_TAP_MS`,
`CPK_TEST_BACKLIGHT_ROOT` (a folder used as /sys/class/backlight/, with
`CPK_FAKE_DEVICE="Oasis 3"` for that model's light layout),
`CPK_TEST_IP_DELAY_MS`, `CPK_TEST_HOLD_WINDOW_MS` (keep-awake window,
1000..600000), `CPK_POWER_LOG_SEC`, `CPK_TEST_KEYS` (key taps through
the real key path, e.g. `12000:109` = next page at 12 s), `CPK_TEST_TOUCH`
(one-finger taps in raw *panel* coordinates 0..1 through the real touch
path, so the auto flip applies, e.g. `8000:0.7:0.637`),
`CPK_TEST_ACCEL_PATH` (the accelerometer's value file for the auto flip),
`CPK_TEST_BATTERY_DIR` / `CPK_TEST_CHARGER_DIR` (folders read instead of
`max77796-battery` / `-charger`), `CPK_TEST_POWEROFF` (the empty-battery
power-off writes `poweroff` there and exits 0 instead).

CI: `.github/workflows/build.yml` runs the steps above on every push (setup,
build, unit test, 30 s fuzz smoke, 20 s qemu start-up runs at PW3, PW2 and Scribe sizes, package); a `v*` tag matching
`VERSION` publishes the release with its CHANGELOG section.

## On-device testing

- Deploy: copy `build/pkg/extensions/crosspoint` to `/mnt/us/extensions/`
  (USB drive `extensions/`) and `build/pkg/documents/*.sh` to
  `/mnt/us/documents/`. The zip's only top-level folders are `documents/`,
  `extensions/` and `fonts/`, so users merge them onto the drive as-is
  (`docs/install.md`; needs the jailbreak plus the Universal Hotfix for
  scriptlets; KUAL is optional). The probe scriptlet is in
  `extensions/crosspoint/extras/`, copied to `documents/` only for a device
  report. These scriptlets (`scriptlets/`) find the app in `extensions/crosspoint` or a
  future KPM install (`/mnt/us/kmc/kpm/packages/crosspoint`). Their
  `# Icon: icons/x.png` line is replaced by the PNG as a data: URI when
  packaging (`scriptlets/icons/`, drawn by `tools/make_icons.js`).
- Log: `/mnt/us/crosspoint/crosspoint.log` (previous run: `.old`).
- With a shell (USBNetwork or Wi-Fi SSH): `sh
  /mnt/us/extensions/crosspoint/bin/crosspoint.sh`. The launcher pauses `cvm`
  with SIGSTOP and its EXIT trap must always resume it. If a run hangs:
  `killall crosspoint; kill -CONT $(pidof cvm)`.

## Invariants

- No personal data in what users share: every firmware log line passes
  through `HWCDC::write` (`src/HardwareSerial.h`), which drops Wi-Fi names,
  addresses, host names, user names, URL logins/tokens and books: storage
  paths (whole, folders too, except hidden folders such as the hash-keyed
  `/.crosspoint` caches and the firmware's own: `kPathStart`), bare book
  file names, titles, authors, KOReader document ids and sync metadata
  (`KindlePrivacy.cpp`; add a rule and a test line when the firmware logs a
  new one; each rule has cheap `needs` hints so most lines skip the
  regexes). The probe collects no host name or command lines. This port's
  own `[kindle]` messages must not print such values either; its `[SIM]`
  storage lines go through the scrubber (`HalStorage.cpp`).
- Logical sizes come from `kindle_geometry::get()` (panel from FBInk, zoom),
  never from `EInkDisplay::DISPLAY_*`, which are the largest supported panel
  (Scribe), used only for storage.
- No 16-bit framebuffer offsets: they fit the 800x480 Xteink (48 KB) but wrap
  on this panel. Two were found (`HalDisplay::drawImage`, `DirectPixelWriter`).
- The buffer-to-panel mapping is fixed (`HalDisplay.cpp panelMapping`, always
  RotateCW); the firmware rotates content itself. `HalGPIO.cpp
  panelToLogical()` must stay its exact inverse for each orientation. The
  bare Oasis 3 auto flip sits outside both: `KindleScreen` turns the built
  panel image by 180 degrees (`kindle_flip::rotate180`) and `pollKindleTouch`
  turns the touch back (`flipTouch`) before `panelToLogical()`, so the pair
  stays exact in both states (`tests/kindle_flip_test.cpp`).
- Pages are presented once: the B/W base only records the requested refresh
  mode and the gray pass presents base plus grays together.
  `cleanupGrayscaleBuffers()` must still present a pending base if the gray
  pass never happens. `KindleScreen` refreshes only the changed rectangle;
  FULL_REFRESH sends the whole panel with a flash.
- Exit statuses: 3 = no display, 4 = no touch, 11 = Home > Power >
  Restart dyad.ink when the launcher restarts CrossPoint (bare, `CPK_RESTART_EXIT=1`
  set by `crosspoint-bare.sh`, environment only; `kRestartExitStatus`: the
  launcher's outer loop runs the script again from disk with its first
  environment, so a new launcher, helper or default takes effect; without
  the variable Restart re-executes the binary as before), 10 = Power > "Exit to
  Kindle" (bare, was "Boot stock Kindle"; `kindle_system::kBootStockExitStatus`; `crosspoint-bare.sh`
  passes it on as its own), 12 = Home > Get books > "USB transfer" (bare,
  `kUsbTransferExitStatus`, passed on the same way), 13 = Home > Power >
  "Restart Kindle" (bare, only with `CPK_KINDLE_RESTART=1`, environment only;
  `kKindleRestartExitStatus`, passed on the same way: the caller shuts the
  Kindle down cleanly and reboots it; CrossPoint reboots nothing). Startup failures exit so the launcher
  restores the Kindle UI. Never leave the user on a frozen screen: the
  launcher's start-up watchdog (`CPK_START_TIMEOUT`, 45 s) waits for the
  `[kindle] first frame shown` log line and otherwise kills CrossPoint and
  signals itself, so the cleanup runs even if CrossPoint is stuck in the
  kernel. The cleanup ignores INT/TERM/HUP (not default) so that signal
  cannot cut it short. Keep that line's text in step with
  `KindleScreen.cpp present()` (CI checks it).
- Do not grab or test-grab the power-key device: powerd reads it.
  Page-key devices are grabbed, unless one also has the power key under the
  Kindle framework. Every KEY_POWER device is read; one press seen on two
  (Oasis 3, PW4) is passed on once: a second "down" within 500 ms of event
  time with no release between is dropped (`handleKey`, `powerDown`;
  later presses count again, so a lost release cannot swallow one).
- Never `writev()` with an empty first segment to `/mnt/us`: it is FUSE
  (`fuse.fsp`), and before Linux 4.4 `fuse_fill_write_pages()` then loops in
  the kernel if the next segment's page is not mapped (CVE-2015-8785: state
  R, survives SIGKILL, holds the file's lock). musl's stdio did that for
  every unbuffered write (every log line). `src/KindleStdioWrite.c` (from
  upstream `be4b0c6`) replaces musl's `__stdio_write()`; it copies the start
  of musl's `struct _IO_FILE`, so recheck it when the Zig version in
  `tools/setup.sh` changes (CI: `kindle_stdio_test.c` and a `qemu-arm
  -strace` check for `write(2,`). Upstream found this to be the cause of
  every PW4 hang (kernel 4.1.15); the PW3's 3.0.35 and the Oasis 3's 4.1.15
  have the bug, the Scribe's 4.9 does not.
- HAL stub rule (from the simulator): when newer firmware calls a new HAL
  method, add a matching no-op in `src/Hal*.h`, mirroring its signature.
- `simulator_main.cpp` ends with `_exit()`: the render task never returns, so
  global destructors must not run.

## Input

- Touch layout is in `docs/manual.md` ("Getting around"). `HalGPIO::wasSwipe` passes swipes in
  every direction. Menus' left 10% = Back (synthesized in `kindleTouchUp`,
  not on Home, the reading page itself or keyboards; screens stacked over a
  book, such as the reader menu, chapter list and Search, have it:
  `kindleSetActivity` gets `isForegroundReader()`; off on FrontlightPanel,
  KindleNote and Dictionary* screens, whose controls sit there, and on
  OpdsBookBrowser it stops 12 mm above the bottom, the pagination bar).
  Two-finger tap = Home
  (`KindleInput.cpp`), always: its tap action is not a setting
  (`MappedInputManager.cpp` patch; Home Button Gestures lists only Double
  tap); longer two-finger holds do nothing. Leaving is Home > "Power"
  (`src/KindlePowerActivity.cpp`, every row but Sleep confirms): Sleep (the
  main loop's power-button sleep path, `kindleTakeSleepRequest`), Exit to
  Kindle (framework: `kindleRequestExit`); bare rows, see "Bare system".
- Touch targets at least 9 mm in every theme (`src/KindleTouch.h/.cpp`,
  `docs/dyadell-touch-audit.md`, `mmToLogical(9)`, never under 44):
  `kindleThemeTokens` raises the FreeInkUI tokens for every theme,
  `kindleTouchMetrics` (from `UITheme::getMetrics`) the row, tab and key
  metrics; Base, Lyra and Dyadell draw Home rows from the adjusted metrics,
  not their static `values`, so drawing and touch agree. Firmware constants
  are raised where used (`kindle_touch::Px`, or `kindleMinTouchSize()` in
  patches that only declare it). A tap in no target goes to the nearest one
  within 1.5 mm (`findTouch` patch, `fui::touchGapSlop`; never a release
  with no position, x or y -1, which is a swipe: `kindle_touch_slop_test`); popup choices
  split their gaps (`option-dialog.h`). Book links: 2 mm slop, 6 mm width
  floor (`EpubReaderUtils.h`). A screen that lays rows out from its own
  height must raise that height, not rely on the list's floor (it applies
  only when a list sets none).
- Tap flash (the user's choice: a flash on release, no touch-down
  highlight, which upstream dropped for its extra refresh and lost slow
  taps): a release on a control shows it inverted (white on black, a
  selected row), or framed in black (the Home card, whose cover keeps its
  grays), before its action runs: `kindleTouchFlash` (HalDisplay.cpp,
  logical rect to buffer, one flash a tap) -> `kindle_screen::flash`
  (inverts what is on screen, DU refresh of that rect, waits for it; the
  next frame's diff restores it; a control already mostly black is left).
  Callers: `UiAppHost::routeTouch` (list screens, via the SDK's
  `kindleTapTarget`, the control `findTouch` picks), `OptionPopup` (choices
  and confirmations), `wasBackGesture` (the header crumb), Home's rows, card
  and pet (HomeActivity patch, `kindleDyadellHomeCardRect`).
- Page taps always work (`gestureAllowsTap` patched): the firmware default
  for both page-turn gestures is SWIPE_ONLY, and a reset settings file once
  left tap page turns off. Swipes follow the setting.
- A press and release read in the same poll (power key, cover) are split
  across two frames (`powerReleasePending`, `coverPressPending`), otherwise
  the firmware sees a 0 ms hold and ignores it.
- Idle: the patched main loop calls `kindleIdleWait()`, which blocks in
  `poll()` on the touch and power-key fds (500 ms cap) unless input is in
  flight. Fast-loop screens (`skipLoopDelay`: File transfer, Calibre,
  Clear cache, Clock sync, font download) call `kindleBusyWait()`
  instead of the firmware's `yield()`, which returned at once (a 1 kHz
  spin): up to 5 ms in the same `poll()`; the reader's background build
  keeps a plain yield. While an HTTP server runs (`kindle_wake`,
  `src/KindleWake.h`, from upstream `ceb7360`: counted from `begin()` to
  `stop()`) the wait is up to 50 ms and also ends when a server thread
  queues a request or WebSocket event (a non-blocking pipe; `notify()`
  after the push, `drain()` after the wait). Idle File transfer page under
  qemu: about 20% of a core down to 3-4%; a 20 MB upload as fast.

## Bare system (Oasis 3)

- `kindle_system::bare()` (`src/KindleSystem.h`): no Amazon framework,
  from `CPK_BARE=1/0` or `lipc-set-prop` missing from PATH. Launcher:
  `kual/crosspoint/bin/crosspoint-bare.sh` (sets `CPK_BARE=1`, leaves
  `CPK_NETWORK` as the environment has it, pauses and restores nothing; after
  an abnormal exit it runs `$CPK_WIFI_CMD down`).
- When bare, the binary never runs lipc: front light through sysfs
  (`src/KindleLight.h`, `HalFrontlight.cpp`): brightness = how much light, warmth = a cross-fade
  between the white and the amber channel (0 = all white, 100 = amber
  only; `whiteMixLevel`, `amberMixLevel`), light off = both 0. Oasis 3
  (FBInk "Oasis 3"): white `max77796-bl` (linear), amber `lm3697-bl1`
  (its chip is exponential; never below `kAmberFloor` 512), `lm3697-bl0`
  lights nothing and is zeroed once;
  elsewhere the first backlight folder, white only. `CPK_LIGHT_SYSFS` /
  `CPK_LIGHT_WARM_SYSFS` override (only `/sys/class/backlight/<name>` with
  `brightness` and `max_brightness`; only `brightness` is written, never
  created). `powerdOwnsSleep()` is false,
  no preventScreenSaver calls, the radio is never managed, SIGUSR2 is
  ignored, and kernel suspend only when told to (otherwise soft sleep):
  `CPK_SUSPEND_CMD` (`src/KindleSuspend.h`) runs a root-owned program that
  takes Wi-Fi down, suspends and brings it back (fork + execve, no shell,
  argv[0] only, stdin /dev/null, other fds closed, env `PATH` only; refused
  unless an absolute path to an executable regular file owned by root or
  this user and not group/world-writable; exit 0 = slept and woke, else soft
  sleep). Environment only: the bare launcher's deny list keeps it out of
  crosspoint.conf. Without it, `CPK_SUSPEND=1` writes "mem" itself (Wi-Fi
  must already be down). After a command wake with the cover still closed
  and no press it suspends again, at most once per 10 s
  (`kResuspendGapSec`). With the GPIO cover source the rule is stricter
  (`kindle_cover_gpio::resuspendAfterResume`): the Oasis 3's button and
  cover opening both wake through the power key, so a resume with no key
  press suspends again whatever the cover reads or what started the sleep,
  except a cover sleep resuming with the cover open (or unreadable).
  `CPK_TEST_RESUME_KEY=<n>` fakes a key with the n-th resume (tests). The "resumed after N s" figure on the command path
  is the wall clock across the program (the Oasis 3 kernel's
  BOOTTIME - MONOTONIC under-counts); log only, the gap uses CLOCK_BOOTTIME.
- Leaving when bare (nothing else draws on the panel): Home > "Power"
  (`src/KindlePowerActivity.cpp`, built on the firmware's `UiListActivity`;
  rows Sleep, Restart dyad.ink, Restart Kindle, Exit to Kindle; every row
  but Sleep confirms). "Restart dyad.ink" ("Restart dyad.ink?"):
  `kindleRequestRestart()` ends the frame loop as Exit does, then
  `simulator_main.cpp` closes the input devices and
  `SimulatorLifecycle::restartProcess()` re-executes the binary (same pid,
  same environment, minus the wake markers: no `CROSSPOINT_SIM_WAKE_REASON`,
  no `CPK_JUST_WOKE`, no `CPK_COVER_KEEP`, so a cold start with no 3 s
  power-press ignore; test scripts move to their `_AFTER_WAKE` values as on
  the wake restart). "Exit to Kindle" (was Boot stock Kindle; "The Kindle
  restarts into Amazon's software."): on confirm it draws "Restarting into
  the stock Kindle…" under the render lock, `kindleRequestBootStock()`
  freezes the panel (`kindleFreezeScreen`, so the menu's repaint never
  shows) and exits with status 10. CrossPoint never reboots the device; the
  launcher logs one line and exits 10 too. Get books' "USB transfer" (was a
  Home row above Power until plan step 5; its Lucide usb icon
  `src/KindleUsbIcon.h` is now unused; only with
  `CPK_USB_TRANSFER=1` in the environment, refused from crosspoint.conf by
  both launchers; `kindleUsbTransfer()`) confirms, draws its last frame
  (`KindleUsbTransfer.cpp`), freezes it and exits 12 the same way;
  `offBeforeLeaving("usb transfer")` (and `kindle_link::downBeforeLeaving`)
  runs at the end of `simulator_main.cpp`. Power > "Restart Kindle" (below
  Restart dyad.ink; only with `CPK_KINDLE_RESTART=1` in the environment,
  refused from crosspoint.conf by both launchers; `kindleRestartKindle()`)
  confirms ("Restart the Kindle?"), draws "Restarting the Kindle…"
  (`KindleRestartKindle.cpp`), freezes it and exits 13 the same way, with
  the same `downBeforeLeaving`/`offBeforeLeaving` ("kindle restart") first;
  `crosspoint-bare.sh` logs one line and passes 13 on. The caller offers
  the storage over USB; CrossPoint does nothing with USB.
- Maintenance access (bare; `src/KindleMaint.h` contract and checks,
  `KindleMaintAccess.cpp` state): the only row ("Allow maintenance logins") of Settings > Connectivity >
  "Maintenance access" (the last row, shown only with the helper below; turning it on confirms, "Turn on maintenance access?";
  turning it off does not), shown only when `CPK_MAINT_CMD` names a trusted helper
  (absolute; lstat: regular file, uid 0, not group/world-writable, owner-x,
  no set-id; checked again before every run). Environment only: both
  launchers refuse it from crosspoint.conf; `crosspoint-bare.sh` defaults it
  to `bin/maint.sh` when that passes the same rule (`ls -ln`). Run as
  `<cmd> on|off` (fork + execve, no shell, own process group, stdin and
  stderr /dev/null, env PATH only); first stdout line `on <addr> <port>` |
  `off` | `error <reason>`, strictly parsed (128 bytes, then plain
  "failed"). `on` runs in the background, polled from `HalGPIO::update()`,
  killed (whole group) at 90 s, then `off`; `off` 20 s. State in memory
  only (off at start); `offBeforeLeaving()` runs `off` before every sleep
  (`startDeepSleep`) and at the end of `simulator_main.cpp` (Exit, Restart,
  Exit to Kindle, signals). The address is shown on screen only; log
  lines carry the state and a scrubbed reason.
- Wi-Fi (bare; `src/KindleWifi.h` contract, rules and plumbing,
  `KindleWifiActivity.cpp` screen): Settings > Connectivity > "Wi-Fi", the
  first row (`SettingsActivity.cpp` patch, `kindle_rows`), shown only when `CPK_WIFI_CMD` names a helper trusted by the same
  rule (environment only, both launchers refuse it from crosspoint.conf;
  `crosspoint-bare.sh` defaults it to `bin/wifi.sh`). Run through
  `kindle_maint::spawn` as `<cmd> list|scan|add|forget`; `add` gets
  `<ssid-hex>\n<passphrase-hex>\n` and `forget` `<ssid-hex>\n` on a stdin
  pipe (the password never in argv, env, files or logs), the others
  /dev/null; up to 64 lines of 128 bytes, last `ok` | `error <reason>`
  (printable ASCII, shown as "Failed: <reason>", e.g. the helper's
  "Wi-Fi is in use"); timeouts list/forget 10 s, scan 40 s, add 75 s.
  Refused while Maintenance access is on or changing. Leaving the screen
  kills a run (whole group); also `stopHelper()` before sleep and exit.
  Names are shown through `displayName()` (invisible/bidi/control code
  points and bad UTF-8 as `?`) and never logged. The password:
  `KeyboardEntryActivity` (InputType::Password) is patched in
  `tools/build.py` to keep it in one reserved buffer, wipe its copies and
  pass one heap buffer that the screen wipes; `CPK_DEBUG_TOUCH` is quiet
  while any keyboard shows (`kindle_input::setQuiet`);
  `CROSSPOINT_SIM_SCREEN_TEXT` is refused from crosspoint.conf by the bare
  launcher.
- Wi-Fi link (bare; `src/KindleLink.h` state machine, `KindleLink.cpp`
  global and hooks, `KindleWifiConnect.cpp` screen): the reader's own
  network. `<cmd> up` (75 s; `ok` | `error <reason>`, "no saved network"
  has its own message), `down` (20 s), `status` (10 s; `link up` |
  `link down`, then `ok`; every 30 s while up, "link down" = Failed "Wi-Fi
  connection lost"). States Down / ComingUp / Up / Failed(reason), in
  memory, Down at start; polled from `HalGPIO::update()`, never blocking
  except `downBeforeLeaving`. On bare, `WifiSelectionActivity` is patched
  into the "Connecting to Wi-Fi…" step (elapsed seconds after 5 s, Back
  cancels, Confirm/tap retries after a failure) at every call site; the
  firmware's credential store is never read or written
  (`WifiCredentialStore` patch). `WiFi.h`: `begin` = request up (ssid and
  password ignored, never stored or logged), `status()` = the link state,
  `disconnect()` / `mode(WIFI_OFF)` = release. Ownership: the screen the
  step was pushed over (`kindleActivityPushedOver`/`kindleActivityExiting`
  hooks in `ActivityManager.cpp`) holds the link, so it also goes down when
  that screen exits without calling disconnect. Down before every sleep
  (`startDeepSleep`), at the end of `simulator_main.cpp` (exit, restart,
  USB transfer, boot stock, signals), at the empty-battery power-off and on
  `ESP.restart()` (`kindleRadioOffForRestart`); the bare launcher runs
  `down` after an abnormal exit. Log lines carry the state and the failure
  kind only ("timed out", "no valid answer", "helper error"), never the
  helper's reason. Tests: `tests/kindle_link_test.cpp`.
- Private credential files (bare; `src/KindlePrivateFile.h` file rules,
  `KindlePrivateStore.h` load/save glue for a firmware `PersistableStore`
  whose `loadFromFile`/`saveToFile` a `SOURCE_PATCHES` entry declares
  again): folder `/etc/cxpoint` (`kCredDir`, 0700, owned by this user; a
  symlinked or group/world-accessible folder is refused); each file 0600,
  written as a 0600 temp file with O_EXCL|O_NOFOLLOW in the same folder,
  fsync, rename; read with O_NOFOLLOW|O_NONBLOCK, regular file, size-capped
  per store. `CPK_TEST_CRED_DIR` (absolute) moves the folder for tests:
  environment only, both launchers refuse it from crosspoint.conf. The
  firmware's copy on the storage is overwritten with zeros and removed at
  every load, never read (one `[kindle] <store>: removed <file> ...` line,
  no contents).
- KOReader sync (bare; `src/KindleKosync.h` rules,
  `KindleKosync.cpp` glue): the account file is `/etc/cxpoint/koreader.json`
  (the rules above, at most 16 KB). The firmware's `/.crosspoint/koreader.json` on the
  storage is overwritten with zeros and removed at start, never read (one
  log line). Server URL: https only (`kBareHttpsOnly`, the one switch); no
  scheme = https; anything else makes `getBaseUrl()` empty, so no request
  is built, and the sync and sign-in screens show "Sync server must use
  https://" without bringing Wi-Fi up. `SyncRequest::account()` (kept in
  bookmark and reading-session files on the storage) is an MD5 digest of
  user and server. Manual sync and sign-in hold the link through the
  "Connecting to Wi-Fi…" step like OPDS. Sync on sleep (`syncBookOnSleep`
  patch): the firmware's 20% battery rule, then `kindleSleepSyncBegin`
  brings the link up and sets `sim_http_fetch::deadlineMs()` to
  `kSleepSyncCapMs` (20 s for joining and every request: curl `--max-time`
  with what is left, no fetch with under 1 s left); `kindleSleepSyncEnd`
  clears it and runs `downBeforeLeaving` whatever happened. On bare every
  fetch passes request headers, body and the Basic-auth login to curl as
  0600 temp files (`-H @file`, `--data-binary @file`, `-K file` with
  `user = "..."` quoted by `curlUserConfig`), not in its command line; a
  header or login with CR, LF or NUL is refused. Framework: none of this
  (the firmware's file and http as upstream, `-u user:password`). Tests:
  `tests/kindle_kosync_test.cpp`.
- OPDS credentials (bare; `src/KindleOpds.h`, `KindleOpds.cpp`): the
  catalogue list `/etc/cxpoint/opds.json` (whole: names and URLs too, which
  can name a home server; nothing else reads the file) and the OAuth tokens
  `/etc/cxpoint/opds_tokens.json`, by the rules above (at most 64 KB each);
  the storage's `/.crosspoint/opds.json` and `opds_tokens.json` are wiped,
  never imported (logins are entered again). The firmware's "obfuscation"
  of passwords, header values and tokens is an XOR with the MAC, which this
  port fakes as a constant: treat those files as plain text. LCP
  (`lcp_passphrases.json`, `lcp_device.json`) stays on the storage as
  upstream: this build has no `FREEINK_LCP_RELEASE_KEY`, so LCP enrolment
  and unlock never run and these files are never written; LCP books open
  from the `<book>.key` sidecar (`BookKey.cpp`), not from these files.
  Framework: none of this. Tests: `tests/kindle_opds_test.cpp`.
- Battery (bare; `src/KindleBattery.h` rules and checks,
  `KindleBatteryWatch.cpp` I/O and actions): no powerd, so CrossPoint
  watches the max77796 gauge. Critical = Amazon's boot check: capacity < 4
  or `voltage_now` <= 3460 mV (mV on this kernel), unless charger `online`
  and `charging`; unreadable or implausible values (capacity > 100, mV
  outside 2000..5000) never count; two critical readings >= 5 s apart.
  Read every 30 s from the frame loop (`kindle_battery::tick()` in
  `simulator_main.cpp`, after `loop()`, so no activity code is on the
  stack; 5 s while confirming), in `waitOnSleepScreen` and in
  `kindleSleepUntilWake` right after each resume, before the re-suspend
  decision (`checkAfterResume`, both readings taken there). Empty: log
  line, last frame "Battery empty" under the render lock (kept, frozen),
  `kindle_link::downBeforeLeaving` and `offBeforeLeaving("power off")`,
  `kindle_input::end()`, `sync()`, sysrq
  `s` and `u`, 2 s, `reboot(RB_POWER_OFF)`; if that returns, exit 10 (the
  caller starts Amazon's software). Low (<= 10%, no charger): the
  firmware's `drawPopup` once over a still screen; re-armed by the charger
  or 13%; `CPK_BATTERY_WARNED` (set by CrossPoint, refused from
  crosspoint.conf) carries the latch across the wake restart. Framework:
  none of this (powerd owns it). `HalGPIO::isUsbConnected()` is the
  charger's `online` on an Oasis 3 (3 s cache), else `true` as before;
  `wasUsbStateChanged()` is latched per frame.
- Network features (`src/KindleNet.h`): `networkAllowed()` (outgoing)
  gates `WiFi.begin`, `NetworkClient::connect` and the curl fetch;
  `serversAllowed()` gates `softAP`, `WebServer`/`WebSocketsServer::begin`
  and mDNS. Framework: both follow `CPK_NETWORK` (default on), as before.
  Bare: outgoing = `CPK_NETWORK` if set (0 = all off), else on exactly when
  `CPK_WIFI_CMD` is trusted; servers only with outgoing on AND a trusted
  helper (`CPK_NETWORK=1` alone: no Wi-Fi transfer or Calibre row in Get
  books), and then only while File transfer or Calibre
  is open (below). The firmware update rows are hidden on
  every Kindle (`kindle_rows`). Rules: `outgoingRule`/`serversRule`,
  `tests/kindle_net_test.cpp`. Fetches are hardened in both modes
  (`SimHttpFetch.h hardened()`): curl `-q`, `--proto =http,https` (also
  redirects), `--url`, `--max-time` 900 s on every fetch (`kMaxFetchSec`,
  `maxTimeSec`; less before a Sync-on-sleep deadline; exit 28 = "the server
  took too long" on the catalogue's error screen), 64 MB cap (`--max-filesize` and a size check before
  reading), curl's stderr to /dev/null with `[kindle] fetch failed:` lines
  by exit code, file:// only with `CROSSPOINT_SIM_HTTP_MOCK_ROOT` (the bare
  launcher refuses `CROSSPOINT_SIM_HTTP_*` from crosspoint.conf); TLS is
  always verified (curl's CA bundle; 77 = none installed). The reason is
  shown on the catalogue's error screen (`kindleTakeFetchFailure`).
- Page-turn buttons: any device with KEY_PAGEUP/KEY_PAGEDOWN
  (`classifyKeys`), previous = `BTN_UP`, next = `BTN_DOWN` (the firmware's
  side buttons: PageBack/PageForward in the reader). A release in the same
  poll as its press waits a frame. `CPK_PAGE_KEYS_SWAP=1` swaps them; the
  auto flip swaps them again (`kindle_flip::keyIsNext`).
- Auto flip (`src/KindleFlip.h`; `setUpAutoFlip`/`pollAutoFlip` in
  HalGPIO.cpp): on a bare Oasis 3 (`CPK_AUTO_FLIP=0|1`, environment only,
  default on there and off elsewhere, where nothing changes) the whole UI
  turns by 180 degrees when the Kindle is held with the buttons on the left.
  The `bma2x2` input device is found by `name` under /sys/class/input (real
  folder under /sys/devices/), its `value` read bounded and strictly parsed
  ("x y z", each -32768..32767; anything else = no reading), never written.
  y >= +400 normal, y <= -400 turned round, else keep; a change needs two
  readings in a row, sampled at most twice a second from `HalGPIO::update()`
  and never while a finger or a page key is down (so a release maps like its
  press) or asleep. A change re-sends the frame on the panel, turned, with
  one full refresh (`kindle_screen::setFlipped`); later frames, `redrawLast`
  and the frozen "Restarting into the stock Kindle…" frame are built turned.
  Start-up and the wake restart take a decisive reading before the first
  frame, else the last state: `CPK_AUTO_FLIP_STATE` (set by CrossPoint
  itself, so it crosses both restarts) or `.kindle-flip` ("0"/"1") in the
  data folder. The bare launcher refuses both variables from
  crosspoint.conf. Scripted input (`CROSSPOINT_SIM_INPUT_SCRIPT`) is in
  logical pixels and is not flipped; use `CPK_TEST_TOUCH` for panel taps.

## Sleep, power, Wi-Fi

- Framework launcher mode (`CPK_KINDLE_MODE`, crosspoint.conf, only
  `classic` or `koreader`; anything else = classic; from upstream
  `73e2a09`, there the default, here an option): `classic` is everything
  below. `koreader` (needs `lipc-wait-event`) pauses only awesome
  (`CPK_PAUSE_KINDLE_UI=wm` unless set), leaves preventScreenSaver alone and
  exports `CPK_POWERD_SLEEP=1`: `openKeyDevices` then reads no power key
  (page keys still, and a device with both keeps its no-grab rule), so
  `powerdOwnsSleep()` is true, the 8th gen path below. `CPK_POWERD_SLEEP`
  itself is not taken from crosspoint.conf and is ignored on bare.
- No power button device (Kindle 8th gen) or `CPK_KINDLE_MODE=koreader`:
  powerd owns all sleep
  (`powerdOwnsSleep()` in HalGPIO.cpp). CrossPoint sets preventScreenSaver
  back to 0, leaves the cover to powerd (no hall polling), sends its own
  sleep requests to powerd (`powerButton 1`, then waits for the screensaver
  to come and go), resets powerd's idle timer (`touchScreenSaverTimeout`,
  once a minute while touched or while a keep-awake hold counts:
  `kindlePowerdHoldAwake()` from `kindleHoldAwake`; it grabs the touchscreen) and drops touches
  while the screensaver shows. The launcher's powerd watcher (explicit event
  list, never '*': the Kindle may run its own '*' watcher, and cleanup pkills
  ours by command line) logs `[powerd]` events and sends SIGUSR2 on
  goingToScreenSaver and SIGUSR1 (screensaver gone, redraw) on
  outOfScreenSaver (one `lipc-wait-event` per event: piped, `-m` buffered
  its output). There the button reaches powerd only through cvm, so the
  launcher pauses only awesome (`CPK_PAUSE_KINDLE_UI=wm`, chosen when no
  input device has KEY_POWER; `0` = pause nothing). goingToScreenSaver is
  turned into a power press (`pollKindleScreensaver`), so CrossPoint's own
  sleep screen shows; `powerdSleepUntilWake` then does not press powerd's
  button again. `redrawLast()` repaints only if the framebuffer no longer
  holds CrossPoint's last frame (each repaint is a full flash). Elsewhere
  CrossPoint sleeps the Kindle itself. A missed outOfScreenSaver (the
  watcher's per-event listener has gaps) is caught by
  `screensaverFlagStale()`: after 3 s with the flag up it asks powerd's
  `state` every second and clears the flag when powerd is active.
- Sleep/wake (`kindleSleepUntilWake` in HalGPIO.cpp): powerd stays Active
  while cvm is paused, so CrossPoint writes "mem" to /sys/power/state itself;
  soft sleep if refused. Queued power events are dropped before sleeping;
  power presses are ignored for 3 s after the wake restart (CPK_JUST_WOKE).
  The cover is the hall sensor sysfs file (`wario_hall0/hall_detect` on PW3,
  1 = closed), polled 2x/s; on a bare Oasis 3 the hall sensor's GPIO line
  (`src/KindleCoverGpio.h`: `/sys/class/gpio/gpio54/value`, 1 = closed,
  exported by CrossPoint if missing, never `direction` or unexport; polled
  2x/s; sleeps on open -> closed held `kCoverDebounceMs`, never from the
  start-up baseline, so a key wake with the cover closed stays awake;
  unreadable = open; `CPK_COVER_GPIO=<n>|off`, `CPK_COVER_GPIO_CLOSED`,
  environment only; `CPK_TEST_COVER_GPIO_PATH` for tests); otherwise (or
  `CPK_COVER_GPIO=off`, or the line unusable) an input device with SW_LID
  (Oasis 3 `hall_sensor_disp`; `kindle_input::openCover`, never grabbed).
  That one defaults to edge mode (`coverEvents`, `coverEdges()`): its state
  goes stale across a suspend, so every SW_LID event is a move (awake =
  sleep, asleep = wake), never its value or EVIOCGSW; 1 s debounce
  (`kCoverDebounceMs`) from the last counted event and from each wake
  (`coverWoke`); its fd stays open across the wake restart
  (`keepCoverForRestart`, `CPK_COVER_KEEP`) and its power press is held up
  to 5 s (`kCoverHoldMs`; the firmware ignores sleep for 2 s after setup),
  so a close right after a wake is not lost. After a suspend with no key and
  no event it re-suspends only if the cover started the sleep
  (`sleepFromCover`). `CPK_COVER_LEVEL=1`: the old level mode, read with
  EVIOCGSW every frame and in sleep (`CPK_COVER_INVERT=1` flips it). The
  start-up `[kindle] cover:` line names the mode. The log records every power-key event and the
  interrupts that changed across each suspend.
- Wi-Fi radio (`KindleNet.h setRadio`) is managed only when the launcher
  exports `CPK_WIFI_WAS_TURNED_OFF=1`. `WiFi.mode()` and `ESP.restart()` (a
  no-op restart on this port) drive it; `disconnect(wifioff)` does not (the
  firmware uses it to cancel joins).
- Front light: one light shared with the Kindle. The launcher passes
  powerd's flIntensity/flMaxIntensity (CPK_KINDLE_LIGHT, _MAX; numbers only);
  `KindleSettings.cpp` makes them CrossPoint's light at every launch and
  unsets CPK_KINDLE_LIGHT so the wake restart keeps in-app changes; the
  launcher does not restore the old level at exit. No light: when lipc
  exists and flMaxIntensity is not a positive number, the launcher exports
  CPK_KINDLE_NO_LIGHT=1 and `HalFrontlight::present()` is false (the 7th gen
  Basic has a backlight sysfs entry but no light).
- Saves (`src/HalStorage.cpp`): `writeFile` (settings and every
  `PersistableStore`) is atomic: a hidden temp file beside the target,
  every byte checked, fsync, close checked, rename, folder fsync; on failure
  the old file stays. `HalFile::write` loops over short writes and
  `close()` returns the real result. `ProgressFile.h` patch: no remove
  before the rename (POSIX rename replaces). Test: `kindle_storage_test`
  (a short write forced with RLIMIT_FSIZE).
- Web server (`src/WebServer.cpp`, from the simulator): multipart text
  fields are arguments on every route; the web page sends rename, mkdir and
  move as FormData. Multipart parts are offsets into the body (no copy).
  No reply carries `Access-Control-Allow-Origin` (the file list names
  books). Framework cross-site guard (`checkFrameworkHead`,
  `checkFrameworkWsHandshake` in `KindleServeRules.h`; the address is
  unknown there, all interfaces): a non-GET request and every WebSocket
  upgrade need Host = an IPv4 address, `crosspoint.local` or `localhost`
  (else 421, DNS rebinding) and an Origin, if sent, `http://` with the same
  host (else 403); `Sec-Fetch-Site: cross-site` 403. No Origin (curl,
  Calibre) passes. Tests: `kindle_serve_rules_test`,
  `kindle_serve_framework_test` (loopback).
- File transfer on a bare system (`src/KindleServe.h/.cpp`, rules in
  `src/KindleServeRules.h`): open only while File transfer or Calibre is
  on screen. Order: link up (the screen's Wi-Fi step), servers bind to the
  wlan0 address (not 0.0.0.0), then `$CPK_WIFI_CMD serve on [mdns]`
  (spawned, argv only; last line `ok`, else `error <reason>` shown on the
  screen, never logged), then Open. Close: `serve off` before any server
  stops, then the link is released; on leaving the screen
  (`kindleActivityExiting`), sleep, exit/restart/USB/boot stock
  (`simulator_main`), empty-battery power-off, link lost, Wi-Fi address
  changed, and 10 min with no request (`CPK_TEST_SERVE_IDLE_MS`, env only,
  1000..600000). `serve off` also runs once at start (a crashed run). Bare
  hardening, framework unchanged: route allowlist (file manager and fonts;
  everything else 404/405, no WebDAV: HEAD goes to the GET route, no OPTIONS 204, no ACAO), one path
  rule for every path argument and every name built from one (no dot
  segments, "..", FAT short aliases, trailing dot/space, `*.sh`, device
  files and Kindle folders at the top), Host = Wi-Fi address or
  `crosspoint.local` (421), non-GET with a foreign Origin or
  `Sec-Fetch-Site: cross-site` 403 (no Origin allowed), WebSocket the same,
  upload 100 MB / font 32 MB / other 1 MB by Content-Length before any body
  byte (413), no chunked (411), queue 4 and 100 MB buffered in total (503),
  WebSocket frame 1 MB, 10 s header deadline (408). softAP is refused and
  "Create hotspot" hidden on bare. Tests: `kindle_serve_test`,
  `kindle_serve_rules_test`, `kindle_serve_server_test` (loopback).
- mDNS: `KindleMdns.cpp` (behind `src/ESPmDNS.h`) answers A queries for
  `crosspoint.local` on UDP 5353 while the firmware has MDNS begun (file
  transfer, Calibre); the framework launcher opens 5353 in the firewall,
  on bare `serve on mdns` does. It logs the
  name only, never the address.
- Power log: `KindlePowerLog.cpp`; stock-reader baseline:
  `kual/crosspoint/bin/powerlog.sh`.

## Releases and licensing

- Fonts: one built in (Noto Sans). The zip's `fonts/` carries six OFL TTF
  families from google/fonts (pinned in `tools/setup.sh`, listed in
  `tools/package.sh`, each with its `OFL.txt`); the firmware loads TTF/OTF
  from `/mnt/us/fonts` because `BOARD_HAS_PSRAM` enables vector fonts.

- Source is MIT. The binary links FBInk (GPL-3.0-or-later), so it is GPLv3 as
  a whole. Its source offer is this repo at the tag plus the pinned upstream
  revisions in `THIRD_PARTY_NOTICES.md`; keep that table in step with
  `tools/setup.sh`. `tools/package.sh` puts all license texts in the zip.
- Release steps are in `docs/development.md` ("Releases"); version in `VERSION`,
  history in `CHANGELOG.md`. Device reports come through
  `.github/ISSUE_TEMPLATE/device-report.yml` (probe.txt + crosspoint.log).
  After each report or on-device test, update the README "Test status" table
  (one row per model) and `docs/models.md`.

## Other Kindles (Scribe)

`docs/models.md` has the facts per model and what changed for the Scribe
(1st gen, 1860x2480, MediaTek, firmware 5.19.4: tested, works; pen not used). The panel size comes from FBInk at startup
(`kindle_screen::panelSize`); `EInkDisplay::DISPLAY_*` are the largest
supported panel (Scribe), for storage only. The default zoom scales with
the panel width (125% on the PW3, 200% cap on the Scribe). Off-device: `CPK_FAKE_PANEL=WxH`
(portrait) with `CPK_FAKE_FB`. Input devices are chosen by capability
(`classifyDevice`); pen digitizers are grabbed so the Kindle's ink handler
cannot draw over CrossPoint. New models: run the probe (`crosspoint --probe`,
KUAL "Probe this Kindle", scriptlet "CrossPoint Probe" -> `probe.txt`) and add
paths to the search lists rather than per-model code where possible. FBInk
handles the MediaTek display controller, which is why it stays.
