# Development

How the dyad.ink for Kindle port works, how to build and test it, and how releases are made.
Contributors and coding agents should also read [CLAUDE.md](../CLAUDE.md),
which lists every patch, invariant and test command in detail.

- [What the port changes](#what-the-port-changes)
- [How it works](#how-it-works)
- [The bare system (Oasis 3)](#the-bare-system-oasis-3)
- [Building](#building)
- [Testing](#testing)
- [Releases](#releases)
- [The web installer](#the-web-installer)

## What the port changes

A summary of everything changed on top of CrossPoint and its simulator.
[CHANGELOG.md](../CHANGELOG.md) has the release history.

### Runs on the Kindle

- One static ARM binary (Cortex-A9, musl) that runs on both the older
  soft-float and newer hard-float Kindle firmware.
- The launcher pauses the Kindle UI while CrossPoint runs: it stops the
  status bar, keeps the Kindle screensaver away and opens the firewall for
  Wi-Fi transfer. When CrossPoint exits or crashes, it puts all of that
  back. If no first screen shows within 45 s it stops CrossPoint and gives
  the Kindle back.

### Screen

- Draws on the e-ink panel through [FBInk](https://github.com/NiLuJe/FBInk),
  refreshing only the changed rectangle.
- Each page goes out as one 16-gray refresh instead of the firmware's
  separate black-and-white and gray passes.
- Zoom: the firmware lays out for about 220 ppi and Kindles have 300 ppi, so
  the UI is drawn smaller and scaled up (125% on the PW3, growing with the
  panel width up to 200% on the Scribe; `CPK_ZOOM`).
- Fixed 16-bit buffer offsets that overflowed on the larger panels.

### Touch and buttons

- Reads the touchscreen directly and takes it over, so the paused Kindle UI
  never sees CrossPoint's touches. Touch zones stand in for the buttons
  other CrossPoint readers have (see the [manual](manual.md#getting-around)).
- Every touch target is at least 9 mm (`src/KindleTouch.*`,
  [dyadell-touch-audit.md](dyadell-touch-audit.md)); a tap in a gap goes to
  the nearest target within 1.5 mm; a tapped control flashes before it acts.
- Page-turn buttons are found by capability, not by model.

### Look and reading

Much of this comes from dyad.ink (MIT).

- The Dyadell theme and its Home, the grouped reader menu, Search in the
  book, Back to previous place, footnote sheets, time left in the chapter,
  the chapter edge mark, extra sleep screens and the "If found" footer.
  The manual describes them; CLAUDE.md lists the files and patches.

### Power

- Sleep with the power button or the cover; the sleep screen stays up while
  the Kindle is in real suspend (`mem` to `/sys/power/state`, as powerd
  can't while its UI is paused).
- Wi-Fi off while CrossPoint runs, except for the screens that need it.
- An idle wait instead of the firmware's 100 Hz loop, and a once-a-minute
  power log.

### Build

- No PlatformIO: `tools/build.py` compiles the firmware, its SDK libraries
  and this HAL with Zig's clang, applying a documented list of edits to the
  firmware source (`SOURCE_PATCHES`). Every dependency is pinned.

## How it works

| Piece | What it does |
| --- | --- |
| `kual/crosspoint/` | The app folder (`extensions/crosspoint` on the Kindle). `bin/crosspoint.sh` pauses the Kindle UI (SIGSTOP on `cvm` and `awesome`, or only `awesome` where no input device has the power key), stops the status bar, disables pillow, sets `preventScreenSaver`, turns Wi-Fi off, opens ports 80, 81, UDP 8134 (Calibre) and UDP 5353 (mDNS), runs CrossPoint with a start-up watchdog, and undoes everything on exit. `bin/crosspoint-bare.sh` is the bare-system launcher; `bin/powerlog.sh` the stock-reader power log; `bin/probe.sh` the device probe |
| `scriptlets/` | The Library entries (`CrossPoint Reader.sh`, `CrossPoint Probe.sh`); packaging embeds their icons |
| `src/simulator_main.cpp` | Entry point: the simulator's frame loop without SDL |
| `src/KindleScreen.*` | Scales the firmware buffer up, rotates it onto the portrait panel, finds the changed rectangle and refreshes it through FBInk |
| `src/KindleGeometry.h` | Zoom: the size of the buffer the firmware draws into |
| `src/HalDisplay.cpp` | The display HAL, feeding `KindleScreen`; B/W and gray as one refresh; the tap flash |
| `src/KindleInput.*` | Touchscreen (evdev multitouch A/B or single-touch), power key, page keys, lid switch. Two-finger tap = Home |
| `src/HalGPIO.cpp` | Input HAL: touch to firmware coordinates, the Back strip, power button and cover to sleep, suspend and wake, the idle wait |
| `src/WiFi.h`, `src/KindleNet.h`, `src/KindleLink.*` | Wi-Fi API over the Kindle's own connection, or the bare system's helper |
| `src/WebServer.cpp`, `src/WebSocketsServer.cpp`, `src/KindleServe*` | Wi-Fi transfer and Calibre, with the request rules of `src/KindleServeRules.h` |
| `src/HalPowerManager.cpp`, `src/HalFrontlight.cpp`, `src/KindleLight.h` | Battery from sysfs; front light through powerd, or sysfs on a bare system |
| `src/KindlePrivacy.cpp` | Removes personal data from every log line |
| `src/KindleDyadell*`, `src/dyadink/` | The Dyadell theme and Home; dyad.ink code copied unchanged |
| `src/BoardConfig.h`, `src/EInkDisplay.h` | A Kindle board profile on the touch-first Metalio E-Ink 4 Plus code paths |
| `tools/build.py` | The build, including `SOURCE_PATCHES`: every edit this port makes to the firmware source, each with its reason |

The rest of `src/` is the
[crosspoint-simulator](https://github.com/crosspoint-reader/crosspoint-simulator)
at `84c3421`. Changed lines in the simulator's files are marked `Kindle:`.

## The bare system (Oasis 3)

`bin/crosspoint-bare.sh` runs CrossPoint on Kindle hardware with no Amazon
framework, for example from an Alpine chroot with `/dev`, `/proc` and
`/sys` from the host. It was made for the Oasis 3 and tested there.
CrossPoint notices the missing `lipc` (or `CPK_BARE=1`) and then does
itself what Amazon's software would. Settings marked "environment only" are
refused from `crosspoint.conf`: whatever starts the launcher must set them.

### Light

CrossPoint writes the light to sysfs. On the Oasis 3, brightness = white `max77796-bl`,
warmth = a cross-fade to amber `lm3697-bl1`. `CPK_LIGHT_SYSFS` and
`CPK_LIGHT_WARM_SYSFS` override them (each a `/sys/class/backlight/<name>`
folder).

### Sleep

CrossPoint keeps the sleep screen up with the CPU idle unless told to
suspend. `CPK_SUSPEND_CMD=/abs/path` (environment only) runs a root-owned
program that takes Wi-Fi down, suspends and brings Wi-Fi back (exit 0 =
slept and woke); `CPK_SUSPEND=1` writes `mem` to `/sys/power/state` itself.

### Cover

On the Oasis 3, CrossPoint reads the hall sensor's GPIO line
(`/sys/class/gpio/gpio54/value`). Closing the cover for 1 s puts it to sleep. The
Oasis 3 wakes through the power key for both the button and the cover, so
an unexplained wake suspends again (at most once every 10 s).
`CPK_COVER_GPIO=<n>|off` and `CPK_COVER_GPIO_CLOSED` (environment only)
change that. Elsewhere an input device with a lid switch is used, in edge
mode (`CPK_COVER_LEVEL=1` for level mode, `CPK_COVER_INVERT=1`).

### Auto flip

When the Kindle is turned round (buttons on the left), the screen, touch
and page buttons turn with it, as on the stock reader. The `bma2x2`
accelerometer decides; a change needs two readings in a row.
`CPK_AUTO_FLIP=0` turns it off (environment only).

### Battery

With no powerd, CrossPoint reads the battery itself: every 30 s, after
every wake and on the sleep screen. At 10% or less with no charger it shows
"Battery low" once. When the battery is empty (below 4% or at most
3460 mV, unless charging, in two readings 5 s apart) it shows "Battery
empty" and powers the Kindle off cleanly.

### Leaving

Home → Power; each row asks first:

| Row | Exit status | |
| --- | --- | --- |
| Restart dyad.ink | 11 | The launcher starts CrossPoint again from disk |
| Restart Kindle | 13 | Only with `CPK_KINDLE_RESTART=1` (environment only); the caller restarts the Kindle |
| Exit to Kindle | 10 | The caller starts Amazon's software |
| Get books → USB transfer | 12 | Only with `CPK_USB_TRANSFER=1` (environment only); the caller offers the storage over USB |

CrossPoint never reboots or powers the device itself, except for the
empty-battery power-off.

### Networking

Wi-Fi goes through a root-owned helper named by `CPK_WIFI_CMD`
(environment only; `crosspoint-bare.sh` uses `bin/wifi.sh` when it is owned
by root and writable by nobody else). Without a trusted helper there is no
network at all.

- Settings → Connectivity → **Wi-Fi** lists, scans, adds and forgets
  networks. The password goes to the helper on a pipe, never in arguments,
  files or logs.
- Catalogues and sync show "Connecting to Wi-Fi…" while the helper joins,
  and take Wi-Fi down again when their screen closes, before every sleep
  and when CrossPoint ends.
- Wi-Fi transfer and Calibre open only while their screen is open, bound to
  the Wi-Fi address, only on a network with a password, and close after 10
  minutes with no request. Hidden files, Kindle system folders and `.sh`
  files can't be read or written; uploads up to 100 MB.
- KOReader sync and OPDS logins are kept in `/etc/cxpoint/` (root only),
  never on the USB drive; copies found on the drive are erased. Sync servers
  must use https. HTTPS is always verified.
- Settings → Connectivity → **Maintenance access** (with a trusted
  `CPK_MAINT_CMD` helper) turns a maintenance login on for a while.
- `CPK_NETWORK=0` turns every network feature off.

## Building

Needs Linux or macOS with python3 (with pip), git, make and perl.

```sh
tools/setup.sh   # once: Zig, FBInk, OpenSSL, Arduino libraries, firmware, fonts
tools/build.py --firmware ../crosspoint-reader --deps ../deps \
               --sysroot ../kindle-sysroot --tc ../kindle-tc/kindle- -j8
                 # -> build/crosspoint (static ARM binary, about 10 MB)
tools/package.sh # -> build/dyad.ink-kindle-v<version>.zip
```

`tools/setup.sh` puts everything next to this repository and pins every
revision:

| | Revision |
| --- | --- |
| CrossPoint Reader firmware | release `2.1.0` (`67cd59b`, with its `freeink-sdk` submodule) |
| FBInk | `ded92fa` (built with `FBINK_MINIMAL`) |
| OpenSSL | `3.0.15` |
| ArduinoJson / QRCode / AnimatedGIF | `v7.4.2` / `eafbde4` / `d01888f` |
| Zig (compiler) | `0.17.1` |

`tools/build.py` compiles the source set PlatformIO would pick for the
simulator (firmware `src/` and `lib/`, the FreeInk SDK libraries, and this
repository) for `arm-linux-musleabihf`, Cortex-A9, and links it statically.
It compiles from `build/fw`, a hard-link mirror of the firmware in which
only the patched files are edited copies, so the firmware checkout stays
untouched. English labels get Kindle wording from
`i18n/english-overrides.yaml`.

### Newer firmware

If an edit in `SOURCE_PATCHES` no longer matches, the
build stops and names the file; update that edit. If the firmware adds HAL
methods, add matching no-ops in `src/Hal*.h`.

### Deploying to a test Kindle

Copy `build/pkg/extensions/crosspoint` to
the Kindle's `extensions/` and `build/pkg/documents/*.sh` to its
`documents/`. With a shell on the Kindle, `sh
/mnt/us/extensions/crosspoint/bin/crosspoint.sh` runs it; if a run hangs,
`killall crosspoint; kill -CONT $(pidof cvm)`.

## Testing

The host unit tests run on the build machine; CLAUDE.md lists the command
for each. They cover the touch parser, the privacy filter, the network
rules, the web server (also fuzzed: [tests/fuzz](../tests/fuzz/README.md)),
sleep and cover, light, battery, auto flip, the Wi-Fi and maintenance
helpers, KOReader sync and OPDS storage, settings rows, the reader menu,
the Dyadell Home and the touch fallback. The web installer has its own
(`node --test tests/installer/core.test.mjs`).

### The whole app without a Kindle

Run it under `qemu-arm` (or Docker's ARM
emulation). `CPK_FAKE_FB=<dir>` writes every screen refresh to
`<dir>/frame-NNNN.pgm` instead of `/dev/fb0` (`CPK_FAKE_PANEL=1860x2480`
for a Scribe-sized panel; default PW3), and `CROSSPOINT_SIM_SD=<dir>` is the
fake USB drive:

```sh
CPK_FAKE_FB=/tmp/frames CROSSPOINT_SIM_SD=/tmp/sd \
CROSSPOINT_SIM_INPUT_SCRIPT='8000:TAP:150,691;12000:TAP:115,276;30000:QUIT' \
qemu-arm build/crosspoint
```

`CROSSPOINT_SIM_INPUT_SCRIPT` is a `;`-separated list of `ms:ACTION[:args]`:
`TAP:x,y`, `SWIPE:x1,y1,x2,y2,ms`, `WAIT:regex` (waits for a log line and
starts a new time segment), `HOME`, `SLEEP`, `QUIT` and others.
Coordinates are in the zoomed portrait layout (853×1152 on the PW3 at
125%). Scripted input skips the touch driver; `CPK_TEST_TOUCH` taps through
it. CLAUDE.md lists the other test switches (`CPK_TEST_*`).

## Releases

GitHub Actions (`.github/workflows/build.yml`) runs on every push: setup,
build, the unit tests, a 30-second fuzz smoke test, 20-second start-up runs
under `qemu-arm` at four panel sizes, the package, and the web installer's
tests and site. The zip is kept as an artifact on the run's page.

To release:

1. Set the version in `VERSION` and turn the `## Unreleased` section of
   `CHANGELOG.md` into `## v<version> (<date>)`.
2. Commit, tag the commit `v<version>` and push the tag. The workflow checks
   the tag matches `VERSION`, builds, and publishes a GitHub release with the
   zip and that CHANGELOG section as its notes.
3. If you change a pinned revision in `tools/setup.sh`, update the table in
   [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) too: it is where the
   binary's GPL source offer points.
4. After each report or on-device test, update the README's test status
   table and [models.md](models.md).

## The web installer

`installer/` is a page that installs dyad.ink from Chrome or Edge on a
computer, through the browser's File System Access API (other browsers get
the manual steps). `installer/core.js` checks everything it reads: file
paths are limited to the Library entry, `extensions/crosspoint/` and
`fonts/`, and every download is checked against the release's SHA-256
before it is written and read back after. It never deletes anything.

`tools/site.py` builds the site from a release zip;
`.github/workflows/pages.yml` publishes it to GitHub Pages. The release
workflow calls it only while the repository variable `PAGES_ENABLED` is
`true` (it is). The page is at https://cornelissen.me/dyad.ink-kindle/.
`tests/installer/e2e.py` runs the page end to end in Chromium.
