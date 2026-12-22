# CrossPoint Reader for Kindle

> **Work in progress.** Most things work, but there is more to do. Tested on
> the **Kindle Paperwhite 3** and the **Kindle Scribe (1st gen)**. Every other
> Kindle is untested: if you try one, please
> [report how it went](#reporting-a-test). That is how new models get
> supported.

An unofficial port of [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader)
to jailbroken Kindles. It runs as an app, launched from KUAL or from a
scriptlet in the Kindle's Library, like KOReader. Leave it and you are back
in the normal Kindle UI.

CrossPoint is firmware for small ESP32 e-readers, so it cannot be flashed onto
a Kindle. This port starts from the project's desktop simulator, which already
compiles the firmware as a Linux program. It replaces the simulator's window,
mouse and keyboard with the Kindle's e-ink screen, touchscreen, power button
and cover sensor. Then it cross-compiles everything into one static ARM
binary, the same for every supported Kindle.

**Current version: v0.4.0.** See also [Known limitations](#known-limitations).

## Test status

Kept up to date from test reports.

| Kindle | Status | Notes |
| --- | --- | --- |
| Paperwhite 3 (7th gen, 2015) | ✅ Works | Firmware 5.x, KUAL |
| Scribe (1st gen, 2022) | ✅ Works | Firmware 5.19.4, Library scriptlet. The pen is not used yet |
| Kindle (8th gen, 2016) | ✅ Works | Firmware 5.16.2.1.1, KUAL or Library scriptlet. Reading, touch, images, Wi-Fi transfer (`crosspoint.local` too) and the power button with CrossPoint's own sleep screen work. No front light on this model |
| Paperwhite 2 (6th gen, 2013) | ⚠️ Mostly works | Firmware 5.x, KUAL or Library scriptlet. Starts, reads and exits cleanly. The light went off while CrossPoint ran; the next version shares the Kindle's light. Sleep, cover and Wi-Fi not yet reported |
| Kindle (7th gen, 2014) | ⚠️ Mostly works | Firmware 5.12.2.2, Library scriptlet. Reading, touch, images, power button sleep and Wi-Fi transfer work. No front light, but the light controls still showed. Renaming a file in the Wi-Fi page failed. The next version has changes for both, not yet confirmed on this Kindle |
| Paperwhite 4 (10th gen, 2018) | ❌ Froze at start | Firmware 5.18.1, KUAL. Froze during input setup when started from the stock UI (works under another Linux on the same Kindle). The next version removes the likely cause, logs more, and gives the screen back to the Kindle if start-up hangs |
| Any other Kindle | ❔ Untested | May work: screen size, touch and paths are detected at startup |

Facts per model are in [docs/models.md](docs/models.md).

### Reporting a test

Open a [device report](../../issues/new?template=device-report.yml) (an
issue form). It asks for your model, firmware version and how you start
CrossPoint, a checklist of what worked, and these two files from the
`crosspoint` folder on the Kindle's USB drive:

1. **`crosspoint.log`**: written each time CrossPoint runs. Run one session
   first: open a book, turn a few pages, try the light, sleep and the cover,
   then Home → Power → Exit to Kindle.
2. **`probe.txt`**: in KUAL, **CrossPoint Reader → Probe this Kindle**.
   Without KUAL, copy `CrossPoint Probe.sh` from the zip's
   `extensions/crosspoint/extras` folder (also on the Kindle once installed)
   into the Kindle's `documents` folder and tap **Device Probe** in the
   Library (delete it again afterwards if you like). It only reads facts
   about the device and changes nothing. It keeps only the model part of the
   serial number.

Neither file records personal data (from v0.3.1): CrossPoint leaves Wi-Fi
network names, IP and MAC addresses, host names, user names and login
tokens out of its log (you see `<network>`, `<ip>`, `<user>` and so on in
their place), and the probe does not collect them. Book file names, folders,
titles and authors stay out too (`<path>.epub`, `<book>`). Issues are public, so
look the files over before attaching them anyway.

Photos of anything that looks wrong help too. If CrossPoint gets stuck, hold
the power button for about 40 seconds to restart the Kindle.

## What this port does

A summary of everything changed on top of CrossPoint and its simulator.
[CHANGELOG.md](CHANGELOG.md) has the release history.

**Runs on the Kindle**
- One static ARM binary (Cortex-A9, musl). It runs on both the older
  soft-float and newer hard-float Kindle firmware.
- A KUAL launcher pauses the Kindle UI while CrossPoint runs. It stops the
  status bar (no clock drawn over CrossPoint), keeps the Kindle screensaver
  away, and opens the firewall for file transfer. When CrossPoint exits or
  crashes, it puts all of that back.
- Home ends with **Power**: Sleep, and **Exit to Kindle** (asks first), which
  goes back to the Kindle home screen. A bare system (below) has more rows.

**Screen**
- Draws on the e-ink panel through [FBInk](https://github.com/NiLuJe/FBInk).
  Only the changed rectangle is refreshed.
- Each page goes out as one 16-gray refresh instead of the firmware's
  separate black-and-white and gray passes.
- Zoom: the firmware lays out for ~220 ppi screens and the Paperwhite has
  300 ppi. The UI is drawn smaller and scaled up (default 125%, adjustable).
- Fixed 16-bit buffer offsets that overflowed on the larger panel and
  garbled the logo and book images.

**Touch** (no buttons on the Paperwhite)
- Reads the touchscreen directly and takes it over, so the paused Kindle UI
  never sees CrossPoint's touches.
- Taps and swipes both work, as on stock touch CrossPoint. Page taps always
  work, even if the page-turn setting says "swipe only" (the firmware's
  default).
- Touch zones for the things buttons do on other devices: light (top
  centre), reader menu (bottom centre), Back (left edge in menus).
  Two-finger tap = Home.
- The reader menu starts with **Go home**, then groups its rows under Go to,
  This page, Display and More; rows that open a screen end in "›".
  **Delete book cache** asks first. The toolbar's More panel lists the same
  rows in the same order, without the headings. After a jump (the contents,
  a link, a bookmark, Go to %) the menu offers **Back to previous place**;
  using it is a jump too, so it can take you forward again. **Search** (in
  Go to) finds a word or phrase from the page you are on to the end of the
  book, then from the start; case and accents are ignored. Results list as
  the search finds them (tap anywhere to stop it); tap one to go there. It
  pauses every 20 results ("Find more") and stops at 80.
- Once you have read three pages at your own pace, the status bar shows the
  time left in the chapter after its page count ("12/30 · 8 min"). The pace
  is learned from your forward page turns (quick flicks and long breaks do
  not count) and kept in `.crosspoint/kindle-reader.txt`. **Chapter edge
  mark** (Settings > Reader > Customise status bar, off by default) shows
  your place in the chapter as a small mark down the right edge of the page.
- Tapping a footnote or endnote number shows the note in a sheet at the
  bottom of the page. **Go to note** jumps to it as before (Back to previous
  place returns); **Close**, Back or a tap outside the sheet keeps your
  place. A long note is cut short in the sheet. The same applies to the
  footnote picker in the reader menu. A link that is not a note, or a note
  that cannot be found, jumps as before.

**Power**
- Sleep with the power button or by closing the cover. Wake the same way.
  The sleep screen stays up while the Kindle is in real suspend.
- Wi-Fi is off while CrossPoint runs. It turns on only for File Transfer.
- When idle, CrossPoint waits for input instead of waking 100 times a
  second.
- A once-a-minute power log, plus a matching log for the stock reader, so
  battery use can be compared.

**Books and files**
- The Library and Browse Files skip the Kindle's system folders and the
  jailbreak/KOReader folders. `.txt` and `.md` books show, as on stock
  CrossPoint.
- Battery level from the Kindle's gas gauge. Front light through the
  Kindle's own light control.

**Page buttons (Oasis)**
- The page-turn buttons turn pages (and move through menus). They are found
  by capability, not by model. `CPK_PAGE_KEYS_SWAP=1` swaps them for the
  other hand.
- Bare Oasis 3: turn the Kindle round for the other hand (buttons on the
  left) and everything turns with it, as on the stock reader: the screen
  (every screen, one full refresh), the touch and the buttons (the lower
  one is always the next page). The `bma2x2` accelerometer decides, read
  twice a second while awake: buttons up the right side = normal, turned
  round = flipped, flat or on its side = no change; a change needs two
  readings in a row. CrossPoint starts the right way up (and after a wake),
  and remembers the last state in `.kindle-flip` in its data folder for
  when it starts flat. `CPK_AUTO_FLIP=0` turns it off (environment only,
  never from `crosspoint.conf`). The Reading Orientation setting still works
  on top of it.

**Bare system (no Amazon userspace)**
- `bin/crosspoint-bare.sh` runs CrossPoint on Kindle hardware with no
  Kindle framework, e.g. an Alpine chroot with `/dev`, `/proc` and `/sys`
  from the host (made for the Oasis 3; touch, page keys and power key
  tested there). It pauses and restores nothing. CrossPoint notices the
  missing `lipc` (or `CPK_BARE=1`): the front light is written to sysfs
  (Oasis 3: brightness = white `max77796-bl`, warmth = amber `lm3697-bl1`;
  `CPK_LIGHT_SYSFS` and `CPK_LIGHT_WARM_SYSFS` override them, each a
  `/sys/class/backlight/<name>` folder), nothing calls powerd, and the
  network works as described under "Networking on a bare system" below.
  Sleep keeps the sleep screen up (CPU idle) unless
  told to suspend: `CPK_SUSPEND_CMD=/abs/path` runs a root-owned program
  that takes Wi-Fi down, suspends and brings Wi-Fi back (environment only,
  never from `crosspoint.conf`; exit 0 = slept and woke, anything else =
  stay on the sleep screen), or `CPK_SUSPEND=1` writes `mem` to
  `/sys/power/state` itself.
- Leaving, on a bare system: there is no Kindle UI to go back to. Home →
  Power → **Restart CrossPoint** (asks first) makes CrossPoint close as on an
  exit and start again as a fresh process. Home → Power → **Exit to Kindle**
  (asks first) shows "Restarting into the stock Kindle…" and exits
  with status 10, which `crosspoint-bare.sh` passes on as its own; what
  happens next is up to whatever started it. CrossPoint does not reboot the
  device itself. With `CPK_USB_TRANSFER=1` in the environment (never from
  `crosspoint.conf`), Home > Get books also shows **USB transfer** (asks
  first): CrossPoint shows a last screen and exits with status 12, which the
  launcher passes on. The caller is meant to offer the storage to a computer
  over USB and restart the Kindle on eject; CrossPoint does nothing with USB.
  With `CPK_KINDLE_RESTART=1` in the environment (never from `crosspoint.conf`),
  Power also shows **Restart Kindle** below Restart CrossPoint (asks first:
  "Restart the Kindle?"): CrossPoint shows "Restarting the Kindle…" and exits
  with status 13, which the launcher passes on. The caller is meant to shut the
  Kindle down cleanly and reboot it into CrossPoint; CrossPoint reboots nothing
  itself. Restart CrossPoint (status 11, through the launcher) is unchanged.
  Settings → Connectivity → **Maintenance access** (its last row) shows only
  when `CPK_MAINT_CMD` names a trusted helper.
- Battery, on a bare system (no Amazon power daemon to do it): every 30 s,
  after every wake and while on the sleep screen, CrossPoint reads the
  battery. At 10% or less with no charger it shows "Battery low: N%.
  Connect the charger." once (again only after charging or 13%). When it is
  empty (below 4% or at most 3460 mV, Amazon's own limits, unless the
  charger is connected and charging; two readings 5 s apart) it shows
  "Battery empty", turns Maintenance access off and powers the Kindle off
  cleanly (sync, read-only remount, power off). Should the power-off fail
  it exits with status 10, like Exit to Kindle.
- Cover on the Oasis 3: the hall sensor's GPIO line
  (`/sys/class/gpio/gpio54/value`, exported by CrossPoint if needed), which
  always reads the true state: closing the cover (held 1 s) sleeps, and a
  power-key wake with the cover still closed stays awake until the cover is
  opened and closed again. The Oasis 3 wakes through the power key for both
  the button and the cover opening, so with `CPK_SUSPEND_CMD` a wake with
  no key press is unexplained and suspends again (at most once every 10 s),
  unless the cover started that sleep and now reads open. `CPK_COVER_GPIO=<n>` picks another line,
  `CPK_COVER_GPIO=off` uses the input device below, `CPK_COVER_GPIO_CLOSED=0`
  if the line reads 0 when closed (environment only, never from
  `crosspoint.conf`).
- Cover elsewhere: where there is no hall sensor file in sysfs, an input device with
  a lid switch (SW_LID; the Oasis 3's `hall_sensor_disp`) is used, found by
  capability. Its reported state is not trusted (the Oasis 3's goes stale
  across a suspend): each change while awake sleeps, each change while
  asleep wakes, with a 1 s debounce. `CPK_COVER_LEVEL=1` uses the reported
  state instead; then `CPK_COVER_INVERT=1` if it reads the wrong way round.

**Networking on a bare system**
- CrossPoint has its own Wi-Fi controls there, through a root-owned helper
  named by `CPK_WIFI_CMD` (environment only; `crosspoint-bare.sh` uses
  `bin/wifi.sh` when it is owned by root and writable by nobody else).
  Without a trusted helper there is no Wi-Fi and no network feature.
- Settings → Connectivity → **Wi-Fi** (its first row) lists, scans, adds and forgets the saved networks.
- OPDS catalogues, KOReader sync and the other features that fetch from the
  network show "Connecting to Wi-Fi…" (seconds counting, Back cancels)
  while the helper joins a saved network, then carry on. With no saved
  network: "No saved Wi-Fi network. Add one in Settings > Connectivity > Wi-Fi."
  Wi-Fi goes down again when that screen closes, before every sleep and
  when CrossPoint ends (the launcher also takes it down after a crash).
- File Transfer and Calibre wireless work only while their screen is
  open, and only on a network with a password. The screen shows "Open to
  devices on this network", the address and `crosspoint.local`, and closes
  itself after 10 minutes with no request. Anyone on the same network can
  reach it while it is open (no login, as on the X4). Leaving the screen,
  sleep and exit close it. Hidden files and folders (names starting with
  "."), Kindle system folders and `.sh` files cannot be read or written from
  the browser; WebDAV and the hotspot are off. Uploads up to 100 MB. If the
  network has no password, the screen says so instead of opening.
- The firmware update rows are not in Settings → System (on any Kindle:
  they update an ESP32). `CPK_NETWORK=0` in the environment turns every network feature
  off; `CPK_NETWORK=1` allows fetching without a helper (Wi-Fi managed
  elsewhere).
- HTTPS is always verified, with the CA bundle curl finds
  (`apk add curl ca-certificates` on Alpine). A missing bundle or an
  untrusted certificate fails with that reason on screen; only http and
  https links are followed, and a download stops at 64 MB.
- KOReader sync (CrossPoint Sync): the account (user name, password,
  server, custom headers) is kept in the system image at
  `/etc/cxpoint/koreader.json` (root only), never on the USB drive. A
  `.crosspoint/koreader.json` found on the drive is erased at start and not
  used: enter the account again in Settings → Connectivity → CrossPoint
  Sync. Only https servers work ("Sync server must use https://"); a server
  typed without `https://` is reached over https. Sync on sleep joins
  Wi-Fi, syncs the open book within 20 seconds in all, and takes Wi-Fi down
  before the Kindle sleeps.
- OPDS catalogues: the catalogue list (names, addresses, user names,
  passwords, custom headers) and the sign-in tokens are kept in the system
  image at `/etc/cxpoint/` (root only), never on the USB drive. A
  `.crosspoint/opds.json` or `opds_tokens.json` found on the drive is erased
  at start and not used: add the catalogues again in Settings →
  Connectivity → OPDS Servers. Catalogue passwords are not passed on curl's
  command line.

**Wi-Fi file transfer**
- Uses the Kindle's own Wi-Fi connection (not on a bare system). The upload page works from any
  browser on the same network, at the address CrossPoint shows.

**Build**
- No PlatformIO. `tools/build.py` compiles the firmware, its SDK libraries
  and this HAL with Zig's clang, applying a short, documented list of edits
  to the firmware source (`SOURCE_PATCHES`).
- Every dependency is pinned to an exact revision, so any release can be
  rebuilt.

## Install

**Before you start:** the Kindle must be jailbroken, with the Universal
Hotfix installed. Follow the guide at
[kindlemodding.org](https://kindlemodding.org/jailbreaking/) for your model
and firmware (Settings → Device Options → Device Info); the hotfix is one of
its steps. The hotfix is what makes CrossPoint appear in the Library. You do
not need KUAL or KOReader.

1. Download `crosspoint-kindle-v<version>.zip` from this repository's
   Releases page and extract it. Inside are three folders: `documents`,
   `extensions` and `fonts`.
2. Connect the Kindle over USB and copy those three folders onto the
   Kindle's drive, **merging** them with the folders already there:
   - **Windows:** select the three folders and drag them onto the Kindle
     drive. Windows merges folders; if it asks about files with the same
     name, choose Replace.
   - **Linux:** drag them onto the drive and choose Merge.
   - **Mac:** do not drag the folders in Finder: Finder replaces a folder
     of the same name, which would delete the books in `documents`. Open
     Terminal and run (with your version and the Kindle's drive name):
     ```sh
     ditto --norsrc --noextattr --noacl ~/Downloads/crosspoint-kindle-v0.4.0 /Volumes/Kindle
     ```
     `ditto` merges, and the options keep macOS's hidden `._` files off the
     Kindle.
3. Copy books anywhere on the Kindle, for example into `documents`. EPUB
   works best; TXT, MD and XTC also open.
4. Eject the Kindle and tap **CrossPoint Reader** in the Library.

You should have `documents/CrossPoint Reader.sh`,
`extensions/crosspoint/bin/crosspoint` and six reading fonts in `fonts/` (see
[Fonts](#fonts)). If **CrossPoint Reader** does not show in the Library, the
hotfix is missing: install it from the kindlemodding.org guide.

**KUAL:** if your Kindle has KUAL (older jailbreaks without the hotfix),
CrossPoint is also in its menu: **CrossPoint Reader → Start CrossPoint**.

On a model not listed as working, it may still run; if it does not, run the
probe (see [Reporting a test](#reporting-a-test)): it saves a read-only
report to `crosspoint/probe.txt`. Attach it, with
`crosspoint/crosspoint.log`, to a
[device report](../../issues/new?template=device-report.yml).

To update, copy the new zip's folders onto the Kindle the same way. Your
settings, reading positions and Library live elsewhere (in `crosspoint/` and
`.crosspoint/` on the drive) and are kept.

## Using it

Hold the Kindle upright (portrait). Strips are 1/12 of the screen height.

![Touch map: where to tap while reading and in menus](docs/touch-map.svg)

| Zone | Reading a book | Menus and lists |
| --- | --- | --- |
| Top strip | Centre third: **light**. Corners: like the page below | Left: header **←** back. Centre third: **light** |
| Bottom strip | Centre third: **reader menu**. Corners: like the page above | — |
| Left side | Left third: **previous page** | Left 10%: **Back** (not on Home, the light panel, a footnote or the dictionary, which have controls there; above the page buttons of a catalogue; also in the reader menu and the screens it opens) |
| Everything else | **Next page** | Tap a row |

| Gesture | |
| --- | --- |
| Swipe left / right | Next / previous page (reader); sideways actions in menus |
| Swipe up / down | Scroll lists |
| Pull down from the top edge | Light |
| Swipe up from the bottom edge | Reader menu |
| Long press | Select text (copy, dictionary), as in stock CrossPoint |
| Two-finger tap | Home (always; Settings → Controls → Home Button Gestures sets only the double tap) |
| Power button, or close the cover | Sleep. Press again, or open the cover, to wake |
| Home | Your recent book, then Library, Browse files, Get books, Settings, Power. **Get books** lists what this Kindle can use: Catalogues (OPDS), Plugins, Wi-Fi transfer, Calibre, USB transfer |
| Home → Power | Sleep; Exit to Kindle (asks first). Bare system: also Restart CrossPoint, and Restart Kindle with `CPK_KINDLE_RESTART=1`; Exit to Kindle boots the stock Kindle. Home → Get books → USB transfer with `CPK_USB_TRANSFER=1` |

If something goes badly wrong, holding the power button for 20–40 seconds
restarts the Kindle.

**Wi-Fi file transfer:** set up Wi-Fi in the Kindle's own settings first.
In CrossPoint choose **Get books → Wi-Fi transfer → Kindle Wi-Fi**. It may
take a few seconds while the Kindle rejoins your network. Then open the
address it shows in a browser on the same network. Leaving File Transfer
turns Wi-Fi off again. The screen keeps the Kindle awake only while you
touch it or a browser or Calibre talks to it; 10 minutes after the last of
these the usual auto-sleep time starts. Use that address or `crosspoint.local`: changes
(upload, rename, delete) sent to any other name, or from another site's
page, are refused.

**Hidden folders:** the Library and Browse Files skip these top-level
folders: `audible`, `fonts`, `screenshots`, `system`, `voice` (Kindle) and
`extensions`, `koreader`, `apps`, `mrpackages`, `mesquito`, `libkh`
(jailbreak and KOReader). Names starting with a period are skipped too;
Browse Files shows them only if **Show hidden files** is on.

### KUAL menu

| Item | |
| --- | --- |
| Start CrossPoint | Normal start |
| Start CrossPoint (verbose log) | Also logs every touch |
| Show last log | Prints the end of the last log on screen |
| Power log for the stock reader (60 min) | Logs battery use while you read in the Kindle's own reader |
| Stop the power log | Ends that log early |
| Probe this Kindle (for new models) | Saves facts about the device (screen, touch, battery, light, cover, sleep) to `crosspoint/probe.txt`. Read-only; keeps only the model part of the serial number |

The log is `crosspoint/crosspoint.log` on the Kindle's USB drive (the one
before it is `crosspoint.log.old`).

## Fonts

CrossPoint has one built-in font (Noto Sans). The zip adds six reading fonts
in its `fonts` folder, all under the SIL Open Font License:

| Font | |
| --- | --- |
| Literata | Google Play Books' reading font |
| Merriweather | Made for screens; sturdy |
| EB Garamond | Classic book face |
| Lora | Calligraphic, warm |
| Noto Serif | Serif partner of the built-in Noto Sans |
| Atkinson Hyperlegible | Designed for legibility and low vision |

Copy the zip's `fonts` folder to the top of the Kindle's USB drive, then pick a
font in **Settings → Reader → Font Family** (or the reader toolbar's text
panel). All have real bold and italic.

Add your own the same way: a `.ttf` or `.otf` file in `fonts/` works as is
(`fonts/MyFont.ttf` appears as "MyFont"); for bold and italic, put a family's
files in one folder (`fonts/MyFont/MyFont-Regular.ttf`, `-Bold.ttf`, ...).
`.cpfont` files from
[crosspoint-fonts](https://github.com/crosspoint-reader/crosspoint-fonts)
also work. See CrossPoint's
[SD card fonts guide](https://github.com/crosspoint-reader/crosspoint-reader/blob/master/docs/sd-card-fonts.md).

## Settings

CrossPoint's own settings are in its Settings screen, as on any CrossPoint
device. On this port **Settings → Reader → Screen Margin** goes up to 250
(40 on stock CrossPoint), for shorter lines on large screens. The
sections are sorted for a Kindle: System holds Language, Keyboard layouts,
Clock and About; Display is grouped under Light, Sleep, Pages and
Appearance; Library also has Show hidden files, Show file extensions and
Clear reading cache; Controls shows Page buttons only on a Kindle with
page-turn keys (with it go the long-press settings for those keys; a long
press on the page selects text). Rows that open another screen end in "›",
and each row has a short line of help under it.
The look is **Dyadell** (Display → UI theme; the default for a new
settings file, Lyra and the others are still there): each screen's header
names the screen Back returns to ("< SETTINGS"), and tapping that name goes
back; titles end with a full stop unless they are names; the focused row is
marked by a bar; text is in Archivo, with row labels heavier than the help
line under them. On the PW3 (or any zoom under 138%) the text is one size
larger, so it prints at least as large as on the Xteink X4 that dyad.ink
was drawn for (`docs/dyadell-type-audit.md`).
Dyadell's **Home** (from dyad.ink) shows the time and date in its header,
the book you are reading (cover, title, author, chapter, progress), where
you stopped (the last sentence before your place, as a quote, with the page
and time left in the chapter) and, at the foot, how long you have read
today with a meter towards your goal (Settings → Reader → **Daily reading
goal**, 20 min unless changed, 0 turns it off). Tap the card to carry on
reading. A **Home pet** (Howard the duck, Bernard the cat or Benny the
bookworm; Settings → Display → Home pet, or tap the pet) stands on the line
under the foot, somewhere new each visit, its mood
following your reading; its picker shows the pet's card. Home's rows are as
in every theme. These are kept in three small files in `.crosspoint/`
(`kindle-home*.txt`) on the Kindle.
In every theme, whatever you tap is at least 9 mm tall: rows, tabs, keys,
popup choices, the reader toolbar and the light panel. A tap that lands
in the small gap between two rows or keys counts for the nearer one, and
links in a book take taps up to 2 mm around them
(`docs/dyadell-touch-audit.md`).
**Display → Sleep screen** has three more choices: **Book info** (the open
book's title, author, chapter and how far you are), **Highlight** (one of
the book's saved highlights; Book info when it has none) and **Rotate**
(cover, Book info and a highlight in turn, one per sleep). A book with no
cover sleeps on a patterned jacket with its title. Put your contact details
in `if_found.txt` at the top of the Kindle's storage and every sleep screen
shows its first three lines at the bottom under "If found, please
contact:". For bigger
text and menus overall, use `CPK_ZOOM` below. Settings for the Kindle side are in
`extensions/crosspoint/crosspoint.conf`. Each one is explained in the file.
Remove the `#` to turn one on.

| Setting | Default | |
| --- | --- | --- |
| `CPK_ZOOM` | `125` (PW3), `200` (Scribe) | Interface size in percent (100–200): text, menus and tap targets. The default grows with the screen, so the Scribe shows the PW3's layout, bigger. `136` on the PW3 matches the Xteink X4's physical size. `100` draws on the panel's own pixels: book text is noticeably sharper (choose a font one size up, e.g. 18 instead of 14, to keep its size), but menus and icons are smaller (80% on the PW3, half on the Scribe). See `docs/native-resolution-spike.md`. |
| `CPK_FAST_WAVEFORM` | `GL16` | E-ink waveform for page turns and menus: `GL16`, `REAGL` (less flashing), `DU`/`A2` (faster, no grays), `GC16`, `AUTO`. |
| `CROSSPOINT_SIM_SD` | `/mnt/us` | The folder CrossPoint treats as its SD card (the whole USB drive). |
| `CPK_KEEP_WIFI` | `0` | `1` leaves Wi-Fi on while CrossPoint runs. |
| `CPK_POWER_LOG` | `1` | `0` turns the minute-by-minute power log off. |
| `CPK_IDLE_WAIT_MS` | `500` | Longest idle wait for input. `0` restores the stock loop (wakes every 10 ms). |
| `CPK_TOUCH_SWAP_XY`, `CPK_TOUCH_MIRROR_X`, `CPK_TOUCH_MIRROR_Y` | from FBInk | Manual touch fixes. Not needed on the PW3. |
| `CPK_TOUCH_DEVICE` | auto | Force a touchscreen device, e.g. `/dev/input/event1`. |
| `CPK_DEBUG_TOUCH` | off | `1` logs every touch release, page key and cover open/close. |
| `CPK_START_TIMEOUT` | `45` | Seconds to wait for CrossPoint's first screen. If nothing shows by then, the launcher stops it and gives the Kindle UI back. `0` waits forever. |
| `CROSSPOINT_SIM_HTTP_PORT` | `80` | File transfer port (WebSocket uses the next one). |

## Power and battery

- **Charging mark:** on the Oasis 3 the battery icon shows the charging
  mark only while a charger is connected (`max77796-charger/online`);
  other models keep showing it all the time, as before. On a bare system
  CrossPoint also warns at 10% and powers off when empty (see above).
- **Sleep** suspends the Kindle's kernel directly (`mem` to
  `/sys/power/state`). The Kindle's own power daemon cannot do it while its
  UI is paused. If the kernel refuses, the sleep screen stays up and the
  next power press or cover opening wakes it. Power presses are ignored for
  3 s after a wake, so extra presses don't send it straight back to sleep.
- **Wi-Fi** is off while CrossPoint runs (the radio draws power even when
  idle). File Transfer turns it on and leaving File Transfer turns it off.
  On exit, Wi-Fi goes back to how it was.
- **Idle:** after 3 s without input, the main loop blocks until a touch or
  power-button event, or 500 ms. On Home that is about 2 wake-ups a second
  instead of about 100.
- **Power log:** once a minute, `crosspoint.log` gets a line like

  ```
  [power] up 12 min | battery 87% 3950 mV -45 mA | CrossPoint CPU 0.4% | system busy 1.1% | loop 2/s | light 36 | wifi off
  ```

  Sleep and wake add a battery line each. To compare with the stock reader,
  run **Power log for the stock reader (60 min)** from KUAL and read for the
  same time at the same light level; it writes `crosspoint/power-stock.log`.

## Troubleshooting

- **Nothing happens when I tap a page:** update to v0.1.0 or later (page taps
  can no longer be switched off by a reset setting).
- **Sleep or wake misbehaves:** the log records every power-button press
  (`power key down/up`), each suspend (`resumed after N s suspended`) and what
  woke it (`interrupts during suspend`). If presses are not logged at all, the
  Kindle itself is not delivering them; a forced restart (hold power 20–40 s)
  has fixed that before.
- **CrossPoint won't start:** check `crosspoint/crosspoint.log`. Exit code 3
  means no display, 4 means no touchscreen. The Kindle UI comes back either
  way.
- **The Kindle UI looks stuck after a crash:** the launcher's cleanup normally
  restores it. If not, restart the Kindle (hold power 20–40 s).

## How it works

| Piece | What it does |
| --- | --- |
| `kual/crosspoint/` | The KUAL extension. `bin/crosspoint.sh` pauses the Kindle UI (SIGSTOP on `cvm` and `awesome`; only `awesome` on a Kindle with no power key device, stops the status bar, disables pillow, sets `preventScreenSaver`), turns Wi-Fi off, opens ports 80, 81, UDP 8134 (Calibre) and UDP 5353 (mDNS, `crosspoint.local`), runs CrossPoint, gives the Kindle UI back if no first screen shows within 45 s, and undoes everything on exit. `bin/powerlog.sh` is the stock-reader power log. |
| `src/simulator_main.cpp` | Entry point: the simulator's frame loop without SDL. |
| `src/KindleScreen.*` | Scales the firmware buffer up (bilinear), rotates it onto the portrait panel (turned by 180 degrees when the Oasis 3 is held turned round), finds the changed rectangle, copies it into `/dev/fb0` and refreshes it through FBInk. |
| `src/KindleFlip.h` | Bare Oasis 3 auto flip: accelerometer reading, when to flip, the page-key and touch flips. |
| `src/KindleGeometry.h` | Zoom: the size of the buffer the firmware draws into. |
| `src/HalDisplay.cpp` | The simulator's display HAL, now feeding `KindleScreen`. Sends B/W + gray as one refresh. |
| `src/KindleInput.*` | Reads the touchscreen (evdev multitouch A/B or single-touch) and power key. Two-finger tap = Home. |
| `src/HalGPIO.cpp` | Input HAL: touch → firmware coordinates, Back strip, power button and cover → sleep, kernel suspend and wake, the idle wait. |
| `src/WiFi.h`, `src/KindleNet.h` | Wi-Fi API backed by the Kindle's own connection; radio on/off. |
| `src/WebServer.cpp`, `src/WebSocketsServer.cpp`, `src/SimulatorNetworkPorts.h` | File transfer, ports 80/81: all interfaces on the framework; on a bare system bound to the Wi-Fi address while the screen is open, with the request rules of `src/KindleServeRules.h`. |
| `src/HalPowerManager.cpp`, `src/HalFrontlight.cpp` | Battery level from sysfs; front light through `lipc-set-prop com.lab126.powerd flIntensity`. |
| `src/KindlePowerLog.*` | The once-a-minute power log. |
| `src/KindleSettings.cpp` | One-time steps at first start: tap page-turn defaults, Library re-index. |
| `src/BoardConfig.h`, `src/EInkDisplay.h` | A Kindle board profile on the touch-first Metalio E-Ink 4 Plus code paths. |
| `tools/build.py` | The build, including `SOURCE_PATCHES`: every edit this port makes to the firmware source, each with its reason. |

The rest of `src/` is the
[crosspoint-simulator](https://github.com/crosspoint-reader/crosspoint-simulator)
at `84c3421`. Changed lines in the simulator's files are marked `Kindle:`,
and `git log` shows every change on top of the first commit (the unmodified
simulator).

## Building

Needs Linux or macOS with python3 (with pip), git, make and perl.

```sh
tools/setup.sh   # once: Zig, FBInk, OpenSSL, Arduino libraries, firmware
tools/build.py --firmware ../crosspoint-reader --deps ../deps \
               --sysroot ../kindle-sysroot --tc ../kindle-tc/kindle-
                 # -> build/crosspoint (static ARM binary, about 9 MB)
tools/package.sh # -> build/crosspoint-kindle-v<version>.zip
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

The build does not use PlatformIO. `tools/build.py` compiles the source set
PlatformIO would pick for the simulator (firmware `src/` and `lib/`, the
FreeInk SDK libraries the simulator links, and this repository) with Zig's
clang for `arm-linux-musleabihf`, Cortex-A9, and links it statically. It
compiles from `build/fw`, a hard-link mirror of the firmware in which only the
patched files are edited copies, so the firmware checkout stays untouched.

**Newer firmware:** if an edit in `SOURCE_PATCHES` no longer matches, the
build stops and names the file; update that edit. If the firmware adds HAL
methods, add matching no-ops in `src/Hal*.h` (the simulator's "HAL stub
rule").

### Automatic builds

GitHub Actions (`.github/workflows/build.yml`) builds every push and pull
request: setup, build, the touch unit test, a 20-second start-up run under
`qemu-arm`, and the zip, which is kept as a downloadable artifact on the run's
page. The toolchain and dependencies are cached by the hash of
`tools/setup.sh`.

### Making a release

1. Set the version in `VERSION` and add a `## v<version> (<date>)` section to
   `CHANGELOG.md`.
2. Commit, tag the commit `v<version>` and push the tag. The workflow checks
   the tag matches `VERSION`, builds, and publishes a GitHub release with the
   zip and that CHANGELOG section as its notes.
3. If you change a pinned revision in `tools/setup.sh`, update the table in
   [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) too: it is where the
   binary's GPL source offer points.

To release by hand instead: build, run `tools/package.sh`, and attach
`build/crosspoint-kindle-v<version>.zip` to the release.

## Testing

- **Touch parser unit test** (runs on the build machine):

  ```sh
  g++ -std=c++17 -Isrc tests/kindle_input_test.cpp -o /tmp/kit && /tmp/kit
  ```

  Covers tap, swipe, two-finger tap and hold, axis transforms,
  `SYN_DROPPED`, the key devices and page-turn buttons, and the cover switch
  (edge mode with its debounce, level mode).

- **Front light unit test** (bare system: white and amber curves, folder
  choice and checks, against fake backlight folders):

  ```sh
  g++ -std=c++17 -Isrc tests/kindle_light_test.cpp -o /tmp/klt && /tmp/klt
  g++ -std=c++17 -Isrc tests/kindle_power_log_test.cpp -o /tmp/kpl && /tmp/kpl
  ```

- **Cover GPIO unit test** (Oasis 3: `CPK_COVER_GPIO` parsing, the value
  file, the export, and when the level means sleep):

  ```sh
  g++ -std=c++17 -Isrc tests/kindle_cover_gpio_test.cpp -o /tmp/kcg && /tmp/kcg
  ```

- **Auto flip unit test** (Oasis 3: the accelerometer reading and its
  limits, thresholds and the two-reading rule, page keys in both holds,
  touch flip against the image flip, the state file, the sensor search):

  ```sh
  g++ -std=c++17 -Isrc tests/kindle_flip_test.cpp -o /tmp/kfl && /tmp/kfl
  ```

- **Maintenance helper unit test** (`CPK_MAINT_CMD`: the answer line and
  hostile output, the trust rule, how the helper is run and stopped):

  ```sh
  g++ -std=c++17 -Isrc tests/kindle_maint_test.cpp -o /tmp/kma && /tmp/kma
  ```

- **Battery unit test** (bare system: the empty and low rules, the
  two-reading confirmation, the warning latch, the sysfs number parsing):

  ```sh
  g++ -std=c++17 -Isrc tests/kindle_battery_test.cpp -o /tmp/kba && /tmp/kba
  ```

- **Suspend command unit test** (`CPK_SUSPEND_CMD` checks and how the
  program is run):

  ```sh
  g++ -std=c++17 -Isrc tests/kindle_suspend_test.cpp -o /tmp/kst && /tmp/kst
  ```

- **Network switch unit test** (`CPK_NETWORK`, the bare-system rule:
  outgoing and servers only with a trusted Wi-Fi helper):

  ```sh
  g++ -std=c++17 -pthread -Isrc tests/kindle_net_test.cpp src/KindleMdns.cpp src/KindleServe.cpp src/KindleLink.cpp -o /tmp/knt && /tmp/knt
  ```

- **File transfer unit tests** (bare system: the `serve` window, the
  request rules, the servers over loopback; then the framework's
  cross-site guard over loopback):

  ```sh
  g++ -std=c++17 -Isrc tests/kindle_serve_test.cpp -o /tmp/kse && /tmp/kse
  g++ -std=c++17 -Isrc tests/kindle_serve_rules_test.cpp -o /tmp/ksr && /tmp/ksr
  g++ -std=c++17 -pthread -Itests/serve_stub -Isrc tests/kindle_serve_server_test.cpp src/WebServer.cpp src/WebSocketsServer.cpp src/NetworkClient.cpp -o /tmp/kss && /tmp/kss
  g++ -std=c++17 -pthread -Itests/serve_stub -Isrc tests/kindle_serve_framework_test.cpp src/WebServer.cpp src/WebSocketsServer.cpp src/NetworkClient.cpp -o /tmp/ksf && /tmp/ksf
  ```

- **Wi-Fi link unit test** (bare system: the helper's `up`, `down` and
  `status` answers, hostile output, time limits and the link's states):

  ```sh
  g++ -std=c++17 -Isrc tests/kindle_link_test.cpp -o /tmp/klk && /tmp/klk
  ```

- **The whole app under `qemu-arm`**, without a Kindle. `CPK_FAKE_FB=<dir>`
  writes every screen refresh to `<dir>/frame-NNNN.pgm` instead of
  `/dev/fb0` (`CPK_FAKE_PANEL=1860x2480` for a Scribe-sized panel; default
  PW3), and `CROSSPOINT_SIM_SD=<dir>` is the fake USB drive:

  ```sh
  CPK_FAKE_FB=/tmp/frames CROSSPOINT_SIM_SD=/tmp/sd \
  CROSSPOINT_SIM_INPUT_SCRIPT='0:WAIT:Entering activity: Home;1500:TAP:120,418;0:WAIT:Entering activity: Library;3000:QUIT' \
  qemu-arm build/crosspoint
  ```

  `CROSSPOINT_SIM_INPUT_SCRIPT` is a `;`-separated list of `ms:ACTION[:args]`.
  Actions include `TAP:x,y`, `SWIPE:x1,y1,x2,y2,ms`, `WAIT:regex` (waits for a
  log line and starts a new time segment), `HOME`, `SLEEP` and `QUIT`.
  Coordinates are in the zoomed portrait layout (853×1152 on the PW3 at
  125%, 930×1240 on the Scribe at 200%). Test-only
  switches:
  - `CPK_TEST_SLEEP=1` with `CPK_POWER_STATE_PATH`/`CPK_HALL_PATH` exercises
    sleep against fake sysfs files.
  - `CPK_TEST_POWER_TAP_MS=<ms>` injects a quick power-button tap.
  - `CPK_TEST_RESUME_KEY=<n>` reports a power-key press with the n-th
    resume from a suspend (there is no key device off-device).
  - `CPK_TEST_COVER=<ms>:<0|1>,...` sets the lid switch (1 = closed) as if
    the cover device had reported it, where no sysfs hall sensor is found
    (first process only, not after the wake restart).
  - `CPK_TEST_KEYS=<ms>:<code>,...` taps key codes through the real key path
    (109 = next page, 104 = previous page).
  - `CPK_TEST_IP_DELAY_MS=<ms>` pretends the Kindle is still rejoining Wi-Fi.
  - `CPK_TEST_IDLE_WAIT=1` keeps the idle wait on in scripted runs.
  - `CPK_POWER_LOG_SEC=<s>` shortens the power-log interval.
  - `CPK_TEST_BATTERY_DIR=<dir>` and `CPK_TEST_CHARGER_DIR=<dir>` (absolute)
    are read instead of `max77796-battery` (`capacity`, `voltage_now` in mV)
    and `max77796-charger` (`online`, `charging`; with
    `CPK_FAKE_DEVICE="Oasis 3"`). `CPK_TEST_POWEROFF=<file>` makes the
    empty-battery power-off write `poweroff` to that file and exit 0
    instead. Without it the power-off is real.

## Known limitations

- Tested on the Paperwhite 3 and Scribe (1st gen); see [Test status](#test-status).
  The Scribe's pen is not used. Other touch Kindles may work (FBInk and the
  input code are generic) but need trying: the probe report helps add them.
  Page buttons work on the Oasis 3 (by capability; untested on the device).
- The firmware's Wi-Fi screens are a thin layer over the Kindle's own
  connection. Join networks in the Kindle's settings; hotspot mode and
  network scanning do nothing useful.
- Firmware update (OTA) is disabled, as in the simulator.
- Bluetooth page turners are not supported.

## Credits

- [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader)
  and its contributors: the firmware this runs.
- [crosspoint-simulator](https://github.com/crosspoint-reader/crosspoint-simulator)
  by Julia Nguyen: the base of this repository.
- [FBInk](https://github.com/NiLuJe/FBInk) by NiLuJe: e-ink output.
- [KOReader](https://github.com/koreader/koreader): the model for running a
  reader as a KUAL app on a jailbroken Kindle.
- This port was developed with help from Claude (Anthropic).

## License

The source code in this repository is MIT (see [LICENSE](LICENSE)), like
CrossPoint Reader and the simulator. The release binary links FBInk
(GPL-3.0-or-later), so the binary as a whole is distributed under GPLv3. Its
complete source is this repository at the release tag plus the pinned
upstream revisions listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), which also has every
third-party license.

Kindle and Paperwhite are trademarks of Amazon. This project is not
affiliated with Amazon or with the CrossPoint Reader project.
