# Spike: drawing at the panel's own resolution (cpk-cum.20)

2026-12-22. Question: the firmware draws at a logical size and
`KindleScreen` scales the frame up bilinearly (125% on the Paperwhite 3,
200% on the Scribe). How much softer does that make text, and what would it
take to draw at zoom 100 (one logical pixel per panel pixel)?

## Measured (qemu, PW3 panel 1072x1448, `CPK_ZOOM`)

Share of inked pixels that are grey (neither black nor white), last frame:

| Screen | Zoom 125 (default) | Zoom 100 |
|---|---|---|
| Book page, Noto Sans 14 pt at 125% vs 18 pt at 100% (same printed size) | 72% | 21% |
| Book page, 14 pt at both | 72% | 28% |
| Display settings (1-bit UI fonts) | 62% | 0% |

The greys left at zoom 100 are the reader font's own anti-aliasing. At 125%
every glyph edge is a 1-2 px grey ramp, and stems that are 2 px wide in the
font land on 2.5 panel pixels. Side by side at 1:1, 18 pt at zoom 100 has
solid black stems and clean counters; 14 pt at 125% is visibly fuzzy. On
the Scribe (200%) each logical pixel is 2x2 panel pixels, so edges stay
hard but text is drawn at 150 ppi on a 300 ppi panel: blocky rather than
soft.

## What zoom 100 does today

- Book text: works now. Text is 80% of its size at 125%; one font size up
  (14 -> 18 pt, built-in sizes are 12/14/16/18) gives the same printed
  size at full sharpness. Pages hold about 30% more words at the same font
  size, so the reader's layout cache is per zoom (already keyed by the
  viewport).
- Dyadell's chrome sizes in millimetres (`kindle_geometry::mmToLogical`),
  so header, rows and the focus bar keep their printed size.
- Everything else shrinks to 80% on the PW3 and 50% on the Scribe:
  - UI fonts are fixed bitmaps rasterised at 150 dpi (`FONT_RASTER_DPI`,
    `lib/EpdFont/EpdFontData.h`): Ubuntu 8/10/12, Noto Sans 12-18, and
    the Archivo faces.
  - Icons are fixed 1-bit bitmaps (24 and 32 px, the logo 120 px).
    `drawIcon` does not scale them.
  - `ThemeMetrics` holds about 90 fixed pixel values. Lyra, Base and
    RoundedRaff, and their Home menus, use literals (32 px icons, 80/78 px
    buttons, 345 px offsets).
  - Firmware screens draw with literal offsets: the reader toolbar
    (`ReaderToolbarUi.cpp`), the keyboard (42 px keys), Wi-Fi and File
    transfer (198 px QR code, `+80`/`+100` text), the sleep screen logo.
- There is no UI scale setting (`UIScale.h`: removed upstream), so no
  single factor reaches all of these.
- The frame is 1.58x the pixels (1072x1448 against 853x1152): more to draw
  and compare per refresh. The Kindle has the memory for it.

## Options

1. **Reader-only native, UI stays scaled.** The zoom is one framebuffer
   geometry for the whole process. Switching it per screen means a second
   geometry while a book is open: screen size, touch mapping and the
   status bar all change on every reader entry and exit. Large and fragile.
2. **Zoom 100 with Dyadell scaled to fit (PW3 first).**
   - UI fonts: Archivo through the existing vector (TTF) path at
     panel-sized point sizes, or compiled faces generated at 1.25x by
     dyad.ink's converter. Dyadell already uses Archivo; Lyra and the
     others keep 150 dpi bitmaps and are 80% under zoom 100.
   - Icons: regenerate at 30/40 px (the SDK's `gen_icons.py --sizes`).
   - Reader: default font size one step up.
   - Patch the worst literal screens (keyboard, toolbar, Wi-Fi and File
     transfer QR) by scaling their constants.
   - The Scribe needs 2x everything; it would follow the PW3, with its own
     sizes.
3. **Leave it.** Make 18 pt at zoom 100 a documented option for readers
   who want sharp text and accept small menus (`CPK_ZOOM=100` in
   crosspoint.conf works today).

## Recommendation

Option 3 now, option 2 later as its own epic if sharper text matters on
the device:
- The visible gain is in book text, and it is available today through
  `CPK_ZOOM=100` and a larger font size.
- Doing the UI properly touches fonts, icons and about a dozen firmware
  screens; Scribe support doubles it.
- Check on a device first: e-ink waveforms soften edges, so the measured
  difference may be smaller on the glass than in the frames.
