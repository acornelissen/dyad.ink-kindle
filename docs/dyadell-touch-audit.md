# Dyadell touch audit: target sizes and conflicts

2026-12-22. Hit areas from the code as compiled (patched mirror, Dyadell
theme), checked against qemu frames at PW3 size. Logical px to mm: x 0.106
on the PW3 (125%), 0.123 on the Oasis 3 (145%), 0.169 on the Scribe (200%).
Benchmark: 7 mm, the size Dyadell already gives list rows (Apple's 44 pt is
about 7 mm, Material's 48 dp 7.6 mm). Gaps between targets are dead: a tap
there does nothing (`findTouch` needs exact containment).

## Under 7 mm

Height of the hit area (the smaller dimension) in mm, PW3 / Oasis 3 / Scribe:

| Target | Logical px | mm | Where |
|---|---|---|---|
| Reader toolbar: scrub track (knob drawn 16 px) | 36 | **3.8 / 4.4** / 6.1 | `ReaderToolbarUi.cpp:28-33` |
| Reader toolbar: chapter ‹ › (drawn 36) | 44 | **4.7 / 5.4** / 7.4 | `minTouchSize` |
| Tabs (Library, Text settings) | 47 | **5.0 / 5.8** / 8.0 | `UiTabListActivity.cpp:16` |
| OPDS page buttons | 47 | **5.0 / 5.8** / 8.0 | `OpdsBookBrowserActivity.cpp:225` |
| Header buttons: Back, Search, Rebuild (Library, catalogues) | 48 | **5.1 / 5.9** / 8.1 | `headerButtonSize` |
| Option popups and confirmations (rows) | 53 / 51 | **5.6 / 6.3** / 8.6 | `OptionPopup.h:236` |
| Slider dialog −/+ and slider (Interval, Go to %) | 53-56 | **5.6 / 6.3** / 8.6 | `UiSliderDialog.h:87` |
| Footnote popup: Go to note, Close | 54 / 50 | **5.7 / 6.1** / 8.5 | `src/KindleReaderNote.cpp:116` |
| Light panel: −, +, toggle, slider, quick tiles | 56 | **5.9 / 6.9** / 9.5 | `FrontlightPanelActivity.cpp`, `slider-row.h` |
| Keyboard keys (height; width 78-86) | 56 | **5.9 / 6.9** / 9.5 | `keyboardKeyHeight` |
| Home menu rows | 64 | **6.8** / 7.9 / 10.8 | `menuRowHeight` |
| Links in the book (line height + 12, at least 28 wide) | ~40-50 | ~**4-5** | `EpubReaderUtils.h:49` |

At or over 7 mm on every panel: list rows (66 / 57 / 56 px; the floor of
56 px wins on the Scribe), Settings sections, the reader menu and Contents
rows, the Go to % keypad (66 / 62), Details and Cancel buttons, the
breadcrumb Back (9 mm plus 12 px padding), the recent-book tile, the toolbar
tool row (80) and the reader's page zones.

## Conflicts

- **The left Back strip** (x < 10%, `HalGPIO.cpp:756`) wins over whatever
  is under it, on every screen but Home, the page and keyboards:
  - the light panel's "−" (x 16-72) lies entirely inside it, so it goes Back;
  - the footnote popup's "Go to note" loses its left ~49 px;
  - the OPDS "previous page" slot is partly inside it;
  - in the dictionary it overlaps the previous-page zone.
- **The top strip** (middle third, y < 96) opens the light panel on every
  screen, Home included: a tap on a header's middle opens it.
- **Dead gaps** of 6-8 px between rows, keys, tabs and popup options: a
  finger landing between two targets does nothing, which reads as a missed
  tap on e-ink, where nothing visibly reacts.
- **Small visible affordances** even where the hit area is fine: the
  toolbar knob (16 px), the scrub track (2 px line), Library's header icons.

## The cause

Dyadell raises only `listMinRowHeight` (to 7 mm). Everything else keeps the
X4's touch sizes in pixels: FreeInkUI's `minTouchSize` 44 (also the device
context's), the list floor 56, keyboard `minTouchSize` 28, option dialog
buttons 44, Lyra's metrics copied by Dyadell (`menuRowHeight` 64,
`tabBarHeight` 48, `keyboardKeyHeight` 56, `headerButtonSize` 48), and a
few constants in screens (tabs 50, toolbar 36, pagination 48).

## Options

1. **Tokens and metrics in mm (Dyadell).** Set `minTouchSize` (theme and
   device context), the option dialog button height, `headerButtonSize`,
   `tabBarHeight`, `menuRowHeight` and `keyboardKeyHeight` from
   `mmToLogical`, so they follow the panel. Fixes most rows of the table in
   one place.
2. **Patch the constants:** tabs, toolbar scrub track and chapter buttons,
   OPDS pagination, the footnote popup buttons; draw the scrub knob larger.
3. **Fix the Back strip conflicts:** leave the strip off on the light panel
   and the footnote popup (they have their own close), and keep OPDS
   pagination and the dictionary page zone clear of it.
4. **Absorb dead gaps:** a tap in a gap goes to the nearest target within
   the gap (SDK `findTouch`), so no tap between rows is lost.
5. **Links:** a larger slop (about 2 mm) around links.
