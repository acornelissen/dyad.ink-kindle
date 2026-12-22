# Dyadell type audit: size, readability, legibility

2026-12-22. Measured from the Archivo faces themselves
(`dyadink/lib/EpdFont/builtinFonts/archivo_*.h`, 1-bit, sizes in points at
the converter's 150 dpi) and from a qemu frame of Settings > Display on the
PW3 panel. Physical size = logical pixels x zoom / 300 ppi. Angles assume a
35 cm reading distance. Benchmark: ISO 9241's screen guidance, a capital
height of at least 16 arcminutes, 20-22 preferred.

## Sizes on each panel

Capital height (mm / arcmin) and stroke width in panel pixels:

| Role (face) | Cap px | PW3 125% | Oasis 3 145% | Scribe 200% |
|---|---|---|---|---|
| Breadcrumb, group labels (7 label, tracked caps) | 10 | 1.06 / **10.4'**, 2.5 px | 1.23 / **12.1'**, 2.9 px | 1.69 / 16.6' |
| Battery %, reader status bar (8) | 12 | 1.27 / **12.5'** | 1.47 / **14.5'** | 2.03 / 20.0' |
| Help line, row value (10) | 15 | 1.59 / **15.6'** | 1.84 / 18.1' | 2.54 / 24.9' |
| Row label (11) | 16 | 1.69 / 16.6' | 1.96 / 19.3' | 2.71 / 26.6' |
| Screen title (15 light) | 22 | 2.33 / 22.9' | 2.70 / 26.5' | 3.73 / 36.6' |
| For comparison: Lyra row (Ubuntu 12) | 18 | 1.91 / 18.7' | 2.21 / 21.7' | 3.05 / 29.9' |

dyad.ink was drawn for the Xteink X4, about 217 ppi at 1:1, so 0.117 mm a
pixel. Relative to that, the PW3 at 125% shows Dyadell at 90%, the Oasis 3
at 105% and the Scribe at 145%.

## Findings

1. **The PW3 is under size.** Row labels just reach the 16' minimum; help
   lines and values fall just under it. Group labels and the breadcrumb (10.4')
   and the status bar (12.5') are well under. Dyadell's row labels are 11%
   smaller than Lyra's (cap 16 px against 18). The fonts are fixed pixel
   sizes, so they do not follow the millimetre sizing used for rows and
   rules. On the Oasis 3, only the caps labels and the status bar are under;
   on the Scribe, everything passes.
2. **Spurs on round letters.** The 1-bit conversion keeps a 2 px overshoot
   above and below round letters: in the label face "S" reads as "$" and
   "G" gets a notch (bitmap dump: `....##....` rows on S, G, e, o). The
   upscale then spreads each spur into a grey blob. Most visible in the
   tracked capitals; present in every Archivo size.
3. **Help lines are as heavy as labels.** All regular sizes have the same
   3 px stem, so the 10 pt help line is as dark as the 11 pt label above it
   (measured ink density 0.348 against 0.341, and 0.315 against 0.307). The
   only cue is a 1 px difference in capital height, so the eye does not
   separate the setting from its explanation at a glance.
4. **The Back chevron is tiny.** The breadcrumb's "‹" is a 5x7 px glyph
   (0.5 x 0.7 mm on the PW3), yet it is the only sign that the crumb is a
   Back button.
5. **Bold barely differs.** Bold and medium add at most 1 px to a stem
   (10 bold: H stem 3 = regular). Dyadell marks focus with the bar, not bold,
   so this matters only where bold is the emphasis (Home's book title).
6. **What is fine:** pure black on white everywhere; the light title face
   keeps a 3 px stem, as heavy as the regular face; the tracked capitals have
   enough letter spacing; help lines fit one line on both panels.

## Options

- **A. Per-panel faces.** Choose Archivo sizes from the panel so that
  physical sizes match the X4 design, or better: on the PW3 one step up
  (label 8, small 9, help 11, row 12, title 16). Faces cost 15-37 KB each.
  The fixes stay in Dyadell; other themes are unchanged. Needs Archivo's
  TTF and dyad.ink's converter command (each face header records it).
- **B. Default PW3 zoom 136%** (X4 physical size). Everything grows by 9%,
  every theme too, and fewer rows fit. A one-line change, but it does not fix
  2 or 3.
- **C. Regenerate the 1-bit faces without the spurs** (the converter's
  black threshold, or hinting, so a curve's overshoot does not leave a
  2 px stub). 2-bit faces would not help: menus draw only the
  black-and-white plane (`renderCharImpl`, `GfxRenderer.cpp`), so the greys
  would be thresholded away. These would be port-owned faces, since
  dyad.ink's copies stay unchanged; with A they are generated anyway.
- **D. Hierarchy:** row labels in medium (weight, not just size), or help
  lines one step smaller once A has raised the sizes.
- **E. The chevron:** draw "‹" from the 11 or 15 face, or as a 2-stroke
  chevron the height of the capitals.

Recommended: A + C + D + E for Dyadell, leaving the zoom (B) as it is.
