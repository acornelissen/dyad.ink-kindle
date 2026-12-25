# User manual

How to use dyad.ink for Kindle. To install it, see the
[install guide](install.md).

- [Getting around](#getting-around)
- [Home](#home)
- [Finding books](#finding-books)
- [Reading](#reading)
- [The reader menu](#the-reader-menu)
- [Getting books onto the Kindle](#getting-books-onto-the-kindle)
- [Fonts](#fonts)
- [Settings](#settings)
- [Sleep, light and battery](#sleep-light-and-battery)
- [Leaving dyad.ink](#leaving-dyadink)
- [Kindle-side settings (crosspoint.conf)](#kindle-side-settings-crosspointconf)
- [Files dyad.ink keeps on the Kindle](#files-dyadink-keeps-on-the-kindle)
- [Troubleshooting](#troubleshooting)

## Getting around

dyad.ink is built on CrossPoint Reader, which was made for small readers
with buttons. On a Kindle, touch zones do what the buttons do. Hold the
Kindle upright (portrait); the top and bottom strips are 1/12 of the screen
height.

![Touch map: where to tap while reading and in menus](touch-map.svg)

| Zone | Reading a book | Menus and lists |
| --- | --- | --- |
| Top strip | Centre third: light. Corners: like the page below | Left: the header's ‹ crumb, which goes back. Centre third: light |
| Bottom strip | Centre third: reader menu. Corners: like the page above | |
| Left side | Left third: previous page | Left 10%: Back (except on Home, and on screens with controls there: the light panel, a footnote, the dictionary; on a catalogue it stops above the page buttons) |
| Everything else | Next page | Tap a row |

| Gesture | |
| --- | --- |
| Swipe left / right | Next / previous page while reading; sideways actions in menus |
| Swipe up / down | Page through a list |
| Pull down from the top edge | Light |
| Swipe up from the bottom edge | Reader menu |
| Long press on a word | Select text: look it up, clip it or bookmark it |
| Two-finger tap | Home, from anywhere |
| Two-finger double tap | What you choose in Settings → Controls → Two-finger tap |
| Power button, or close the cover | Sleep. Press again, or open the cover, to wake |

Every control is at least 9 mm tall, and a tap that lands in the small gap
between two rows or keys counts for the nearer one. When you tap a control
it flashes (white on black) just before it acts, so you can see what you
hit.

### Page buttons

On an Oasis, the page-turn buttons turn pages and move through menus. The
lower button is the next page; `CPK_PAGE_KEYS_SWAP` (below) swaps them.
Settings → Controls → Page buttons shows only on a Kindle that has them.
On an Oasis 3 without Amazon's software, turning the Kindle round (buttons
on the left) turns the whole screen with it, and the lower button is still
the next page.

### If it stops responding

If dyad.ink ever stops responding, hold the power button for 20 to 40
seconds to restart the Kindle.

## Home

Home shows the book you are reading and five rows: Library, Browse
files, Get books, Settings and Power.

With the Dyadell look (the default on a new install) Home also shows:

- The date in the header, with the time and battery beside it.
- A card for the book you are reading: cover, title, author, chapter and
  progress, and the last sentence before your place as a quote. Tap the
  card to carry on reading.
- At the foot, how long you have read today and a meter towards your daily
  goal (Settings → Reader → Daily reading goal: 0 to 120 minutes in steps
  of 5, 20 unless you change it; 0 turns the goal off).
- A pet, if you choose one: Howard the duck, Bernard the cat or Benny the
  bookworm. It stands on the line under the foot, somewhere new each
  visit, and its mood follows your reading. There is none until you pick
  one in Settings → Display → Home pet. Once it shows, tap it to see its
  card or choose another.

The daily goal and the pet show only with the Dyadell look.

## Finding books

- Library lists every book on the Kindle, by Recent, Title or
  Author (the tabs at the top). The header's buttons refresh the list
  and search it.
- Browse files shows the Kindle's folders as they are.

At the top of the drive, both skip the Kindle's system folders (`audible`,
`fonts`, `screenshots`, `system`, `voice`) and jailbreak folders
(`extensions`, `koreader`, `apps`, `mrpackages`, `mesquito`, `libkh`).
Library also skips `dictionaries`, `plugins`, `sleep` and `sleep-overlay`.
Library and next-book suggestions skip `My Clippings.txt` and
`crash_report.txt` at the top of the drive. Browse files still shows them.
Names that start with a period are hidden too; Settings → Library → Show
hidden files shows them in Browse files. Show file extensions shows `.epub`
and the like.

dyad.ink opens EPUB (best), TXT, Markdown (`.md`) and XTC (`.xtc`,
`.xtch`) files. Amazon's own formats (AZW, KFX, MOBI) and PDF do not open.

## Reading

- Tap the right two-thirds of the page (or swipe left) for the next page,
  the left third (or swipe right) for the previous one. Settings →
  Controls → Taps and gestures can swap the sides (Inverted tap) and
  choose whether swipes turn pages. Taps always turn pages.
- The status bar at the foot shows the battery, the time, the chapter, the
  page and how far through the book you are. Once you have read three pages
  at your own pace, it also shows the time left in the chapter ("12/30 ·
  8 min"). The pace is learned from your page turns; quick flicks and long
  breaks do not count. Settings → Reader → Customise status bar picks
  what it shows.
- Chapter edge mark (in Customise status bar, off by default) shows your
  place in the chapter as a small mark down the right edge of the page.
- Tap a footnote or endnote number and the note shows in a sheet at the
  bottom of the page. Go to note jumps to it; Close, Back or a tap outside
  the sheet keeps your place. A link that is not a note jumps as usual.
- Tap the top centre, or pull down from the top edge, for the light
  panel. On an Oasis 3 without Amazon's software, the panel also sets
  the warmth.
- To select text, long-press a word and drag to extend. Then choose Look
  up (the dictionary), Clip (saves it as a clipping, which the Highlight
  sleep screen uses) or Bookmark.

### Dictionary

Look up needs a dictionary in StarDict format (`.idx` uncompressed, plus
`.dict` or `.dict.dz`). Put each dictionary in its own folder under
`dictionaries/` at the top of the drive, for example
`dictionaries/webster/`, then choose it in Settings → Reader → Dictionary.
That row shows only once a usable dictionary is there. CrossPoint's
[dictionary guide](https://github.com/crosspoint-reader/crosspoint-reader/blob/master/docs/dictionary.md)
has the details.

## The reader menu

Tap the bottom centre of the page, or swipe up from the bottom edge.

With the default toolbar style, a bar appears over the foot of the
page:

- A track for the whole book, with buttons for the previous and next
  chapter. Drag along the track or tap it to jump.
- Three tools: Contents (the chapters), Text (font, size, spacing
  and margins) and More (everything below). Each opens a sheet over
  the page; swipe up or down to page through it, or tap the right edge
  (upper half back, lower half forward).
- Tap the page above the bar, or Back, to close it.

The list style (Settings → Reader → Reader menu style) shows the same
choices as a full-screen menu instead. Its rows, which the More sheet lists
in the same order:

| Group | Rows |
| --- | --- |
| | Go home |
| Go to | Select chapter, Search, Back to previous place, Bookmarks, Links and footnotes, Go to % |
| This page | Toggle bookmark, Create clipping, View clippings, Look up |
| Display | Text settings, Night mode, Frontlight, Reading orientation, Auto turn (pages per minute) |
| More | Sync progress, Take screenshot, Show page as QR, Delete book cache (asks first) |

Rows that a book or this Kindle can't use are left out. Rows that open
another screen end in "›".

- Links and footnotes highlights the links on the page. Tap the one you
  want. Tap the left edge to go back.
- Auto turn keeps the Kindle awake while it turns pages. You can still
  put it to sleep with the power button or a supported cover.
- Search finds a word or phrase from the page you are on to the end of
  the book, then from the start. Case and accents are ignored. Results
  appear as they are found; tap one to go there, or tap anywhere else to
  stop the search. It pauses every 20 results (Find more) and stops at
  80.
- Back to previous place appears after a jump (Select chapter, a link, a
  bookmark, Go to %). Using it is a jump too, so it can take you forward
  again.

## Getting books onto the Kindle

- Over USB: connect the Kindle to a computer and copy books anywhere on its
  drive, for example into `documents`. They show in the Library the next
  time you open it.
- Home → Get books lists what this Kindle can use:

  | Row | |
  | --- | --- |
  | Catalogues | Browse and download from OPDS catalogues (add them in Settings → Connectivity → OPDS servers). With only one catalogue, it opens straight away |
  | Plugins | CrossPoint's plugins, when turned on in Settings → Connectivity → Plugins. For a bundle, the counter shows the current file and the bar covers the whole download |
  | Wi-Fi transfer | Upload books from a browser on the same network |
  | Calibre | Send books from Calibre's wireless device connection |

  When none of these can work (network features turned off), Get books
  says so instead.

### Wi-Fi transfer

First join a network in the Kindle's own Wi-Fi settings.
Then choose Get books → Wi-Fi transfer; it can take a few seconds while
the Kindle rejoins the network. Open the address it shows, or
`crosspoint.local`, in a browser on the same network to upload, rename and
delete books. Leaving the screen turns Wi-Fi off again. The screen keeps the
Kindle awake while you use it, and for 10 minutes after the last touch or
request. Changes sent from any other address, or from another website's
page, are refused.

### Calibre

Install the CrossPoint Reader plugin in Calibre, keep the Kindle on the
same Wi-Fi network, open Get books → Calibre, and choose Send to device in
Calibre. Keep the screen open while the books arrive.

### KOReader sync

Settings → Connectivity → CrossPoint Sync keeps your place in step with
KOReader and other apps through a KOReader sync server. Reader menu → Sync
progress syncs now.

## Fonts

dyad.ink has one built-in font (Noto Sans). The release zip adds six
reading fonts in its `fonts` folder, all under the SIL Open Font License:

| Font | |
| --- | --- |
| Literata | Google Play Books' reading font |
| Merriweather | Made for screens; sturdy |
| EB Garamond | Classic book face |
| Lora | Calligraphic, warm |
| Noto Serif | Serif partner of the built-in Noto Sans |
| Atkinson Hyperlegible | Designed for legibility and low vision |

Pick one in Settings → Reader → Text settings → Reader font family, or in
the reader menu's Text tool. All have real bold and italic.

Add your own the same way: a `.ttf` or `.otf` file in the drive's `fonts/`
folder works as it is (`fonts/MyFont.ttf` appears as "MyFont"). For bold
and italic, put a family's files in one folder
(`fonts/MyFont/MyFont-Regular.ttf`, `MyFont-Bold.ttf` and so on).
`.cpfont` files from
[crosspoint-fonts](https://github.com/crosspoint-reader/crosspoint-fonts)
also work; see CrossPoint's
[SD card fonts guide](https://github.com/crosspoint-reader/crosspoint-reader/blob/master/docs/sd-card-fonts.md).
With Wi-Fi, Settings → Reader → Manage fonts downloads more.

## Settings

Home → Settings has dyad.ink's own settings, as on any CrossPoint
reader, arranged for a Kindle:

- Each row has a line of help under it, rows that open another screen end
  in "›", and rows this Kindle cannot use are hidden.
- Display is grouped under Light, Sleep, Pages and Appearance. It also has
  Home pet.
- Reader has Text settings (font, size, spacing, margins up to 250 for
  shorter lines on a large screen, alignment), the reader menu style,
  Customise status bar, the dictionary and the daily reading goal.
- Controls has Two-finger tap, Taps and gestures, and Page buttons on a
  Kindle that has them.
- Library has Use book metadata, the recent list's options, Refresh
  library, Show hidden files, Show file extensions and Clear reading
  cache.
- Connectivity has Wi-Fi networks, CrossPoint Sync, OPDS servers and
  Plugins.
- System has Language, Keyboard layouts, Clock and About (the version).

### Look

Display → UI theme picks the look. Dyadell is the default on a new
install: its header names the screen Back returns to, and tapping that
name goes back; the focused row is marked by a bar; text is set in
Archivo. Lyra and the other CrossPoint themes are still there.

For bigger or smaller text and menus overall, use `CPK_ZOOM`
([below](#kindle-side-settings-crosspointconf)).

### Sleep screen

Display → Sleep screen has CrossPoint's own choices (the book cover,
your own pictures, a plain screen and others) and three more:

- Book info: the open book's title, author, chapter and how far you
  are.
- Highlight: one of the book's clippings (Book info when it has
  none).
- Rotate: cover, Book info and a highlight in turn, one per sleep.

Custom shows a picture from a `sleep` folder at the top of the drive. A
book without a cover sleeps on a patterned jacket with its title.

### If found

Put your contact details in a file called `if_found.txt` at
the top of the Kindle's drive. Every sleep screen except Quick resume then
shows its first three lines at the bottom, under "If found, please
contact:".

## Sleep, light and battery

- Press the power button or close the cover to sleep; press again or open
  the cover to wake. dyad.ink shows its own sleep screen and puts the
  Kindle into real suspend. For 3 seconds after waking, extra power presses
  are ignored, so a double press doesn't send it straight back to sleep.
- On a Kindle (8th gen), or with `CPK_KINDLE_MODE=koreader`, the Kindle
  itself handles the power button, cover and sleep, and dyad.ink still
  shows its own sleep screen. The power button settings are then hidden.
- dyad.ink shares the Kindle's front light: it starts at the
  Kindle's level, and the level you set stays when you leave.
- Wi-Fi is off while dyad.ink runs, except during Wi-Fi transfer,
  Calibre, catalogues and sync. When you leave, Wi-Fi goes back to how it
  was.
- When you're not touching it, dyad.ink waits for input instead
  of running all the time, which saves battery.
- Once a minute, `crosspoint/crosspoint.log` gets a line
  with the battery level, current and CPU use. To compare with the Kindle's
  own reader, run Power log for the stock reader (60 min) from KUAL and
  read for the same time at the same light level; it writes
  `crosspoint/power-stock.log`.

## Leaving dyad.ink

Home → Power has:

- Sleep
- Exit to Kindle (asks first): back to the Kindle's home screen.

On a Kindle without Amazon's software (the Oasis 3 bare system), Power also
has Restart dyad.ink and, when set up, Restart Kindle; Exit to Kindle
starts the Kindle's own software. There, Wi-Fi and Maintenance access are
in Settings → Connectivity, Get books can offer USB transfer, and dyad.ink
warns at 10% battery and turns the Kindle off when the battery is empty.
See [Development](development.md#the-bare-system-oasis-3).

### KUAL menu

If your Kindle has KUAL, its dyad.ink for Kindle menu has:

| Item | |
| --- | --- |
| Start | Normal start |
| Start (verbose log) | Also logs every touch |
| Show last log | Prints the end of the last log on screen |
| Power log for the stock reader (60 min) | Logs battery use while you read in the Kindle's own reader |
| Stop the power log | Ends that log early |
| Probe this Kindle (for new models) | Saves facts about the device to `crosspoint/probe.txt` for a [device report](../README.md#reporting-a-test). Read-only; keeps only the model part of the serial number |

## Kindle-side settings (crosspoint.conf)

Settings for the Kindle side are in `extensions/crosspoint/crosspoint.conf`
on the Kindle's drive. Each is explained in the file; remove the `#` in
front of one to turn it on. Most people never need them. Settings not in
these tables are ignored in the file.

| Setting | Default | |
| --- | --- | --- |
| `CPK_ZOOM` | grows with the screen: `100` on 6" Kindles below 300 ppi, `125` on the Paperwhite 3 and 4, `145` on the Oasis 3, `200` on the Scribe | Interface size in percent (100 to 200): text, menus and tap targets. `136` on the PW3 matches the Xteink X4's physical size. `100` draws on the panel's own pixels: book text is sharper (choose a font one size up to keep its size), but menus and icons are smaller |
| `CPK_FAST_WAVEFORM` | `GL16` | E-ink waveform for page turns and menus: `GL16`, `REAGL` (less flashing), `DU` or `A2` (faster, no grays), `GC16`, `AUTO` |
| `CPK_PAGE_KEYS_SWAP` | `0` | `1` swaps the two page buttons |
| `CPK_KEEP_WIFI` | `0` | `1` leaves Wi-Fi on while dyad.ink runs |
| `CPK_POWER_LOG` | `1` | `0` turns the once-a-minute power log off |
| `CPK_DEBUG_TOUCH` | off | Any value logs every touch, page button and cover move |
| `CPK_TOUCH_SWAP_XY`, `CPK_TOUCH_MIRROR_X`, `CPK_TOUCH_MIRROR_Y` | from FBInk | Manual touch fixes for a model whose touch comes out wrong |
| `CROSSPOINT_SIM_SD` | `/mnt/us` | The folder dyad.ink treats as its storage (the whole USB drive) |
| `CPK_TOUCH_DEVICE` | automatic | Force a touchscreen device, for example `/dev/input/event1` |
| `CPK_START_TIMEOUT` | `45` | Seconds to wait for dyad.ink's first screen before giving the Kindle back. `0` waits forever |
| `CROSSPOINT_SIM_HTTP_PORT` | `80` | Wi-Fi transfer port (the next one is used too) |
| `CPK_NETWORK` | on | `0` turns every network feature off |
| `CPK_KINDLE_MODE` | `classic` | `koreader` shares the Kindle as KOReader does: only the window manager is paused, and the Kindle handles the power button, cover, idle timeout and sleep (dyad.ink still shows its own sleep screen; its power button settings are hidden) |
| `CPK_PAUSE_KINDLE_UI` | automatic | Which parts of the Kindle UI to pause: `wm` (window manager only), `0` (nothing; the Kindle UI may draw over pages). Automatic pauses the window manager only on a Kindle whose power button is not an input device (8th gen), otherwise the Kindle framework too |

On the Oasis 3 bare system (`crosspoint-bare.sh`), the file accepts only
the first seven settings above (`CPK_KEEP_WIFI` does nothing there) and the
ones below. The last seven above, from `CROSSPOINT_SIM_SD` on, are read
only with the Kindle's own software.

Both launchers accept these, which matter only where the table says:

| Setting | Default | |
| --- | --- | --- |
| `CPK_SUSPEND` | `0` | Bare system: `1` makes sleep suspend the Kindle (Wi-Fi must already be down); `0` keeps the sleep screen up with the CPU idle |
| `CPK_COVER_LEVEL` | `0` | For a cover switch read as an input device: `1` acts on the state it reports instead of counting every change as a close or an open |
| `CPK_COVER_INVERT` | `0` | With `CPK_COVER_LEVEL=1` only: `1` reads the switch the other way round |
| `CPK_LIGHT_SYSFS` | `max77796-bl` on the Oasis 3, else the first light found | Bare system: the white light's `/sys/class/backlight/<name>` folders, `:`-separated |
| `CPK_LIGHT_WARM_SYSFS` | `lm3697-bl1` on the Oasis 3, else none | Bare system: the amber (warmth) light's folders |

## Files dyad.ink keeps on the Kindle

| Path | |
| --- | --- |
| `crosspoint/crosspoint.log` | The log of the current run (`crosspoint.log.old`: the one before) |
| `crosspoint/probe.txt` | The probe's device report, if you ran it |
| `crosspoint/power-stock.log` | The stock reader's power log, if you ran it |
| `.crosspoint/` | Settings, reading positions, the Library index, book caches, reading pace, Home's records, and the sync and catalogue logins |
| `My Clippings.txt` | Your clippings as text, at the top of the drive |
| `screenshots/` | Pictures from Take screenshot |
| `vocabulary.jsonl` | Words you looked up, if Save vocabulary lookups is on. At startup, dyad.ink moves the old lookup history from `Vocabulary.txt` if it recognises the format and the new file is absent |
| `fonts/` | Reading fonts |
| `dictionaries/` | Dictionaries, if you add them |
| `if_found.txt` | Your contact details for the sleep screen, if you add it |

With the Kindle's own software, the CrossPoint Sync login and catalogue
logins in `.crosspoint/` are not encrypted: anyone who connects the Kindle
to a computer can read them. On the Oasis 3 bare system they are kept in
the system image instead, out of reach of the USB drive.

## Troubleshooting

| Problem | What to do |
| --- | --- |
| dyad.ink doesn't appear in the Library | See the [install guide](install.md#if-something-goes-wrong) |
| dyad.ink won't start | Look at `crosspoint/crosspoint.log` on the drive. The Kindle UI comes back after a failed start |
| Taps land on the wrong thing | Check `CPK_TOUCH_SWAP_XY` and the mirror settings above, and send a [device report](../README.md#reporting-a-test) |
| Sleep or wake misbehaves | The log records every power-button press, each suspend and what woke it. If presses are not logged at all, the Kindle isn't delivering them; restarting it (hold power 20 to 40 seconds) has fixed that before |
| The Kindle UI looks stuck after leaving | Restart the Kindle (hold power 20 to 40 seconds) |
| A book looks wrong after changing fonts or settings | Reader menu → Delete book cache, or Settings → Library → Clear reading cache for all books |
| Look up does nothing useful | Add a dictionary ([Dictionary](#dictionary)) |
| Something else | Send a [device report](../README.md#reporting-a-test) with your log |
