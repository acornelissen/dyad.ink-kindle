# Kindle models

Facts per model for the port, from `crosspoint --probe` / `bin/probe.sh`
(KUAL "Probe this Kindle", scriptlet "CrossPoint Probe").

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
| Kindle UI | `cvm` (paused by the launcher) | no `cvm`: `KPPMainApp` draws through `Xorg`; `awesome` (window manager, paused like KOReader does on 5.19.4), `pillowd`, `JunoStatusBarDriver` (statusbar job, stopped). `Xorg` reads touch, pen and accelerometer; `WetInkHandler` reads the raw pen and draws ink into fb0 |
| Waveforms | GL16, GC16 | MTK; FBInk reports eclipse (night) waveforms, `can_wait_for_submission` |

## Oasis 3 (10th gen, Stinger): bare system

Facts measured on a unit running an Alpine Linux 3.25 chroot with no Amazon
userspace (no powerd, lipc, cvm, X, `eips`), kernel 4.1.15-lab126; CrossPoint
runs there through `bin/crosspoint-bare.sh` (no Kindle framework mode
tested). i.MX7D, Cortex-A7, 494 MB RAM. On the device: touch, the page keys
and the power key work; sleep is a soft sleep (sleep screen, CPU idle)
unless suspend is turned on (below). Power-key sleep and wake through
`CPK_SUSPEND_CMD` work (a 17 s sleep, woken by one press). The cover's
edge mode and the two light channels are not yet run on the device.

- Display: `mxc_epdc_v2_fb`, 1264 x 1680 portrait, 8 bpp, stride 1280,
  rota 0. FBInk: "Oasis 3", platform Zelda (from `/proc/usid`). Default zoom
  works out to 145% (drawing 1152 x 867, the PW3's layout, bigger).
- Input: `gpio-keys` = the page-turn buttons, KEY_PAGEUP (104) and
  KEY_PAGEDOWN (109), held by CrossPoint and mapped to previous / next page
  (`CPK_PAGE_KEYS_SWAP=1` reverses them); `cyttsp5_mt` touch (multitouch);
  `30370000.snvs:snvs-powerkey` and `max77796-key` both report KEY_POWER
  (which one the button uses is not confirmed; both are read);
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
  button). CrossPoint never writes the sensor's files. Not yet run on the
  device (emulated only; the values may be dead in bare mode).
- Cover: `hall_sensor_disp` (`/dev/input/event2`), EV_SW only, switch bits
  `1` (SW_LID); interrupt `gpio-mxc 22 Edge`. No sysfs `hall_detect` (the
  sysfs search finds nothing), so CrossPoint reads this device, found by
  capability (EV_SW with SW_LID), never grabbed. Measured: one event per
  physical close and per open while awake, but the state is not
  trustworthy: a change while suspended is not reflected (afterwards it
  read "closed" with the cover open, and the next real close arrived as
  "open"), and the value for "open" was 0 on one run and 1 on another.
  Opening the cover wakes the SoC from suspend, and that wake shows up as
  power key down/up events, with the state still "closed". So CrossPoint
  uses edge mode by default: any SW_LID event while awake = closed, sleep;
  any event while asleep = wake; the value and `EVIOCGSW` are never used.
  An event less than 1 s after one that counted, or after a wake, is bounce
  and ignored. A close in the 3 s after a wake (when power presses are
  ignored) still sleeps: the device stays open across the wake restart, and
  the press is held until the firmware takes it (it ignores sleep for 2 s
  after start-up). `CPK_COVER_LEVEL=1` uses the reported state instead (for
  a model whose switch tells the truth; SW_LID 1 = closed,
  `CPK_COVER_INVERT=1` reverses it, and only matters in that mode).
- Cover GPIO: the sensor's line is GPIO 54 (bank 2 at 30210000, line 22;
  device tree `int-gpios = <&gpio2 22 0>`). The driver does not request it,
  so it exports (`direction` reads `in`), and
  `/sys/class/gpio/gpio54/value` tracks the real cover at all times, 0 open,
  1 closed, also across the closes and opens the input device dropped;
  wake on open still works with it exported. On a bare system CrossPoint
  reads this line by default (exporting it if needed) instead of the input
  device's edge mode, which slept on every second open.
- Front light, each channel lit alone: `max77796-bl` (0..4095) = white,
  even at every level from 1 up; `lm3697-bl1` (0..2047) = amber, nothing
  visible below 256; `lm3697-bl0` (0..2047) = no visible light alone, and
  the light was uneven while it was in use. Mixes (white 1024 + amber 1024,
  white 256 + amber 2047) look good. Bare system, FBInk "Oasis 3": brightness
  drives `max77796-bl` (1..100% on an exponential curve from 1 to 4095),
  warmth drives `lm3697-bl1` (0 = off, 1..100% exponential from 256 to
  2047), light off sets both to 0, and `lm3697-bl0` is set to 0 once at
  start. The firmware's warmth slider shows because there is an amber
  channel. `CPK_LIGHT_SYSFS` overrides the white folder(s),
  `CPK_LIGHT_WARM_SYSFS` the amber one(s); each must be
  `/sys/class/backlight/<name>` with `brightness` and `max_brightness`.
- Battery: `/sys/class/power_supply/max77796-battery/capacity` (already in
  the battery search).
- Sleep: `/sys/power/state` mem works, RTC wake works. Wi-Fi must be down
  before a suspend and brought back after (or it loses its address and
  route); that is managed outside CrossPoint. On a bare system CrossPoint
  suspends only when told to: `CPK_SUSPEND_CMD=/abs/path` (environment
  only, never crosspoint.conf) runs that root-owned program for each sleep
  (no shell, argv[0] only, stdin /dev/null, environment `PATH` only) and
  waits; exit 0 = slept and woke, anything else = soft sleep. It is refused
  unless it is an absolute path to an executable regular file owned by root
  (or the user CrossPoint runs as) and not group- or world-writable.
  `CPK_SUSPEND=1` instead writes `mem` itself (Wi-Fi must already be down).
  After the program returns: a power press or a cover event wakes; with
  neither (a timer) it suspends again if the cover started this sleep, at
  most once every 10 s, on the sleep screen in between; otherwise it wakes.
  With the cover GPIO line (the default when bare): the button and the
  cover opening both wake through the power-key circuit (`key=1` in the
  `resumed after` line), so any resume without a key press suspends again
  ("no key press: unexplained wake, suspending again"), whatever the cover
  reads and whatever started the sleep, except a cover sleep that resumes
  with the cover open (a missed key event).
  The kernel's suspended time (`CLOCK_BOOTTIME` - `CLOCK_MONOTONIC`) read 2-3
  s for a 17 s sleep timed by the suspend script, so the log reports the
  wall clock across the program and prints all clocks on one line
  (`CPK_SUSPEND_CMD took ...`); only the log uses it.

## Paperwhite 2 (6th gen, Pinot): first report

From a user's issue with v0.1.0 (stock firmware, kernel 3.0.35-lab126,
KUAL): the launcher, FBInk detection and cleanup all work; v0.1.0 then
stopped because the panel (758 x 1024, 212 ppi) was not the PW3's fixed
size. The run-time panel size made for the Scribe removes that check. Same
SoC, kernel and PMIC (MAX77696) as the PW3; the reporter gives
`/sys/class/backlight/max77696-bl/` and
`/sys/class/power_supply/max77696-battery/` (now in the battery search).
Default zoom works out to 100% (212 ppi is close to CrossPoint's design).
Not yet known: touch device, cover sensor, memory headroom (256 MB RAM).

v0.2.0 on the PW2 (second report): the app works. Launched from a Library
scriptlet, exiting showed "Application Error" (not from KUAL): the scriptlet
runner closed at once because the launcher detached, so the Kindle's switch
back to the Library overlapped the cvm pause. Fixed by running scriptlet
launches in the foreground. The light was off while CrossPoint ran: its own
light setting starts off; now the first run starts from the Kindle's level.

## Paperwhite 2: second report (v0.2.1/v0.3.0)

Starts and exits cleanly (the scriptlet "Application Error" is gone), but
the front light went off while CrossPoint ran and came back at exit:
CrossPoint applied its own saved light setting (off), and v0.2.1 copied the
Kindle's level only on the first run after updating. Since then the light
is shared on every launch (KindleSettings.cpp, CPK_KINDLE_LIGHT /
CPK_KINDLE_LIGHT_MAX) and the launcher no longer restores the old level.

## Kindle (8th gen, 2016, "Basic 2", Eanab/Heisenberg): first report

From [issue #5](https://github.com/chamnit/crosspoint-kindle/issues/5) (firmware 5.16.2.1.1, KUAL, v0.3.0): starts, touch, Back,
reading, images and Wi-Fi transfer by IP work. FBInk: "Basic 2", 600 x 800,
167 ppi, i.MX6 SoloLite, `mxc_epdc_fb`, stride 608, rota 3; default zoom 100%.

- Only one input device: `zforce2` multitouch (x 0..599, y 0..799). **No
  power button device**: powerd reads the button from the PMIC (bd7181x), so
  "Sleep button doesn't do anything" (log: `no power key device found`; the
  launcher's preventScreenSaver had turned powerd's handling off). Since
  then: with no power key device, CrossPoint sets preventScreenSaver 0 so
  powerd's own screensaver and sleep run; the launcher's outOfScreenSaver
  watcher makes CrossPoint redraw on wake, and it now logs every powerd
  event (`[powerd] ...`) to confirm this on the device. powerd then owns
  all sleep on this model: the cover too (CrossPoint stops polling the hall
  sensor, which powerd also watches), CrossPoint's auto-sleep presses
  powerd's virtual button (`powerButton`), CrossPoint resets powerd's idle
  timer (`touchScreenSaverTimeout`) while touched, since it grabs the
  touchscreen, and ignores touches between goingToScreenSaver (SIGUSR2) and
  outOfScreenSaver (SIGUSR1).
- Second test (firmware 5.16.2.1.1, WinterBreak, Library scriptlet, v0.3.1):
  the button still did nothing and auto-sleep failed
  (`lipc-set-prop -i com.lab126.powerd powerButton 1` exit 15). Found on the
  device, in order: the powerd watcher logged nothing (a piped
  `lipc-wait-event -m` buffers its output; now one call per event);
  preventScreenSaver did go to 0; with cvm paused, presses changed nothing
  (powerd stayed `active`, no events), so the button reaches powerd only
  through the framework; with nothing paused the button worked but the
  Kindle UI repainted over part of the page on wake; with only `awesome`
  paused the button worked and no Kindle lock screen appeared. The launcher
  now chooses that (`wm`) when no input device has KEY_POWER, and
  CrossPoint turns goingToScreenSaver into a power press, so its own sleep
  screen shows (tested: book cover and default), then wakes on the next
  press with one refresh. Auto-sleep and the cover not yet tested here.
- No front light (no `/sys/class/backlight`, powerd has no flIntensity):
  the light controls are now hidden.
- Battery `bd7181x_bat`; cover `/sys/devices/platform/heisenberg_hall.0/hall_detect` (no cover to test).
- `crosspoint.local` did not resolve: the port's mDNS (`src/ESPmDNS.h`) was
  the simulator's no-op, on every Kindle. Now a small responder
  (`src/KindleMdns.cpp`, v0.3.1).

## Scribe: changes made for it

- Panel size from FBInk at startup (`KindleScreen` `panelSize`); the
  compile-time maximums (`EInkDisplay::DISPLAY_*`) are now the Scribe's
  2480 x 1860. The default zoom scales with the panel width: 200% (the cap)
  on the Scribe, so the firmware draws 1240 x 930, close to the PW3's
  1152 x 853 layout. (At 125% it drew 1984 x 1488: text and tap targets too
  small on the first device test.)
- Touch device choice prefers multitouch, and skips the accelerometer and pen
  digitizers (`classifyDevice`, unit-tested with the Scribe's devices).
- Pen devices are grabbed while CrossPoint runs, so `WetInkHandler` cannot draw
  ink over it. The pen is not an input yet.
- Battery `bd71827_bat`, cover `/sys/devices/platform/*hall*/hall_detect`.
- Launcher: no `cvm` is normal on this firmware; `awesome`, pillow and the
  statusbar job are handled as on the PW3.

Image sizes follow the firmware's rules (natural pixel size unless the book's
CSS says otherwise), so on the larger page low-resolution images a book
stretches to full width look large and others look small; this is expected.

Rotation: native fb rotation 3 when upright, 1 when upside down. Started
upside down, the display turns CrossPoint's image but the touch panel does
not, so `touchQuirks` flips both touch axes at rota 1 on MediaTek (v0.2.1).

Confirmed on the device since: light, sleep and wake (power button and
cover; 1 = closed, as on the PW3), Wi-Fi, battery level. Not done: the pen
as input, palm rejection (`ABS_MT_TOOL_TYPE` is not read).

## Paperwhite 4 (10th gen, 2018, Moonshine): first report ([issue #10](https://github.com/chamnit/crosspoint-kindle/issues/10))

- Firmware 5.18.1, KUAL, i.MX6SLL, kernel 4.1.15-lab126. FBInk: 1072x1448,
  stride 1088, 8 bpp, rota 3.
- Power key: `/dev/input/event0` (`20cc000.snvs:snvs-powerkey`). Touch:
  `/dev/input/event2` (`goodix-ts`), multitouch, x 0..1072, y 0..1448 (seen
  under Inkwell, an Alpine Linux on the same Kindle).
- v0.3.1 started from the stock UI froze after logging the power key, before
  the next line (the power key grab test, then the touch device). Under
  Inkwell the same binary ran normally. Recovery took a 20-40 s power-button
  hold.
- Changes: no grab test on the power key; each input device is logged before
  it is opened; the launcher's start-up watchdog restores the Kindle UI if no
  first frame shows within 45 s. Not yet retested on the device.
- Cause, as found by the upstream port
  ([`be4b0c6`](https://github.com/chamnit/crosspoint-kindle/commit/be4b0c6)): the kernel's FUSE write bug
  (CVE-2015-8785, fixed in Linux 4.4). An unbuffered log line written to
  `/mnt/us` with an empty first `writev()` segment can loop in the kernel,
  and all five PW4 stops came right before such a line. This port now
  writes log lines without empty segments (`src/KindleStdioWrite.c`). The
  earlier theories (power key grab test, touchscreen release, freezer
  group) are not the cause. Not yet confirmed on a Paperwhite 4.

## Kindle (7th gen, 2014, "Basic", KT2): first report ([issue #9](https://github.com/chamnit/crosspoint-kindle/issues/9))

- Firmware 5.12.2.2, Library scriptlet. No front light, no cover sensor.
- Works: start, taps, Back, reading (tap and swipe), images, power button
  sleep and wake, Wi-Fi transfer, exit.
- Light controls showed although there is no light: the presence check only
  looked for `/sys/class/backlight`. Now the launcher also asks powerd
  (`flMaxIntensity`); no positive number means no light.
- Renaming a file in the Wi-Fi page failed. Reproduced under qemu: the page
  sends rename, new folder and move as multipart form data, and the port's
  web server read multipart text fields only on the upload route (400
  "Missing path or new name"). Fixed for all models.
- Probe and logs (uploaded later) confirm both causes:
  - `/sys/class/backlight/max77696-bl` exists (max_brightness 4095), while
    powerd answers `lipcErrNoSuchProperty` for flIntensity and
    flMaxIntensity. The launcher's check sets `CPK_KINDLE_NO_LIGHT=1`.
  - The "crash" was the failed rename: `POST /rename` logged no result
    (the missing-argument 400 is not logged), and CrossPoint kept running;
    the user left the transfer page 16 s later.
- Device: Freescale i.MX6SoloLite (Wario board, Bourbon), firmware 5.12.2.2,
  kernel 3.0.35, 600x800 at 167 dpi, 8 bpp, rota 3; 254 MB RAM. Power key
  `event0` (`max77696-onkey`), touch `event1` (`zforce2`, multitouch
  0..599 x 0..799). Battery `max77696-battery`. A `wario_hall0/hall_detect`
  file exists (reads 0) though the reporter says there is no cover sensor.
  cvm and awesome both run; the launcher pauses both (power key found).
- Also seen: a 3300x2550 PNG did not open (firmware limit of 8 megapixels per
  image, the same on the ESP32); the CPU ran at 50-65% while the Wi-Fi page
  was open (2% when idle). The main loop now waits for the web server's
  threads on that page instead of spinning (from upstream `ceb7360`).
- These facts come from the upstream port's issue
  ([`075a5ab`](https://github.com/chamnit/crosspoint-kindle/commit/075a5ab)).

## Regression check on the PW3 and Scribe (build 097536b)

After the 8th gen sleep work ([PR #8](https://github.com/chamnit/crosspoint-kindle/pull/8)) and the [#9](https://github.com/chamnit/crosspoint-kindle/issues/9)/[#10](https://github.com/chamnit/crosspoint-kindle/issues/10) fixes, both owned
devices were checked with the CI build of `097536b`: start (KUAL on the
PW3, Library scriptlet on the Scribe), the "first frame shown" log line, the
light slider, sleep and wake with the power button and the cover, Wi-Fi
transfer (upload, rename, new folder) and exit back to the Kindle UI. All
worked as before; on the PW3 the launcher still pauses cvm (power key
found).
