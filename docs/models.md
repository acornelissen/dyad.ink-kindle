# Kindle models

Facts per model for the port, from `crosspoint --probe` / `bin/probe.sh`
(KUAL "Probe this Kindle", or the "Device Probe" scriptlet, which the zip
puts in `extensions/crosspoint/extras/`; copy it to `documents/` to run it
from the Library), and the test history behind the README's test status
table. Issue and PR numbers (#5, #8, #9, #10) are in the original port,
[chamnit/crosspoint-kindle](https://github.com/chamnit/crosspoint-kindle).

- [Paperwhite 3 and Scribe](#paperwhite-3-and-scribe)
- [Oasis 3 (10th gen, Stinger): bare system](#oasis-3-10th-gen-stinger-bare-system)
- [Kindle (10th gen, 2019, Jaeger)](#kindle-10th-gen-2019-jaeger)
- [Paperwhite 4 (10th gen, 2018, Moonshine)](#paperwhite-4-10th-gen-2018-moonshine)
- [Kindle (8th gen, 2016, "Basic 2", Eanab/Heisenberg)](#kindle-8th-gen-2016-basic-2-eanabheisenberg)
- [Kindle (7th gen, 2014, "Basic", KT2)](#kindle-7th-gen-2014-basic-kt2)
- [Paperwhite 2 (6th gen, Pinot)](#paperwhite-2-6th-gen-pinot)
- [Regression check on the PW3 and Scribe (history)](#regression-check-on-the-pw3-and-scribe-history)

## Paperwhite 3 and Scribe

| | Paperwhite 3 (7th gen) | Scribe (1st gen) |
| --- | --- | --- |
| Status | Supported, tested | Supported, tested: reading, touch, light, sleep and wake (button and cover), Wi-Fi, battery |
| Firmware tested | 5.x, KUAL jailbreak | 5.19.4, hdnext jailbreak (KPM, scriptlets, no KUAL) |
| SoC / userland | i.MX6SL, Cortex-A9 / armel | MediaTek, Cortex-A53 (`0xd03`) in 32-bit / armhf |
| RAM | 512 MB | 1 GB (about 550 MB available with the UI running) |
| FBInk name | PW3 | Scribe, codename Barolo, platform Bellatrix3, id `0x874` |
| Panel (portrait) | 1072 x 1448, 300 ppi | 1860 x 2480, 300 ppi |
| Framebuffer | 8 bpp | `hwtcon_v2`, 8 bpp, stride 1872 (rows padded), rota 3, virtual 1872 x 4960 |
| Touch | multitouch | `pt_mt`, 2 slots, x 0..1859, y 0..2479 (panel pixels, no swap or mirror), `ABS_MT_TOOL_TYPE`, no `BTN_TOUCH` |
| Pen | none | `WacomDigitizer` (raw, x 0..15624, y 0..20832) and `stylus-custom` (panel pixels); pressure 0..4095, tilt, keys 320 321 330 331 332 |
| Other ABS devices | none | `kx132-accel` (ABS_X/ABS_Y): must not be taken for touch |
| Power key | KEY_POWER | `bd71828-pwrkey`, KEY_POWER (116) |
| Battery | `wario_battery0/battery_capacity` | `/sys/class/power_supply/bd71827_bat/capacity` |
| Front light | powerd `flIntensity` 0..24 | powerd `flIntensity` 0..24 (sysfs `fp9966-bl0`, `fp9966-bl1`, 0..2047) |
| Cover | `wario_hall0/hall_detect` | `/sys/devices/platform/eink_hall/hall_detect` (1 = closed) |
| Sleep | `/sys/power/state` mem | `/sys/power/state`: `freeze mem` |
| Kernel | 3.0.35: has the FUSE `writev()` bug (CVE-2015-8785; see [Paperwhite 4](#paperwhite-4-10th-gen-2018-moonshine)) | 4.9: has the fix |
| Kindle UI | `cvm` (paused by the launcher) | no `cvm`: `KPPMainApp` draws through `Xorg`; `awesome` (window manager, paused like KOReader does on 5.19.4), `pillowd`, `JunoStatusBarDriver` (statusbar job, stopped). `Xorg` reads touch, pen and accelerometer; `WetInkHandler` reads the raw pen and draws ink into fb0 |
| Waveforms | GL16, GC16 | MTK; FBInk reports eclipse (night) waveforms, `can_wait_for_submission` |

### Scribe: what changed for it

- Panel size from FBInk at startup (`KindleScreen` `panelSize`); the
  compile-time maximums (`EInkDisplay::DISPLAY_*`) are the Scribe's
  2480 x 1860. The default zoom scales with the panel width: 200% (the cap)
  on the Scribe, so the firmware draws 1240 x 930, close to the PW3's
  1152 x 853 layout. (At 125% it drew 1984 x 1488: text and tap targets were
  too small on the first device test.)
- Touch device choice prefers multitouch, and skips the accelerometer and pen
  digitizers (`classifyDevice`, unit-tested with the Scribe's devices).
- Pen devices are grabbed while CrossPoint runs, so `WetInkHandler` cannot draw
  ink over it. The pen is not an input yet.
- Battery `bd71827_bat`, cover `/sys/devices/platform/*hall*/hall_detect`.
- Launcher: no `cvm` is normal on this firmware; `awesome`, pillow and the
  statusbar job are handled as on the PW3.
- Rotation: native fb rotation 3 when upright, 1 when upside down. Started
  upside down, the display turns CrossPoint's image but the touch panel does
  not, so `touchQuirks` flips both touch axes at rota 1 on MediaTek (v0.2.1).

Image sizes follow the firmware's rules (natural pixel size unless the book's
CSS says otherwise), so on the larger page low-resolution images a book
stretches to full width look large and others look small; this is expected.

Confirmed on the device: light, sleep and wake (power button and cover;
1 = closed, as on the PW3), Wi-Fi, battery level. Not done: the pen as
input, palm rejection (`ABS_MT_TOOL_TYPE` is not read).

## Oasis 3 (10th gen, Stinger): bare system

Facts measured on a unit running an Alpine Linux 3.25 chroot with no Amazon
userspace (no powerd, lipc, cvm, X, `eips`), kernel 4.1.15-lab126 (which has
the FUSE `writev()` bug, see [Paperwhite 4](#paperwhite-4-10th-gen-2018-moonshine)).
CrossPoint runs there through `bin/crosspoint-bare.sh`; the Kindle framework
mode is not tested on this model. i.MX7D, Cortex-A7, 494 MB RAM. On the
device: touch, the page keys and the power key work; sleep is a soft sleep
(sleep screen, CPU idle) unless suspend is turned on (below). Power-key
sleep and wake through `CPK_SUSPEND_CMD` work (a 17 s sleep, woken by one
press). The auto flip and the white and amber light work on the device
(confirmed 2026-12-23).

On 2026-12-25 the v0.4.3 candidate (`7dfbf3b`) restarted through the bare
launcher and displayed its first frame. The running binary matched the
local build by SHA-256.

- Display: `mxc_epdc_v2_fb`, 1264 x 1680 portrait, 8 bpp, stride 1280,
  rota 0. FBInk: "Oasis 3", platform Zelda (from `/proc/usid`). Default zoom
  works out to 145% (drawing 1152 x 867, the PW3's layout, bigger).
- Input: `gpio-keys` = the page-turn buttons, KEY_PAGEUP (104) and
  KEY_PAGEDOWN (109), held by CrossPoint and mapped to previous / next page
  (`CPK_PAGE_KEYS_SWAP=1` reverses them); `cyttsp5_mt` touch (multitouch);
  `30370000.snvs:snvs-powerkey` and `max77796-key` both report KEY_POWER
  (both are read; one press reported by both counts once);
  `hall_sensor_disp` cover; `bma2x2` accelerometer.
- Accelerometer (`bma2x2`, Bosch): its input device's sysfs `value`
  (`/sys/devices/virtual/input/input6/value` on the unit measured; the
  number may differ, so CrossPoint finds it by `name`) reads "x y z", about
  1024 per g, live even with `enable` = 0 (read under the stock system).
  Measured: buttons on the right, held to read: y = +780..+850 (z
  550..640); turned round, buttons on the left: y = -915..-935 (z
  470..540); flat, screen up: y about -10, z about 1025. Bare auto flip
  (`src/KindleFlip.h`, `CPK_AUTO_FLIP`): y >= +400 normal, y <= -400 turned
  round, else no change; two readings in a row, twice a second while awake.
  Turned round, the frame is sent turned by 180 degrees, touches are turned
  back before the panel mapping, and KEY_PAGEUP becomes next (the lower
  button). CrossPoint never writes the sensor's files. Works on the device
  in bare mode.
- Cover GPIO (the default on a bare system): the hall sensor's line is
  GPIO 54 (bank 2 at 30210000, line 22; device tree
  `int-gpios = <&gpio2 22 0>`). The driver does not request it, so it
  exports (`direction` reads `in`), and `/sys/class/gpio/gpio54/value`
  tracks the real cover at all times, 0 open, 1 closed, also across the
  closes and opens the input device dropped; wake on open still works with
  it exported. CrossPoint reads this line (exporting it if needed).
- Cover input device (the fallback, `CPK_COVER_GPIO=off`):
  `hall_sensor_disp` (`/dev/input/event2`), EV_SW only, switch bits `1`
  (SW_LID); interrupt `gpio-mxc 22 Edge`. No sysfs `hall_detect`. Found by
  capability (EV_SW with SW_LID), never grabbed. Measured: one event per
  physical close and per open while awake, but the state is not
  trustworthy: a change while suspended is not reflected, and the value for
  "open" was 0 on one run and 1 on another. Opening the cover wakes the SoC
  from suspend, and that wake shows up as power key down/up events. So this
  device is read in edge mode: any SW_LID event while awake = closed, sleep;
  any event while asleep = wake; an event less than 1 s after one that
  counted, or after a wake, is ignored. Edge mode still slept on every
  second open on the device, which is why the GPIO line replaced it.
  `CPK_COVER_LEVEL=1` uses the reported state instead (for a model whose
  switch tells the truth; `CPK_COVER_INVERT=1` reverses it).
- Front light, each channel lit alone: `max77796-bl` (0..4095) = white,
  even at every level from 1 up; `lm3697-bl1` (0..2047) = amber, its chip
  exponential: 64 and below show nothing, 256 shows only in the dark and was
  reported uneven, 1024 and up are even; `lm3697-bl0` (0..2047) = no visible
  light. Bare system, FBInk "Oasis 3" (`src/KindleLight.h`): brightness is
  how much light (1..100% on an exponential curve), warmth cross-fades it
  from white to amber (0 = all white, 100 = amber only), amber never below
  512, light off sets both to 0, and `lm3697-bl0` is set to 0 once at
  start. The firmware's warmth slider shows because there is an amber
  channel. `CPK_LIGHT_SYSFS` overrides the white folder(s),
  `CPK_LIGHT_WARM_SYSFS` the amber one(s); each must be
  `/sys/class/backlight/<name>` with `brightness` and `max_brightness`.
  Brightness and warmth work on the device.
- Battery: `/sys/class/power_supply/max77796-battery/capacity` (already in
  the battery search); with no powerd, CrossPoint watches it itself.
- Sleep: `/sys/power/state` mem works, RTC wake works. Wi-Fi must be down
  before a suspend and brought back after (or it loses its address and
  route); the suspend program does that, outside CrossPoint. On a bare
  system CrossPoint suspends only when told to: `CPK_SUSPEND_CMD=/abs/path`
  (environment only) runs that root-owned program for each sleep and waits;
  exit 0 = slept and woke, anything else = soft sleep. `CPK_SUSPEND=1`
  instead writes `mem` itself (Wi-Fi must already be down). The button and
  the cover opening both wake through the power-key circuit (`key=1` in the
  `resumed after` line), so with the GPIO cover any resume without a key
  press suspends again ("no key press: unexplained wake, suspending
  again"), at most once every 10 s, except a cover sleep that resumes with
  the cover open (a missed key event).
- Clocks: the kernel's suspended time (`CLOCK_BOOTTIME` -
  `CLOCK_MONOTONIC`) read 2-3 s for a 17 s sleep timed by the suspend
  script, so the log reports the wall clock across the program and prints
  all clocks on one line (`CPK_SUSPEND_CMD took ...`); only the log uses it.

## Kindle (10th gen, 2019, Jaeger)

The [original port's report](https://github.com/chamnit/crosspoint-kindle/issues/16)
covers firmware 5.18.1 and the Library scriptlet. Reading, images, light,
power-button sleep, Wi-Fi transfer and exit worked on upstream v0.3.4.
The panel is 600 × 800 at 167 ppi. The probe found two power-key devices
and no hall sensor.

The cyttsp5 touchscreen sends a list of contacts each frame, separated
by `SYN_MT_REPORT`. Earlier builds treated both fingers as one, so a
two-finger tap could not open Home. The fix passed on the original port.
In a book you can also open the reader menu and choose Go home.

## Paperwhite 4 (10th gen, 2018, Moonshine)

Status: froze at start (issue #10); the cause is now known and worked
around, not yet confirmed on a Paperwhite 4.

- Firmware 5.18.1, KUAL, i.MX6SLL, kernel 4.1.15-lab126. FBInk: 1072x1448,
  stride 1088, 8 bpp, rota 3.
- Power key: `/dev/input/event0` (`20cc000.snvs:snvs-powerkey`). Touch:
  `/dev/input/event2` (`goodix-ts`), multitouch, x 0..1072, y 0..1448 (seen
  under Inkwell, an Alpine Linux on the same Kindle).
- Cause, found by the original port
  ([`be4b0c6`](https://github.com/chamnit/crosspoint-kindle/commit/be4b0c6)):
  the kernel's FUSE write bug (CVE-2015-8785, fixed in Linux 4.4). musl
  writes each line to an unbuffered stream such as stderr as a `writev()`
  whose first segment is empty; when the next segment's memory is not yet
  mapped, the write to `/mnt/us` loops in the kernel, where not even
  SIGKILL ends it. All five PW4 stops came right before a log line printed
  for the first time. This port writes without empty segments
  (`src/KindleStdioWrite.c`, v0.4.2; `tests/kindle_stdio_test.c`, and a
  CI check that log lines go out as plain `write()`).
- History: v0.3.1 started from the stock UI froze after logging the power
  key; under Inkwell the same binary ran normally, and recovery took a
  20-40 s power-button hold. The theories followed at the time (the power
  key grab test, the touchscreen, Xorg, a freezer group) were wrong. Their
  changes that stay are harmless: no grab test on the power key, each input
  device logged before it is opened, and the launcher's start-up watchdog.

## Kindle (8th gen, 2016, "Basic 2", Eanab/Heisenberg)

From [issue #5](https://github.com/chamnit/crosspoint-kindle/issues/5)
(firmware 5.16.2.1.1, KUAL or Library scriptlet): starts, touch, Back,
reading, images, Wi-Fi transfer and the power button with CrossPoint's own
sleep screen work. FBInk: "Basic 2", 600 x 800, 167 ppi, i.MX6 SoloLite,
`mxc_epdc_fb`, stride 608, rota 3; default zoom 100%.

- Only one input device: `zforce2` multitouch (x 0..599, y 0..799). No
  power button device: powerd reads the button from the PMIC (bd7181x), and
  the button reaches powerd only through the framework (`cvm`).
- So powerd owns all sleep on this model. The launcher pauses only
  `awesome` (`CPK_PAUSE_KINDLE_UI=wm`, chosen when no input device has
  KEY_POWER) and CrossPoint sets `preventScreenSaver` back to 0. powerd's
  goingToScreenSaver becomes a power press, so CrossPoint's own sleep screen
  shows (tested: book cover and default), and outOfScreenSaver makes it
  redraw with one refresh. CrossPoint leaves the cover to powerd, sends its
  own sleep requests to powerd (`powerButton`), resets powerd's idle timer
  (`touchScreenSaverTimeout`) while touched or while a keep-awake screen is
  in use, and ignores touches while the screensaver shows.
  `CPK_KINDLE_MODE=koreader` gives every Kindle this arrangement.
- No front light (no `/sys/class/backlight`, powerd has no flIntensity):
  the light controls are hidden.
- Battery `bd7181x_bat`; cover `/sys/devices/platform/heisenberg_hall.0/hall_detect` (no cover to test).
- Not yet tested here: auto-sleep and the cover.
- History: the first test (v0.3.0) had a dead power button (the launcher's
  `preventScreenSaver` had turned powerd's handling off) and no
  `crosspoint.local` (mDNS was the simulator's no-op; now
  `src/KindleMdns.cpp`, v0.3.1). The second (WinterBreak, v0.3.1) found, in
  order: the powerd watcher logged nothing (a piped `lipc-wait-event -m`
  buffers its output; now one call per event); with `cvm` paused, presses
  changed nothing; with nothing paused the Kindle UI repainted over the page
  on wake; with only `awesome` paused the button worked and no Kindle lock
  screen appeared. That last arrangement shipped in v0.3.2
  ([PR #8](https://github.com/chamnit/crosspoint-kindle/pull/8)).

## Kindle (7th gen, 2014, "Basic", KT2)

From [issue #9](https://github.com/chamnit/crosspoint-kindle/issues/9)
(firmware 5.12.2.2, Library scriptlet). No front light, no cover sensor.
These facts come from the original port
([`075a5ab`](https://github.com/chamnit/crosspoint-kindle/commit/075a5ab)).

- Device: Freescale i.MX6SoloLite (Wario board, Bourbon), kernel 3.0.35,
  600x800 at 167 dpi, 8 bpp, rota 3; 254 MB RAM. Power key `event0`
  (`max77696-onkey`), touch `event1` (`zforce2`, multitouch 0..599 x
  0..799). Battery `max77696-battery`. A `wario_hall0/hall_detect` file
  exists (reads 0) though the reporter says there is no cover sensor.
  `cvm` and `awesome` both run; the launcher pauses both (power key found).
- Works: start, taps, Back, reading (tap and swipe), images, power button
  sleep and wake, Wi-Fi transfer, exit.
- Fixed in v0.3.2, causes confirmed from the probe and logs:
  - Light controls showed although there is no light:
    `/sys/class/backlight/max77696-bl` exists (max_brightness 4095), while
    powerd answers `lipcErrNoSuchProperty` for flIntensity and
    flMaxIntensity. The launcher now asks powerd; no positive
    `flMaxIntensity` sets `CPK_KINDLE_NO_LIGHT=1`.
  - Renaming a file in the Wi-Fi page failed (the reported "crash";
    CrossPoint kept running): the page sends rename, new folder and move as
    multipart form data, and the port's web server read multipart text
    fields only on the upload route. Fixed for all models.
- Also seen: a 3300x2550 PNG did not open (firmware limit of 8 megapixels
  per image, the same on the ESP32); the CPU ran at 50-65% while the Wi-Fi
  page was open (2% when idle). The main loop now waits for the web server's
  threads on that page instead of spinning (from upstream `ceb7360`,
  v0.4.2).

## Paperwhite 2 (6th gen, Pinot)

Same SoC, kernel (3.0.35-lab126) and PMIC (MAX77696) as the PW3; panel
758 x 1024, 212 ppi, so the default zoom works out to 100%. Backlight
`/sys/class/backlight/max77696-bl/`, battery
`/sys/class/power_supply/max77696-battery/` (in the battery search). Not
yet known: touch device, cover sensor, memory headroom (256 MB RAM). Sleep,
cover and Wi-Fi not yet reported.

History, from user reports:

- v0.1.0 (stock firmware, KUAL): the launcher, FBInk detection and cleanup
  worked, then it stopped because the panel was not the PW3's fixed size.
  The run-time panel size made for the Scribe removed that check.
- v0.2.0: the app works. Exiting from a Library scriptlet showed
  "Application Error": the launcher detached, so the Kindle's switch back
  to the Library overlapped the `cvm` pause. Scriptlet launches now run in
  the foreground.
- v0.2.1/v0.3.0: starts and exits cleanly, but the front light went off
  while CrossPoint ran (it applied its own saved setting, off). Since then
  the Kindle's light is shared on every launch (`KindleSettings.cpp`,
  `CPK_KINDLE_LIGHT` / `CPK_KINDLE_LIGHT_MAX`) and the launcher no longer
  restores the old level at exit.

## Regression check on the PW3 and Scribe (history)

After the 8th gen sleep work
([PR #8](https://github.com/chamnit/crosspoint-kindle/pull/8)) and the
[#9](https://github.com/chamnit/crosspoint-kindle/issues/9)/[#10](https://github.com/chamnit/crosspoint-kindle/issues/10)
fixes, both owned devices were checked with the CI build of `097536b`
(part of v0.3.2): start (KUAL on the PW3, Library scriptlet on the Scribe), the
"first frame shown" log line, the light slider, sleep and wake with the
power button and the cover, Wi-Fi transfer (upload, rename, new folder) and
exit back to the Kindle UI. All worked as before; on the PW3 the launcher
still pauses `cvm` (power key found).
