<p align="center">
  <img src="docs/images/header.png" alt="dyad.ink for Kindle: two Kindles, one showing Home with the book being read, one showing a page of Pride and Prejudice" width="100%">
</p>

<p align="center">
  <a href="docs/install.md"><b>Install</b></a> ·
  <a href="docs/manual.md"><b>User manual</b></a> ·
  <a href="#test-status"><b>Supported Kindles</b></a> ·
  <a href="CHANGELOG.md"><b>What's new</b></a> ·
  <a href="docs/development.md"><b>Development</b></a>
</p>

dyad.ink for Kindle is an unofficial e-reader for jailbroken Kindles, built on
[CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader),
the open-source firmware for small ESP32 e-readers. It is the Kindle
edition of [dyad.ink](https://dyad.ink), an open-hardware dual-panel e-ink
reader.
It runs as an app: tap **dyad.ink for Kindle** in the Kindle's Library, read,
and choose **Exit to Kindle** to be back in the normal Kindle UI. Your books
and the Kindle's own reader are left as they are.

Install it from your browser with the [web installer](https://kindle.dyad.ink/)
(Chrome or Edge on a computer), or by hand with the
[install guide](docs/install.md).

Current version: v0.4.3. Tested on the Paperwhite 3, the Scribe (1st
gen), the Kindle (8th gen) and the Oasis 3; others may work. If you try one,
please [report how it went](#reporting-a-test). dyad.ink for Kindle was
called CrossPoint for Kindle up to v0.4.1.

## A look around

<table>
  <tr>
    <td align="center" width="33%"><img src="docs/images/screen-home.png" alt="Home: today's date, the book being read with its cover, progress and the last sentence read, a daily reading goal, and the rows Library, Browse files, Get books, Settings and Power"><br><b>Home</b><br>The book you are reading and where you stopped</td>
    <td align="center" width="33%"><img src="docs/images/screen-reading.png" alt="A page of Pride and Prejudice, Chapter I, with the status bar at the foot"><br><b>Reading</b><br>Tap or swipe to turn the page</td>
    <td align="center" width="33%"><img src="docs/images/screen-contents.png" alt="The reader toolbar with the Contents sheet open over the page, listing chapters"><br><b>Reader menu</b><br>Contents, text and more, over the page</td>
  </tr>
  <tr>
    <td align="center"><img src="docs/images/screen-library.png" alt="The Library: books by Recent, Title or Author, each with its author"><br><b>Library</b><br>Every book, by recent, title or author</td>
    <td align="center"><img src="docs/images/screen-settings.png" alt="Settings: System, Display, Reader, Controls, Library and Connectivity"><br><b>Settings</b><br>Arranged for a Kindle, with help on every row</td>
    <td align="center"><img src="docs/images/screen-sleep.png" alt="The Book info sleep screen: Now reading, Pride and Prejudice, Jane Austen, Chapter I, 6% read"><br><b>Sleep screen</b><br>Cover, book info or a highlight</td>
  </tr>
</table>

## What you get

- CrossPoint's reader on a Kindle screen: footnotes open over the page,
  search in the book, time left in the chapter, a dictionary (bring your
  own StarDict files).
- Controls sized for fingers (at least 9 mm). A two-finger tap goes Home
  from anywhere. The [manual](docs/manual.md#getting-around) has the touch
  map.
- Books from the USB drive (EPUB, TXT, Markdown, XTC), from a browser over
  Wi-Fi, from Calibre or OPDS catalogues. KOReader sync keeps your place.
- The Kindle's own software is left alone. If dyad.ink fails to start,
  the Kindle UI comes back.

## How it works, in short

CrossPoint is firmware for ESP32 readers, so it cannot be flashed onto a
Kindle. This port, which continues
[Sonny Jeon's Kindle port](https://github.com/chamnit/crosspoint-kindle), starts from the project's desktop simulator, which already
compiles the firmware as a Linux program. It replaces the simulator's window,
mouse and keyboard with the Kindle's e-ink screen, touchscreen, buttons and
cover sensor, then cross-compiles everything into one static ARM binary, the
same for every supported Kindle. [Development](docs/development.md) has the
details.

## Guides

| | |
| --- | --- |
| [Install guide](docs/install.md) | What you need (a jailbroken Kindle with the Universal Hotfix), installing, updating and removing dyad.ink |
| [User manual](docs/manual.md) | Getting around by touch, Home, reading, the reader menu, getting books, fonts, settings, sleep and battery, troubleshooting |
| [Development](docs/development.md) | How the port works, the bare system (Oasis 3), building, testing and releases |
| [Kindle models](docs/models.md) | Facts per model and what each test found |

## Test status

Kept up to date from test reports.

| Kindle | Status | Notes |
| --- | --- | --- |
| Paperwhite 3 (7th gen, 2015) | ✅ Works | Firmware 5.x, KUAL |
| Scribe (1st gen, 2022) | ✅ Works | Firmware 5.19.4, Library scriptlet. The pen is not used yet |
| Kindle (8th gen, 2016) | ✅ Works | Firmware 5.16.2.1.1, KUAL or Library scriptlet. Reading, touch, images, Wi-Fi transfer (`crosspoint.local` too) and the power button with dyad.ink's own sleep screen work. No front light on this model |
| Oasis 3 (10th gen, 2019) | ✅ Works, bare system | The v0.4.3 candidate started and displayed its first frame. Runs without Amazon's software (an Alpine chroot, `crosspoint-bare.sh`): touch, page buttons, auto flip, white and amber light, power-button sleep and wake, and Wi-Fi. Not yet tried from the normal Kindle UI. See [Development](docs/development.md#the-bare-system-oasis-3) |
| Paperwhite 2 (6th gen, 2013) | ⚠️ Mostly works | Firmware 5.x, KUAL or Library scriptlet. Starts, reads and exits cleanly. In v0.3.0 the light went off while the app ran; later versions share the Kindle's light (not yet reported). Sleep, cover and Wi-Fi not yet reported |
| Kindle (7th gen, 2014) | ⚠️ Mostly works | Firmware 5.12.2.2, Library scriptlet. Reading, touch, images, power button sleep and Wi-Fi transfer work. No front light, but the light controls still showed. Renaming a file in the Wi-Fi page failed. Both causes were confirmed from its logs and fixed in v0.3.2 |
| Kindle (10th gen, 2019) | Works in the original port | Firmware 5.18.1, Library scriptlet. v0.4.3 includes the two-finger Home fix from upstream v0.3.4. This build still needs a device test |
| Paperwhite 4 (10th gen, 2018) | ❌ Froze at start (v0.3.1) | Firmware 5.18.1, KUAL. Froze at start-up when started from the stock UI (it ran under another Linux on the same Kindle). The cause is a kernel bug when writing the log, found by the original port; v0.4.2 works around it. Not yet confirmed on this Kindle |
| Any other Kindle | ❔ Untested | May work: screen size, touch and paths are detected at startup |

### Reporting a test

Open a [device report](../../issues/new?template=device-report.yml) (an
issue form). It asks for your model, firmware version and how you start
dyad.ink, a checklist of what worked, and these two files from the
`crosspoint` folder on the Kindle's USB drive:

1. `crosspoint.log`, written each time dyad.ink runs. Run one session
   first: open a book, turn a few pages, try the light, sleep and the cover,
   then Home → Power → Exit to Kindle.
2. `probe.txt`: in KUAL, choose dyad.ink for Kindle → Probe this Kindle.
   Without KUAL, copy `CrossPoint Probe.sh` from
   `extensions/crosspoint/extras` (on the Kindle once installed, or in the
   zip) into the Kindle's `documents` folder and tap Device Probe in the
   Library (delete it again afterwards if you like). It writes
   `crosspoint/probe.txt`. It only reads facts
   about the device and changes nothing. It keeps only the model part of
   the serial number.

Neither file records personal data: dyad.ink leaves Wi-Fi network names,
IP and MAC addresses, host names, user names and login tokens out of its log
(you see `<network>`, `<ip>`, `<user>` and so on in their place), and the
probe does not collect them. Book file names, folders, titles and authors
stay out too (`<path>.epub`, `<book>`). Issues are public, so look the files
over before attaching them anyway.

Photos of anything that looks wrong help too. If dyad.ink gets stuck, hold
the power button for about 40 seconds to restart the Kindle.

## Known limitations

- Only some Kindles are tested; see [Test status](#test-status). Other touch
  Kindles may work (FBInk and the input code are generic) but need trying:
  the probe report helps add them.
- The Scribe's pen is not used.
- On a Kindle with its normal software, dyad.ink uses the Kindle's own
  Wi-Fi connection: join networks in the Kindle's settings.
  Hotspot mode is not available.
- With the Kindle's normal software, sync and catalogue logins are kept
  unencrypted in `.crosspoint/` on the USB drive.
- Firmware updates over the air (OTA) are not available: they update an
  ESP32 reader, not a Kindle. Update dyad.ink with a new release zip.
- Bluetooth page turners are not supported.

## Credits

- [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader)
  and its contributors: the firmware this runs.
- [crosspoint-kindle](https://github.com/chamnit/crosspoint-kindle) by Sungeun (Sonny) Jeon: the original
  Kindle port (Paperwhite 3 and Scribe). This repository continues it from
  its v0.3.2; the releases up to then are its work.
- [crosspoint-simulator](https://github.com/crosspoint-reader/crosspoint-simulator)
  by Julia Nguyen: the base of that port.
- dyad.ink: the Dyadell theme's design, its Home and
  several reading features (MIT, same origin as CrossPoint).
- [FBInk](https://github.com/NiLuJe/FBInk) by NiLuJe: e-ink output.
- [KOReader](https://github.com/koreader/koreader): the model for running a
  reader as an app on a jailbroken Kindle.
- [KindleModding](https://kindlemodding.org): the jailbreak and the
  Universal Hotfix this port relies on.
- This port was developed with help from Claude (Anthropic).

## License

The source code in this repository is MIT (see [LICENSE](LICENSE)), like
CrossPoint Reader and the simulator. The release binary links FBInk
(GPL-3.0-or-later), so the binary as a whole is distributed under GPLv3. Its
complete source is this repository at the release tag plus the pinned
upstream revisions listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), which also has every
third-party license. The reading fonts in the zip and the Archivo interface
font are under the SIL Open Font License.

Kindle, Paperwhite, Oasis and Scribe are trademarks of Amazon. This project
is not affiliated with Amazon or with the CrossPoint Reader project.
