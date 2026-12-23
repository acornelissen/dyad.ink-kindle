# Navigation rework and dyad.ink improvements: agreed plan

Decided 2026-12-21. Kept as a record: the plan below is as written, with
a status on each step.

## Status (2026-12-23)

Landed: steps A and 1 to 12, all on main, in these commits.

- A: `0ee649f` (bare File transfer and Calibre, with the guard), `3c5eec8`
  (framework cross-site guard), `574a047` (fetch time limit), `6a92ab2`
  (keep-awake holds), `03d10e4` (atomic saves), `fe0383c` (busy loop),
  `ef6baf1` (chapter-edge turns).
- 1: `62ed179`. 2: `a865fb6`. 3: `2bd79b1`. 4: `f658efc`. 5: `be3ede9`.
- 6: `ede3884` (groups), `eab28bf` (Back to previous place), `60086f2`
  (Search). 7: `8aaaf77`. 8: `3cafdd5`, `4287b0e` (help lines).
- 9: `de798aa`. 10: `0ad832f`. 11: `daa5cf9`.
- 12: `e0907ee` (part 1), `859d0f2` (part 2).

Changed from the plan:

- Archivo is dyad.ink's compiled faces at first, then port-generated faces
  (`tools/make_dyadell_faces.py`), not a vector TTF.
- Dyadell's Home (dyad.ink's Open book home, "Bookplate" layout, with the
  pet and a daily goal) was later taken after all: `19d82a1`, `013a18e`.
  The plan listed it as not taken. Later rounds also moved the touch
  target to 9 mm in every theme (`05a8a6a`) and added a flash on release
  (`32ade38`); see `dyadell-touch-audit.md`.
- No touch page-turn long press (step 8). Sleep screen: dyad.ink's other
  layouts (Last line, Literary clock, Word, colophon, finish forecast) not
  ported (step 11). One note per footnote sheet (step 9).
- The firmware pin moved from `d227038` to release 2.1.0 (`85ec21d`).

Still open:

- On-device checks listed under "Not yet verified" (not re-run since).
- Upstream reports and the "Send upstream from dyad.ink" list: not sent.
- "At the next upstream release": no `KindleCacheMigration.cpp` exists in
  the tree. Whether 2.1.0 needed the cache rename (#4766) was not checked
  for this note.
- The chapter-edge page turns upstream report.

Sources: a read-only audit of every menu in both modes (64 findings) and a
diff of dyad.ink (`../dyadink-firmware`, revision `04994b31`) against the
firmware pin `d227038`. Findings come from reading code; nothing was built
or run on a device.

## Rules

1. One function, one place, one name, in both modes. A capability gate
   hides a row and never moves it.
2. Home holds destinations, Settings holds preferences, Power holds the
   commands that leave or restart.
3. Back goes up one level and does nothing on Home. Two-finger tap is
   always Home.
4. Anything that leaves the app, deletes data or opens access confirms, and
   the confirm button repeats the verb.
5. Security gates, exit statuses 10 to 13 and the `downBeforeLeaving` /
   `offBeforeLeaving` paths do not change; only the screen that triggers
   them does.

## Decisions

| Topic | Decision |
|---|---|
| Leave and restart actions | A "Power" row, last on Home, in both modes |
| Ways to get books | A "Get books" hub; Home is five fixed rows |
| USB transfer | A row inside Get books |
| Label case | Sentence case everywhere, through an English overrides file |
| Return to Amazon's software | "Exit to Kindle" in both modes; a subtitle says which happens |
| Reader menu | "Go home" is the first row; the rest sits under headings |
| Two-finger tap | Locked to Home; only double tap stays configurable |
| Sleep | A "Sleep" row on Power |
| Cover Grid theme | Removed from UI theme (no Get books or Power tab there) |
| Hyphenation | On by default for new settings files |
| Web server | Cross-site guard on every state-changing request |
| dyad.ink mechanism | Thin `SOURCE_PATCHES` hooks, logic in `src/Kindle*`, pure dyad.ink headers copied unchanged with tests and revision noted, generic multi-file changes sent upstream |
| dyad.ink features in scope | Search, back after a jump, menu headings, footnote popup, time left, chapter edge mark, sleep screen layouts |
| Dyadell theme | Full look (metrics, breadcrumb header, lists with group labels, popups, calm message pages, catalog header); rows raised to a touch size (about 7 mm); Archivo as a vector TTF; the default for new settings files |

Defaults taken without a separate question (change them if wrong):
Maintenance access sits in Connectivity; the framework has no Wi-Fi row;
the sleep layouts are values of Display > Sleep screen (decided in step 11; no separate setting); the six
Settings sections keep upstream's names and order.

## Target tree

Labels are sentence case.

### Home (all themes, both modes)

| # | Row | Shows when |
|---|---|---|
| - | Recent cover tile(s) | a recent book exists |
| 1 | Library | always |
| 2 | Browse files | always |
| 3 | Get books | always |
| 4 | Settings | always |
| 5 | Power | always |

The left Back strip is off on Home; the cover tile is the resume target.

### Get books (new port screen, each row has a subtitle)

| Row | Shows when |
|---|---|
| Catalogues (OPDS) | outgoing network allowed; with no server saved it opens "Add server" |
| Plugins | Plugin system on |
| Wi-Fi transfer | framework, servers allowed |
| Calibre | framework, servers allowed |
| USB transfer | bare and `CPK_USB_TRANSFER=1`; confirms as today |
| (empty state) | bare with no network and no USB variable |

"Create hotspot" is hidden. "Join a network" becomes "Wi-Fi transfer" and
opens the web server directly.

### Power (new port screen, every row but Sleep confirms)

| Row | Shows when |
|---|---|
| Sleep | always; framework models go through powerd |
| Restart CrossPoint | bare |
| Restart Kindle | bare and `CPK_KINDLE_RESTART=1` |
| Exit to Kindle | framework: today's Exit. Bare: today's Boot stock Kindle |

### Settings (six sections, no seventh row)

- System: Language, Keyboard layouts, Clock, About. Restart, Restart
  Kindle, Maintenance and both update rows leave. "Sync clock now" hidden.
- Display: as today, under headings (Light, Sleep, Pages, Appearance).
  Sleep screen gains Book info, Highlight and Rotate. Cover Grid leaves UI theme.
- Reader: as today, minus Clear reading cache. Manage fonts hidden when the
  network is off.
- Controls: "Two-finger tap" (was Home button gestures), Power button
  (hidden where powerd owns sleep), "Page buttons" (was Side buttons, only
  with page keys), Taps and gestures (gains Page turn long press where
  there are no keys). Haptic and tilt rows hidden.
- Library: gains Show hidden files, Show file extensions, Clear reading
  cache.
- Connectivity: Wi-Fi first (bare with a trusted `CPK_WIFI_CMD`), Sync,
  OPDS servers (both hidden when the network is off), Plugins, Maintenance
  access last (bare with a trusted `CPK_MAINT_CMD`; turning it on confirms).

### Reader menu (list style and the toolbar's More panel)

Go home first, then headed groups:

- Go to: Select chapter, Search, Back to previous place, Bookmarks, Links
  and footnotes, Go to %
- This page: Toggle bookmark, Create clipping, View clippings, Look up
- Display: Text settings, Night mode, Frontlight, Reading orientation,
  Auto turn
- More: Sync progress, Take screenshot, Show page as QR, Delete book cache
  (confirms)

An unknown row from a new upstream release falls into the last group.

### Global

- Back strip off on Home and on the reading page only; screens stacked over
  a book get it back (`isForegroundReader()`).
- The light panel does not open on a Kindle with no light.
- Rows that open a screen end in "›".

## Steps

Each step ships alone and updates README and CLAUDE.md for what it moves.

| # | Step | Size | Notes |
|---|---|---|---|
| A | Security and data safety | S each | Port files only; see below. First. |
| 1 | Back strip off on Home; confirm Maintenance access; hide haptics and tilt; lock two-finger tap | S | Done. The lock needed patches (`MappedInputManager.cpp`, `HomeButtonSettingsActivity`) |
| 2 | English overrides file and build check | S | Done: `i18n/english-overrides.yaml`, `tools/i18n_overrides.py`; fails on an unknown key or a changed printf specifier |
| 3 | Power screen, Home "Power" row, Maintenance submenu dissolved, Sleep row | M | Done. `src/KindlePowerActivity`, Lucide power icon (`BaseTheme.h` enum patch). Sleep takes the power-button sleep path (`kindleTakeSleepRequest` in the main loop); still needs a device test on powerd-owned models. Maintenance stays in System (access row only, shown only with a trusted helper) until step 4. USB transfer stays above Power until step 5. `build.py` now refuses a file listed twice in SOURCE_PATCHES |
| 4 | Wi-Fi and Maintenance access into Connectivity; hide dead rows by capability | M | Done: `src/KindleSettingsRows.h` (tested) behind `addAction` and `isHiddenOnDevice()`; both `SettingsListActivity` patches gone. Hidden: firmware Wi-Fi networks (bare, offline), Sync, OPDS, Manage fonts (offline), update rows (always), power button settings (powerd owns sleep). The Maintenance access screen keeps one row, "Allow maintenance logins", for its state and address. Side buttons (step 8) and Sync clock now (inside Clock) not touched |
| 5 | Get books hub; five fixed Home rows from one tested table; Cover Grid removed | L | Done. `src/KindleGetBooks.h` (Home rows and hub rules, tested), `src/KindleGetBooksActivity.*`; Wi-Fi transfer and Calibre open their mode directly; leaving them goes Home, not back to Get books (they replace the screen stack, as upstream's File transfer does) |
| 6 | Reader menu: Go home first, headings, Search, Back row, Delete book cache confirm | L | Done in three parts. Part 1 done: groups (`src/KindleReaderMenu.h`, tested), headings, "›", Delete book cache confirm; the toolbar More panel takes the order but not headings or "›". Part 2 done: Back to previous place (dyad.ink `JumpBack.h` copied unchanged to `src/dyadink/`, its test through `tests/gtest/gtest.h`). Part 3 done: Search (`src/KindleBookSearchActivity.cpp`, adapted from dyad.ink `BookSearchActivity`; `BookSearch.h`, `PhraseMatcher`, `VisibleTextScanner` copied unchanged, tests in `tests/dyadink/run.sh`) |
| 7 | Back strip on screens over the reader | S | Done, needs an on-device check. `kindleSetActivity` gets `isForegroundReader()` (ActivityManager patch). qemu: a left-edge tap in the reader menu closes it (it used to pick the row); on the page it still turns back. Needs an on-device check |
| 8 | Settings headings, refile, Controls cleanup, chevrons, path trail, help lines | M | Done, changed (no long-press row). Part 1 done: refile (Library gains Show hidden files, Show file extensions, Clear reading cache), Display headings (`kindle_rows::displayGroup`, tested), Page buttons only with page keys (`kindle_input::hasPageKeys()`), "›" on action rows, no Sync clock now. Part 2 done (2026-12-22): help lines under every Settings row (`src/KindleSettingHelp.cpp`). Decided: no touch page-turn long press (a long press on the page selects text); the page keys' long-press row stays inside Page buttons, hidden without keys. The path trail is step 12's breadcrumb; the sleep content is step 11's Sleep screen values |
| 9 | Footnote popup | L | Done: sheet over the page with "Go to note" and "Close" (`src/KindleReaderNote.cpp`); dyad.ink `NoteText` copied unchanged, its 27 tests in `tests/dyadink/run.sh`; hostile-chapter test `tests/kindle_note_test.cpp` (decoys, unclosed quotes, deep nesting, endless notes, past 2 MB: buffer and text stay bounded). Only one note per sheet; dyad.ink's next/previous between notes on a page not ported |
| 10 | Time left in chapter and chapter edge mark | M | Done: time left after the chapter page count once the pace is known (no setting); edge mark a Customise status bar row, off by default; both in `/.crosspoint/kindle-reader.txt` (`src/KindleReaderExtras.*`) |
| 11 | Sleep screen layouts: book info, highlight, if-found footer, jacket, rotation | M | Done, changed (fewer layouts than dyad.ink). Three Sleep screen values (Book info, Highlight, Rotate: cover, Book info, highlight in turn), If found footer on every fresh sleep screen, jacket for a book with no cover (`src/KindleSleepScreen.*`, rules tested). Port-owned English keys now possible (`i18n/english-additions.yaml`). Not ported: dyad.ink's Last line, Literary clock, Word, colophon and finish forecast layouts |
| 12 | Dyadell theme | L | Done, changed (compiled faces, not a TTF; Home added later). Part 1 done: theme class (`src/KindleDyadellTheme.*`), value 4 in Cover Grid's place and the default for new settings files, mm sizes and crisp rules, breadcrumb header (the crumb is the Back tap target), Bar focus (SDK patch), Home rows, popups with a hard shadow. Left (part 2): Archivo font, calm message pages, catalogue header, the option popup's breadcrumb overlay, per-screen consistency (dyad.ink 776ab55d). Part 2 done (2026-12-22): Archivo (dyad.ink's compiled faces, not a TTF: the UI is drawn at logical size and scaled, so a TTF draws no sharper), tracked capitals, full stops with name titles exempt, message pages, catalogue header, black option-popup focus, underlined tabs, path footer. Not taken: dyad.ink's full-screen option lists (they would break touch in the popup), Library's header (keeps its Refresh and Search buttons) |

### Step 12: Dyadell theme

Status: done, changed (see the status block above). The bullets below are
the plan as written.

Source: dyad.ink `src/components/themes/dyadell/` (225 lines over
`LyraTheme`), its commits `839c8e77` to `d77688e9`, `7748a9ba` (message
pages), `src/dyadink/Breadcrumbs.h`.

- **Theme class** as a new file in the mirror (`src/KindleDyadellTheme.*`,
  added to the build like other port files), with the `#if
  FREEINK_DEVICE_DYADINK` guards removed and panel-B and side-tab
  assumptions (48/28 px margins, the 32 px hint tab in `headerHeight`)
  re-measured for one panel.
- **Metrics**: Lyra's, with square corners, bar focus, inline battery.
  `listRowHeight` raised to about 7 mm at the default zoom (not 44 px).
  The pin lacks `headerBatteryInline`, `listLabelBody` and
  `listHeaderLabel`: add them in the `BaseTheme.h` patch or draw those parts
  in the theme's own overrides; prefer the overrides.
- **Registration**: `UI_THEME` enum value (`CrossPointSettings.h`, already
  patched), a case in `UITheme.cpp`, the option in `homeThemeValues()`
  (`SettingsList.cpp`), and its name added to `english.yaml` by the
  overrides step (`gen_i18n.py` runs on the mirror). Default `uiTheme` for
  new settings files.
- **Breadcrumbs**: fed from the port's `ActivityManager` hooks plus pop and
  reset (about 3 more edits). Must be in step with the Back strip rule.
- **Calm message pages**: broken book, lost page. Keep each body to one or
  two short sentences; skip the "no card" page.
- **Font**: Archivo variable TTF from google/fonts (OFL), pinned in
  `tools/setup.sh`, listed in `THIRD_PARTY_NOTICES.md`, with `OFL.txt` in
  the zip; loaded through the vector font path.
- **Not taken**: key hints (never drawn on touch), the Open book home
  (needs dyad.ink's reading records), panel-B context.
- **Check**: PGM frames of Home, Settings, a list with group labels, a
  popup and a message page at PW3 and Scribe sizes; taps land on the right
  row at the new height.

#### Optimised for the Kindle panel

dyad.ink's values were measured on a 4.26" ~220 ppi SSD1677 with four greys,
side tabs and a hinge. The Kindle differs in three ways that set the rules:
300 ppi panels driven through FBInk with 16 greys (GL16 for fast updates,
GC16 for clean greys); the firmware draws into a smaller buffer that
`KindleScreen` scales up bilinearly (125% on the PW3, so about 240 logical
ppi; 200% on the Scribe); and touch.

- **Size in millimetres, not pixels.** A helper in `KindleGeometry.h`
  (`mmToLogical(mm)`, from the zoom and 300 ppi) sets row height (7 mm),
  margins and header height per model. 44 logical px is 4.7 mm on the PW3
  but 7.4 mm on the Scribe; one rule in mm gives the same feel on both.
- **Symmetric margins.** No hinge and no side tabs: drop `OUTER` 48 /
  `INNER` 28 and the 32 px hint tab folded into `headerHeight`; one margin
  of about 4.5 mm on both sides, so the auto flip needs nothing.
- **Land on whole panel pixels.** At 125% a 1 px rule becomes a soft 1-2
  px grey line and edges get fringes. Choose rule widths, bar widths and
  edge positions that map to whole panel pixels (multiples of 4 logical px
  on the PW3, any value at 200%), and judge them in the PGM frames.
- **Real greys where they stay still.** The popup shadow and rules use the
  renderer's light and dark grey instead of dyad.ink's dither. Anything that
  changes on a tap (focus bar, selection, toggles) stays pure black and
  white, so the changed-rectangle refresh on GL16 leaves no ghost.
- **Weights for the upscale.** Bilinear scaling greys thin strokes: avoid
  Archivo Light at small sizes; the 32 px sentence title stays Light only if
  the frames show it holds at 125%, otherwise Regular.
- **Type sizes in points.** Body and label sizes set for reading distance on
  a 6" and a 10.2" panel, not copied from dyad.ink's pixel sizes.
- **Refresh.** A focus move dirties two rows only; a screen change repaints
  the header. No full flash added by the theme.

Bigger than the theme: all UI and reader text is rasterised at the logical
size and then upscaled bilinearly, so it is softer than the panel allows.
Rendering at native resolution (zoom 100 with metrics and fonts scaled)
would sharpen everything, but many firmware screens hard-code pixel sizes.
Tracked as a separate spike; Dyadell does not depend on it.

### Step A: security and data safety

Status: all six items done.

| Item | Where | Fix |
|---|---|---|
| Cross-site guard | `src/WebServer.cpp` (`Access-Control-Allow-Origin: *`, no login) | Done. Bare: the rules of `0ee649f`. Framework: `checkFrameworkHead`/`checkFrameworkWsHandshake` (`KindleServeRules.h`): Host must be an IPv4 address, `crosspoint.local` or `localhost` (421), Origin if sent the same host (403); no Origin still works. `Access-Control-Allow-Origin` dropped in both modes |
| Overall fetch time limit | `src/SimHttpFetch.h` | Done: `--max-time` 900 s on every fetch (64 MB at about 75 KB/s), the Sync-on-sleep deadline (20 s) shortens it; exit 28 mapped for the log and the catalogue's error screen |
| Waiting screens hold the device awake | `main.cpp` idle check, File transfer, Calibre | Done: `src/KindleAwakeHold.h` (tested); a hold (also Wi-Fi selection and the keyboard) counts only while a touch, key or server request came within 10 min, then the auto-sleep timer runs; each upload chunk and WebSocket frame is a request |
| Torn saves | `src/HalStorage.cpp` | Done: `writeFile` temp, checked write, fsync, checked close, rename, folder fsync; `HalFile::write` loops, `close()` returns the real result; `ProgressFile.h` patch drops the remove before the rename. `tests/kindle_storage_test.cpp` |
| Busy loop on waiting screens | `main.cpp`, `src/HalGPIO.cpp` | Done: `kindleBusyWait()` waits up to 5 ms in `poll()` on the input devices; the reader keeps `yield()`. qemu, Clear cache screen: 334 loops/s before, 111 after |
| Chapter-edge page turns | `EpubReaderActivity.cpp` | Done: two patches through dyad.ink `PageTurn.h` (copied unchanged to `src/dyadink/util/`, its test in `tests/dyadink/`). Neither case can be made in qemu on this pin (the parser always emits a page; a partial cache needs heap pressure); normal turns checked unchanged. Upstream report still to send |

## At the next upstream release

Status: the firmware is on 2.1.0 now; these items are open unless noted in
the status block at the top.

- Upstream #4766 renames every book cache. Ship a one-time rename
  (`src/KindleCacheMigration.cpp`, modelled on dyad.ink's
  `CacheMigration.cpp`) in the same port release, or every reader loses
  reading positions. Check the mtime the port's `HalFile` reports is stable.
- #4774 and #4768 add HAL methods (`HalDisplay`, `HalClock`): implement
  them, do not stub.
- #4751 writes server-chosen file names: review the sanitising against
  Kindle storage (no names that land in `extensions/` or `documents/*.sh`).
- Arriving with it: page-turn queue, Go to % keypad, typography fixes, OPDS
  truncated-feed notice, KOReader sync fixes, cover-grid repaint fixes.

## Send upstream from dyad.ink

Status: open, nothing sent.

Dated closing bookmarks, vocabulary sentence, real-page text preview,
cover-cache integrity, build-ahead, glyph-cache lifetime, web file manager
batch move and filter, recursive delete, transfer results, sleep-sync
order, printf check in `gen_i18n.py`.

## Left out

- The left strip covering a tenth of each row on screens other than Home.
- Long-press discoverability (button hints never draw on touch).
- A font-size stepper in the reader's text panel.
- Port strings through i18n (English only for now).
- Anything that needs a second panel, the cover LCD, timed wakes or
  buttons: two-page spread, literary clock, cover pet, word notes,
  companion panel, the Dyadell theme.

## Not yet verified

Status: open.

- Removing `FREEINK_CAP_HAPTIC` still compiles.
- The sleep request path from a row on powerd-owned models.
- U+203A is present in every theme's UI font.
- fsync cost on the Kindle's FAT user store.
