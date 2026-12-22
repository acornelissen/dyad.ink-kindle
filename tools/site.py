#!/usr/bin/env python3
"""Build the web installer's site from a release zip.

    tools/site.py --zip build/crosspoint-kindle-v0.4.0.zip --out build/site

The site is installer/ (the page) plus:
  files/<path>     every file the installer writes, unpacked from the zip
  manifest.json    version, and path, size and SHA-256 of each file
  <zip name>       the zip itself, for installing by hand

Paths follow the same rules as installer/core.js partOf(): the Library
scriptlet, extensions/crosspoint/... and fonts/<family>/<file>. The zip's
extras/ folder (releases up to v0.4.0) is left out; anything else outside
the rules stops the build.
"""
import argparse
import hashlib
import json
import re
import shutil
import sys
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SCRIPTLET = "documents/CrossPoint Reader.sh"
SEGMENT = re.compile(r"^[A-Za-z0-9][A-Za-z0-9 ._+()\[\],-]{0,99}$")
VERSION = re.compile(r"^\d{1,3}\.\d{1,3}\.\d{1,3}(?:-[0-9A-Za-z.]{1,20})?$")
MAX_FILE = 32 * 1024 * 1024
MAX_TOTAL = 128 * 1024 * 1024
MAX_FILES = 400


def part_of(path: str):
    segs = path.split("/")
    if len(path) > 300 or not 2 <= len(segs) <= 8:
        return None
    for s in segs:
        if not SEGMENT.match(s) or s.endswith((".", " ")):
            return None
    if path == SCRIPTLET:
        return "app"
    if path.startswith("extensions/crosspoint/") and len(segs) >= 3:
        return "app"
    if path.startswith("fonts/") and len(segs) == 3:
        return "fonts"
    return None


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--zip", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    args = ap.parse_args()

    out = args.out
    if out.exists():
        shutil.rmtree(out)
    # package.json only tells Node the scripts are ES modules (for the tests).
    shutil.copytree(REPO / "installer", out, ignore=shutil.ignore_patterns("package.json"))
    files_dir = out / "files"

    entries = []
    total = 0
    seen = set()
    with zipfile.ZipFile(args.zip) as z:
        for info in z.infolist():
            name = info.filename
            if info.is_dir() or name.startswith("extras/"):
                continue
            part = part_of(name)
            if part is None:
                sys.exit(f"site.py: path not allowed in the installer: {name!r}")
            if name.lower() in seen:
                sys.exit(f"site.py: duplicate path (case-insensitive): {name!r}")
            seen.add(name.lower())
            if info.file_size > MAX_FILE:
                sys.exit(f"site.py: file too large for the installer: {name!r}")
            data = z.read(info)
            total += len(data)
            dest = files_dir / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
            entries.append({"path": name, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()})

    by_path = {e["path"]: e for e in entries}
    if SCRIPTLET not in by_path or "extensions/crosspoint/bin/crosspoint" not in by_path:
        sys.exit("site.py: the zip has no Library scriptlet or no app binary")
    if len(entries) > MAX_FILES or total > MAX_TOTAL:
        sys.exit("site.py: too many files or too large for the installer")
    version = (files_dir / "extensions/crosspoint/VERSION").read_text().strip()
    if not VERSION.match(version):
        sys.exit(f"site.py: bad VERSION {version!r}")

    zip_name = f"crosspoint-kindle-v{version}.zip"
    shutil.copyfile(args.zip, out / zip_name)
    manifest = {
        "version": version,
        "files": sorted(entries, key=lambda e: e["path"]),
        "zip": {"name": zip_name, "size": args.zip.stat().st_size},
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=1) + "\n")
    # GitHub Pages: serve files as they are (no Jekyll, which drops some names).
    (out / ".nojekyll").write_text("")
    print(f"{out}: v{version}, {len(entries)} files, {total / 1e6:.1f} MB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
