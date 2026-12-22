#!/usr/bin/env python3
"""Generate Dyadell's Archivo UI faces into src/fonts/ (docs/dyadell-type-audit.md).

Two sets: the standard sizes (at least dyad.ink's) for panels drawn at least as large
as the Xteink X4 (zoom >= 138% on a 300 ppi panel) and one step up for the
rest (the PW3 at 125%), chosen at start-up by src/KindleDyadellFonts.cpp.
The faces come from the firmware's own fontconvert.py, whose 1-bit cutoff
leaves no 2 px overshoot spurs on round letters as dyad.ink's copies have.
No --force-autohint: it narrows the glyphs but keeps their advances, so
tracked capitals come out unevenly spaced.

Archivo is one variable font (wdth, wght, OFL); each face is a static
instance at normal width. Text faces keep the stock UI faces' fallbacks
(Noto Sans, Hebrew, Arabic) so non-Latin UI text still draws.

  mise run dyadell-faces -- --firmware ../crosspoint-reader \
      --archivo '<path>/Archivo[wdth,wght].ttf'
"""
import argparse
import hashlib
import re
import subprocess
import sys
import tempfile
from pathlib import Path

from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

REPO = Path(__file__).resolve().parent.parent
OUT = REPO / "src" / "fonts"
# Archivo[wdth,wght].ttf as used for v0.4 (google/fonts ofl/archivo, the
# copy dyad.ink keeps in lib/EpdFont/builtinFonts/source/Archivo).
ARCHIVO_SHA256 = "0e094a7d3c7c4c25cf1310c4b30014f1dae9332220b1c2c88f4fa996f0b05053"
FALLBACK = {300: "Regular", 500: "SemiBold", 600: "SemiBold", 700: "Bold"}

# name, points (at the converter's 150 dpi), weight, title face (Latin only).
# Sizes are picked by the capital height they give (measured from the
# faces, docs/dyadell-type-audit.md); weights are a step heavier than
# dyad.ink's so stems stay 2-3 px through this converter's cutoff, as the
# stock UI faces do with Ubuntu SemiBold. Row labels (600) outweigh help
# lines (500).
FACES = [
    # standard: capitals at least dyad.ink's (label 10, small 12, help 15, row 16, title 22 px)
    ("kindle_archivo_7_600", 7, 600, False),    # label, caps 10
    ("kindle_archivo_9_500", 9, 500, False),    # small, caps 13
    ("kindle_archivo_9_700", 9, 700, False),
    ("kindle_archivo_11_500", 11, 500, False),  # help lines, values, caps 16
    ("kindle_archivo_11_700", 11, 700, False),
    ("kindle_archivo_12_600", 12, 600, False),  # row labels, caps 18
    ("kindle_archivo_12_700", 12, 700, False),
    ("kindle_archivo_15_300", 15, 300, True),   # titles, caps 22
    # large (zoom under 138%): at least 1.1x the standard capitals
    ("kindle_archivo_8_700", 8, 700, False),    # label, caps 12
    ("kindle_archivo_10_500", 10, 500, False),  # small, caps 15
    ("kindle_archivo_10_700", 10, 700, False),
    ("kindle_archivo_12_500", 12, 500, False),  # help lines, values, caps 18
    ("kindle_archivo_13_600", 13, 600, False),  # row labels, caps 19
    ("kindle_archivo_13_700", 13, 700, False),
    ("kindle_archivo_17_300", 17, 300, True),   # titles, caps 25
]


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--firmware", required=True, type=Path, help="CrossPoint checkout (its fontconvert.py)")
    ap.add_argument("--archivo", required=True, type=Path, help="Archivo[wdth,wght].ttf")
    args = ap.parse_args()

    digest = hashlib.sha256(args.archivo.read_bytes()).hexdigest()
    if digest != ARCHIVO_SHA256:
        sys.exit(f"Archivo source differs from the pinned one ({digest}); update ARCHIVO_SHA256 on purpose")
    scripts = (args.firmware / "lib" / "EpdFont" / "scripts").resolve()
    source = scripts.parent / "builtinFonts" / "source"
    arabic = re.findall(r"--additional-intervals (0x[0-9A-Fa-f]+,0x[0-9A-Fa-f]+)",
                        (scripts / "convert-builtin-fonts.sh").read_text())
    OUT.mkdir(exist_ok=True)

    with tempfile.TemporaryDirectory() as tmp:
        instances = {}
        for weight in sorted({w for _, _, w, _ in FACES}):
            font = instancer.instantiateVariableFont(TTFont(args.archivo), {"wght": weight, "wdth": 100})
            instances[weight] = Path(tmp) / f"Archivo-{weight}.ttf"
            font.save(instances[weight])
        for name, size, weight, title in FACES:
            cmd = [sys.executable, str(scripts / "fontconvert.py"), name, str(size), str(instances[weight])]
            if not title:  # titles are Latin only: no fallbacks
                style = FALLBACK[weight]
                cmd += [str(source / "NotoSans" / f"NotoSans-{style}.ttf"),
                        str(source / "NotoSansHebrew" / f"NotoSansHebrew-{style}.ttf"),
                        str(source / "NotoSansArabic" / f"NotoSansArabic-{style}.ttf")]
                for interval in ["0x05D0,0x05EA", *arabic]:
                    cmd += ["--additional-intervals", interval]
            text = subprocess.run(cmd, check=True, capture_output=True, text=True, cwd=scripts).stdout
            # Stable comments: no temporary or home paths.
            text = text.replace(tmp, "<archivo-instance>").replace(str(scripts.parent.parent.parent), "<firmware>")
            (OUT / f"{name}.h").write_text(text)
            print(f"{name}.h: {len(text)} bytes")


if __name__ == "__main__":
    main()
