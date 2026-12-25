# Development

How the dyad.ink for Kindle port works, how to build and test it, and how releases are made.
Contributors and coding agents should also read [CLAUDE.md](../CLAUDE.md),
which lists every patch, invariant and test command in detail. Where the
two disagree, the code is right.

- [What the port changes](#what-the-port-changes)
- [How it works](#how-it-works)
- [The bare system (Oasis 3)](#the-bare-system-oasis-3)
- [Exit statuses](#exit-statuses)
- [Building](#building)
- [Testing](#testing)
- [Releases](#releases)
- [The web installer](#the-web-installer)
- [The original Kindle port](#the-original-kindle-port)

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
- Log lines never start a `writev()` with an empty segment
  (`src/KindleStdioWrite.c`). Kindle kernels before Linux 4.4 can loop
  forever on such a write to the FUSE storage (CVE-2015-8785); this was the
  Paperwhite 4 freeze ([models.md](models.md#paperwhite-4-10th-gen-2018-moonshine)).

### Screen

- Draws on the e-ink panel through [FBInk](https://github.com/NiLuJe/FBInk),
  refreshing only the changed rectangle.
- Each page goes out as one 16-gray refresh instead of the firmware's
  separate black-and-white and gray passes.
- Zoom: the firmware lays out for about 220 ppi and Kindles have 300 ppi, so
  the UI is drawn smaller and scaled up (125% on the PW3, growing with the
  panel width up to 200% on the Scribe; `CPK_ZOOM`).
- Scaling softens text. Measured under qemu on the PW3 (2026-12-22): at
  125%, 72% of the inked pixels of a book page are gray; at 100% (one
  logical pixel per panel pixel) 21-28%, the font's own anti-aliasing.
  `CPK_ZOOM=100` is therefore offered for sharper book text (a font one
  size up keeps the printed size and fits about 30% more words). The UI
  then shrinks to 80% on the PW3 and 50% on the Scribe: its bitmap fonts,
  icons and many theme metrics are fixed pixels, and only Dyadell's chrome
  is sized in millimetres. A native-resolution UI would mean regenerated
  fonts and icons and patches to about a dozen screens; not planned. Not
  yet compared on a device, where the waveform may narrow the difference.
- Fixed 16-bit buffer offsets that overflowed on the larger panels.

### Touch and buttons

- Reads the touchscreen directly and takes it over, so the paused Kindle UI
  never sees CrossPoint's touches. Touch zones stand in for the buttons
  other CrossPoint readers have (see the [manual](manual.md#getting-around)).
- Every touch target is at least 9 mm (`src/KindleTouch.*`,
  [dyadell-touch-audit.md](dyadell-touch-audit.md)); a tap in a gap goes to
  the nearest target within 1.5 mm; a tapped control flashes before it acts.
- Page-turn buttons are found by capability, not by model. One power press
  reported by two input devices counts once.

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
- Where no input device has the power key (Kindle 8th gen), or with
  `CPK_KINDLE_MODE=koreader` in `crosspoint.conf`, powerd owns sleep and
  CrossPoint shows its own sleep screen when powerd sleeps.
- Wi-Fi off while CrossPoint runs, except for the screens that need it.
- An idle wait instead of the firmware's 100 Hz loop, a wait on the web
  server's threads on the Wi-Fi transfer and Calibre screens, and a
  once-a-minute power log.

### Build

- No PlatformIO: `tools/build.py` compiles the firmware, its SDK libraries
  and this HAL with Zig's clang, applying a documented list of edits to the
  firmware source (`SOURCE_PATCHES`). Every dependency is pinned.

## How it works

| Piece | What it does |
| --- | --- |
| `kual/crosspoint/` | The app folder (`extensions/crosspoint` on the Kindle). `bin/crosspoint.sh` is the launcher (below); `bin/crosspoint-bare.sh` the bare-system launcher; `bin/powerlog.sh` the stock-reader power log; `bin/probe.sh` the device probe; `crosspoint.conf` the user's settings, of which the launchers take only an allow list (`tests/launcher_conf_test.sh`) |
| `scriptlets/` | The Library entries: `CrossPoint Reader.sh` (shown as "dyad.ink for Kindle", in `documents/`) and `CrossPoint Probe.sh` ("Device Probe", in `extensions/crosspoint/extras/`); packaging embeds their icons |
| `src/simulator_main.cpp` | Entry point: the simulator's frame loop without SDL |
| `src/KindleScreen.*` | Scales the firmware buffer up, rotates it onto the portrait panel, finds the changed rectangle and refreshes it through FBInk |
| `src/KindleGeometry.h` | Zoom: the size of the buffer the firmware draws into |
| `src/HalDisplay.cpp` | The display HAL, feeding `KindleScreen`; B/W and gray as one refresh; the tap flash |
| `src/KindleInput.*` | Touchscreen (evdev multitouch or single-touch), power key, page keys, lid switch. Two-finger tap = Home |
| `src/HalGPIO.cpp` | Input HAL: touch to firmware coordinates, the Back strip, power button and cover to sleep, suspend and wake, the idle wait |
| `src/KindleStdioWrite.c` | Replaces musl's `__stdio_write()` so no `writev()` starts with an empty segment (CVE-2015-8785) |
| `src/KindleWake.h` | A pipe the web server threads write after queueing work; the busy wait on server screens waits on it instead of spinning |
| `src/KindleSystem.h` | Framework or bare system (`kindle_system::bare()`) and the bare exit statuses |
| `src/WiFi.h`, `src/KindleNet.h`, `src/KindleLink.*` | Wi-Fi API over the Kindle's own connection, or the bare system's helper; which network features are allowed |
| `src/WebServer.cpp`, `src/WebSocketsServer.cpp`, `src/KindleServe*`, `src/KindleMdns.cpp` | Wi-Fi transfer and Calibre, with the request rules of `src/KindleServeRules.h`; `crosspoint.local` |
| `src/HalPowerManager.cpp`, `src/HalFrontlight.cpp`, `src/KindleLight.h` | Battery from sysfs; front light through powerd, or sysfs on a bare system |
| `src/KindlePowerActivity.cpp` | Home > Power: Sleep, Restart dyad.ink, Restart Kindle, Exit to Kindle |
| `src/KindlePrivacy.cpp` | Removes personal data from every log line |
| `src/KindleDyadell*`, `src/dyadink/`, `dyadink/` | The Dyadell theme and Home; dyad.ink code copied unchanged |
| `src/BoardConfig.h`, `src/EInkDisplay.h` | A Kindle board profile on the touch-first Metalio E-Ink 4 Plus code paths |
| `tools/build.py` | The build, including `SOURCE_PATCHES`: every edit this port makes to the firmware source, each with its reason |
| `installer/`, `tools/site.py` | The web installer page and the script that builds its site from a release zip |

The rest of `src/` is the
[crosspoint-simulator](https://github.com/crosspoint-reader/crosspoint-simulator)
at `84c3421`. Changed lines in the simulator's files are marked `Kindle:`.

### The launcher

`bin/crosspoint.sh` runs CrossPoint under Amazon's software (the Library
scriptlet and KUAL both start it). It logs to
`/mnt/us/crosspoint/crosspoint.log` (the previous run in `.old`), and:

- pauses the Kindle UI with SIGSTOP: `awesome` and `cvm`, or only `awesome`
  where no input device has the power key (Kindle 8th gen) or in koreader
  mode (`CPK_PAUSE_KINDLE_UI` overrides: `wm` or `0`);
- stops the status bar, disables pillow and, in classic mode, sets powerd's
  `preventScreenSaver`;
- turns the Wi-Fi radio off (`CPK_KEEP_WIFI=1` skips it) and opens TCP 80
  and 81, UDP 8134 (Calibre) and UDP 5353 (mDNS) in the firewall;
- passes powerd's light level in (`CPK_KINDLE_LIGHT`), or
  `CPK_KINDLE_NO_LIGHT=1` when powerd reports no light;
- starts CrossPoint with a start-up watchdog (`CPK_START_TIMEOUT`, 45 s,
  waiting for the `[kindle] first frame shown` log line) and a powerd event
  watcher;
- on exit, crash or signal, resumes everything it paused and restores the
  rest.

`CPK_KINDLE_MODE` in `crosspoint.conf` picks how CrossPoint shares the
Kindle. `classic` (the default) is the list above: CrossPoint reads the
power key and the cover and suspends the Kindle itself. `koreader` runs as
KOReader does on 5.x firmware: only `awesome` is paused, powerd owns the
power button, cover, idle timeout and sleep, and the launcher sets
`CPK_POWERD_SLEEP=1` so CrossPoint opens no power-key device. It needs
`lipc-wait-event`; any other value means classic.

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

Home > Power; each row but Sleep asks first:

| Row | Exit status | |
| --- | --- | --- |
| Restart dyad.ink | 11 | The launcher starts CrossPoint again from disk |
| Restart Kindle | 13 | Only with `CPK_KINDLE_RESTART=1` (environment only); the caller restarts the Kindle |
| Exit to Kindle | 10 | The caller starts Amazon's software |
| Get books > USB transfer | 12 | Only with `CPK_USB_TRANSFER=1` (environment only); the caller offers the storage over USB |

CrossPoint never reboots or powers the device itself, except for the
empty-battery power-off.

### Networking

Wi-Fi goes through a root-owned helper named by `CPK_WIFI_CMD`
(environment only; `crosspoint-bare.sh` uses `bin/wifi.sh` when it is owned
by root and writable by nobody else). Without a trusted helper there is no
network at all.

- Settings > Connectivity > Wi-Fi lists, scans, adds and forgets
  networks. The password goes to the helper on a pipe, never in arguments,
  files or logs.
- Catalogues and sync show "Connecting to Wi-Fi…" while the helper joins,
  and take Wi-Fi down again when their screen closes, before every sleep
  and when CrossPoint ends.
- Wi-Fi transfer and Calibre open only while their screen is open, bound to
  the Wi-Fi address, only on a network with a password, and close after
  10 minutes with no request. Hidden
  files, Kindle system folders and `.sh` files can't be read or written;
  uploads up to 100 MB.
- KOReader sync and OPDS logins are kept in `/etc/cxpoint/` (root only),
  never on the USB drive; copies found on the drive are erased. Sync servers
  must use https. HTTPS is always verified.
- Settings > Connectivity > Maintenance access (with a trusted
  `CPK_MAINT_CMD` helper) turns a maintenance login on for a while.
- `CPK_NETWORK=0` turns every network feature off.

## Exit statuses

CrossPoint's exit status tells the launcher what to do next
(`src/KindleSystem.h` for 10 to 13, `HalDisplay.cpp` for 3, `HalGPIO.cpp`
for 4):

| Status | Meaning |
| --- | --- |
| 0 | Normal exit (Exit to Kindle under the framework) |
| 3 | No display (`/dev/fb0` could not be opened) |
| 4 | No touchscreen found (set `CPK_TOUCH_DEVICE`) |
| 10 | Bare: Exit to Kindle, or the empty-battery power-off returned |
| 11 | Bare: Restart dyad.ink, when the launcher sets `CPK_RESTART_EXIT=1`; without it CrossPoint re-executes itself |
| 12 | Bare: Get books > USB transfer |
| 13 | Bare: Power > Restart Kindle |

`crosspoint-bare.sh` passes 10, 12 and 13 on as its own status for the
program that started it. After any status not in this list it runs
`$CPK_WIFI_CMD down`. Every start-up failure exits, so the framework
launcher can give the Kindle UI back.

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
| Reading fonts (google/fonts) | `cc5661d` |
| Zig (compiler) | `0.17.1` |

`tools/build.py` compiles the source set PlatformIO would pick for the
simulator (firmware `src/` and `lib/`, the FreeInk SDK libraries, and this
repository) for `arm-linux-musleabihf`, Cortex-A9, and links it statically.
It compiles from `build/fw`, a hard-link mirror of the firmware in which
only the patched files are edited copies, so the firmware checkout stays
untouched. English labels get Kindle wording from
`i18n/english-overrides.yaml`. The Dyadell theme's Archivo faces in
`src/fonts/` are generated files: `mise run dyadell-faces` rebuilds them.

The December backports keep the 2.1.0 base. They come from
[dyad.ink firmware](https://github.com/acornelissen/dyad.ink-firmware)
through `cc2b396b`, including fixes from CrossPoint's development branch.
The comments in `SOURCE_PATCHES` identify each change. Compare these
patches when moving to a newer release. The web page generator runs
against the patched HTML in the mirror. The upload test reads the
compressed page that goes into the binary.

Section cache version 81 makes the reader lay out old chapters again
for Arabic AE. The `.kindle-library-4` marker triggers a single rebuild
to include books in subfolders named like the reports at the drive root.

### Newer firmware

The port tracks CrossPoint Reader releases, not its development branch. To
move to a new release, change `FIRMWARE_REV` in `tools/setup.sh`. If an
edit in `SOURCE_PATCHES` no longer matches, the build stops and names the
file; update that edit. If the firmware adds HAL methods, add matching
no-ops in `src/Hal*.h`. Then update the revision tables here, in
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) and in CLAUDE.md.

### Deploying to a test Kindle

Copy `build/pkg/extensions/crosspoint` to the Kindle's `extensions/` and
`build/pkg/documents/*.sh` to its `documents/` (`tools/package.sh` fills
`build/pkg`). With a shell on the Kindle, `sh
/mnt/us/extensions/crosspoint/bin/crosspoint.sh` runs it; if a run hangs,
`killall crosspoint; kill -CONT $(pidof cvm)`. The log is
`/mnt/us/crosspoint/crosspoint.log`.

On a bare system, replace `bin/crosspoint` in the app folder and choose
Home > Power > Restart dyad.ink: the launcher runs the new binary.

## Testing

The host unit tests run on the build machine with g++; CLAUDE.md ("Build
and test") lists the command for each, and CI runs the same list. They
cover the touch parser, the privacy filter, the network rules, the web
server (also fuzzed: [tests/fuzz](../tests/fuzz/README.md)), sleep and
cover, light, battery, auto flip, the Wi-Fi and maintenance helpers,
KOReader sync and OPDS storage, atomic saves, settings rows, the reader
menu, the footnote parser, the Dyadell Home and the touch fallback. Others:

- `sh tests/dyadink/run.sh ../crosspoint-reader`: the tests copied from
  dyad.ink.
- `python3 tests/i18n_overrides_test.py`: the English label overrides.
- `dash tests/launcher_conf_test.sh`: which `crosspoint.conf` lines each
  launcher takes (not run in CI).
- `node --test tests/installer/core.test.mjs`: the web installer.
- `kindle_touch_slop_test` needs `build/fw` (run `tools/build.py` first);
  `kindle_note_test` and `tests/dyadink/run.sh` need the firmware checkout.

On macOS most tests build and pass. `kindle_input_test` needs Linux
headers, and `kindle_suspend_test` and `kindle_mdns_test` fail there; run
those on Linux, for example in Docker:

```sh
docker run --rm -v "$PWD:/src:ro" -w /src gcc:14 sh -c \
  'g++ -std=c++17 -Isrc tests/kindle_input_test.cpp -o /tmp/kit && /tmp/kit'
```

`tests/kindle_stdio_test.c` checks the `writev()` fix. It is built with the
Kindle toolchain and run under `qemu-arm`, so it needs Linux with
qemu-user (its header has the command). CI also runs the app under
`qemu-arm -strace` and checks that log lines go out as plain `write()`.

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
build, the unit tests, the `writev()` test and strace check, a 30-second
fuzz smoke test, 20-second start-up runs under `qemu-arm` at four panel
sizes (PW3, PW2, Scribe, Oasis 3), the package, and the web installer's
tests and site. The zip is kept as an artifact on the run's page.

To release:

1. Set the version in `VERSION` and turn the `## Unreleased` section of
   `CHANGELOG.md` into `## v<version> (<date>)`.
2. Update the current version in the README ("Current version: v<version>")
   and in the `ditto` example in [install.md](install.md).
3. Commit as `chore(release): v<version>`, tag the commit `v<version>` and
   push the commit and the tag. The workflow checks the tag matches
   `VERSION`, builds, and publishes a GitHub release with the zip and that
   CHANGELOG section as its notes. Then it republishes the web installer
   with the new release. Check that `pages / deploy` passed and the
   [live manifest](https://kindle.dyad.ink/manifest.json) shows the new version.
4. If you change a pinned revision in `tools/setup.sh`, update the table in
   [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) too: it is where the
   binary's GPL source offer points.
5. After each report or on-device test, update the README's test status
   table and [models.md](models.md).

### Pages deployment rules

GitHub stores these settings outside the repository. Set **Settings → Pages**
to **GitHub Actions** and the repository variable `PAGES_ENABLED` to `true`.
Under **Settings → Environments → github-pages → Deployment branches and tags**,
choose **Selected branches and tags** and keep both rules.

| Type | Pattern | Used by |
| --- | --- | --- |
| Branch | `main` | Manual runs of `pages.yml` from `main` |
| Tag | `v[0-9]*.[0-9]*.[0-9]*` | Automatic deployments from release tags such as `v0.4.3` |

Check the live rules before tagging a release.

```sh
gh api repos/acornelissen/dyad.ink-kindle/environments/github-pages/deployment-branch-policies \
  --jq '.branch_policies[] | [.type, .name] | @tsv'
```

The release workflow calls `pages.yml` from the tag. If only `main` is
allowed, GitHub can publish the release and then reject `pages / deploy`.
Restore the tag rule and rerun the failed jobs in the original tag run.
Leave the published release and tag in place.

## The web installer

`installer/` is a page that installs dyad.ink from Chrome or Edge on a
computer, through the browser's File System Access API (other browsers get
the manual steps). It is plain HTML, CSS and ES modules with no build step,
and its CSP allows only its own files. `installer/core.js` checks
everything it reads: file paths are limited to the Library entry,
`extensions/crosspoint/` and `fonts/`, it writes only to a folder with
`documents/` and `system/`, and every download is checked against the
release's SHA-256 before it is written and read back after. It never
deletes anything.

`tools/site.py` builds the site from a release zip (`files/`,
`manifest.json` and the zip). `.github/workflows/pages.yml` publishes it to
GitHub Pages; the release workflow calls it after each release while the
repository variable `PAGES_ENABLED` is `true` (it is), and it can be run by
hand for any release. The page is at https://kindle.dyad.ink/.
`tests/installer/e2e.py` runs the page
end to end in Chromium (local only; its header has the commands).

## The original Kindle port

This repository continues
[chamnit/crosspoint-kindle](https://github.com/chamnit/crosspoint-kindle),
the original Kindle port, from its v0.3.2 (`a19dcf8`). It is the git remote
`upstream`. Its issue numbers in these docs (#5, #9, #10) are issues there.

To see what it has gained since:

```sh
git fetch upstream
git log --oneline main..upstream/main   # commits not in this repository
git cherry -v main upstream/main        # "-" = the same change is already here
```

Commits brought over are adapted rather than cherry-picked, so `git cherry`
still lists them with `+`. The commit that brings them over names each
upstream commit and says what was taken, changed or skipped.

From upstream through `9559ab7` (v0.3.4 and the device report), we took
Samuele Ceol's `276852d` with its captured touch frames and adapted the
[Kindle 10th-generation notes](models.md#kindle-10th-gen-2019-jaeger).

From upstream v0.3.3 (`02179e7`):

- Taken: `be4b0c6` (the `writev()` fix, with its test and CI check),
  `ceb7360` (the wait on the web server's threads; a pipe here, not an
  eventfd, so the host tests build on macOS), `075a5ab` (Kindle 7th gen
  notes).
- Adapted: `0f48ffa`, only the part that counts one power press reported by
  two devices once; `73e2a09`, the KOReader-style mode, here an option
  (`CPK_KINDLE_MODE=koreader`) and not the default (`e048c6b` made it the
  default upstream).
- Skipped: the `/tmp` start-up log, the exit watchdog, the freezer group and
  touch sharing (`ef11efc`, `0e203fd`, `75f815c`, `18733fa`, `2f8d82c`,
  `acaa2a7`: theories the `writev()` fix replaced, or reverted upstream),
  and the firmware 2.1.0 bump `16d4b8d` (already here at the same
  revision).
- Not named there: `17f0525` (small review items, launcher tests in CI) and
  `7a10466` (README text for the KOReader-style default).
