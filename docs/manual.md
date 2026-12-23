# User manual

How to use CrossPoint for Kindle. To install it, see the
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
- [Leaving CrossPoint](#leaving-crosspoint)
- [Kindle-side settings (crosspoint.conf)](#kindle-side-settings-crosspointconf)
- [Files CrossPoint keeps on the Kindle](#files-crosspoint-keeps-on-the-kindle)
- [Troubleshooting](#troubleshooting)

## Getting around

CrossPoint was made for small readers with buttons. On a Kindle, touch
zones do what the buttons do. Hold the Kindle upright (portrait); the top
and bottom strips are 1/12 of the screen height.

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
| Long press on text | Select text: copy, look up in the dictionary, highlight |
| Two-finger tap | Home, from anywhere |
| Power button, or close the cover | Sleep. Press again, or open the cover, to wake |

Every control is at least 9 mm tall, and a tap that lands in the small gap
between two rows or keys counts for the nearer one. When you tap a control
it flashes (white on black) just before it acts, so you can see what you
hit.

### Page buttons

On an Oasis, the page-turn buttons turn pages and move through
menus. On an Oasis 3 without Amazon's software, turning the Kindle round
(buttons on the left) turns the whole screen with it, and the lower button
is still the next page.

### If it stops responding

If CrossPoint ever stops responding, hold the power button for 20 to 40
seconds to restart the Kindle.

## Home

Home shows the book you are reading and five rows: Library, Browse
files, Get books, Settings and Power.

With the Dyadell look (the default) Home also shows:

- The date in the header, with the time and battery beside it.
- A card for the book you are reading: cover, title, author, chapter and
  progress, and the last sentence before your place as a quote. Tap the
  card to carry on reading.
- At the foot, how long you have read today and a meter towards your daily
  goal (Settings → Reader → Daily reading goal, 20 minutes unless you
  change it; 0 turns it off).
- A pet standing on the line under the foot, somewhere new each visit, its
  mood following your reading: Howard the duck, Bernard the cat or Benny
  the bookworm. Tap it, or open Settings → Display → Home pet, to choose.

## Finding books

- Library lists every book on the Kindle, by Recent, Title or
  Author (the tabs at the top). The header's buttons refresh the list
  and search it.
- Browse files shows the Kindle's folders as they are.

Both skip the Kindle's system folders (`audible`, `fonts`, `screenshots`,
`system`, `voice`) and jailbreak folders (`extensions`, `koreader`, `apps`,
`mrpackages`, `mesquito`, `libkh`), and names starting with a period.
Settings → Library → Show hidden files shows those in Browse files, and
Show file extensions shows `.epub` and the like.

EPUB works best; TXT, MD and XTC also open. Amazon's own formats (AZW, KFX,
MOBI) do not.

## Reading

- Tap the right two-thirds of the page (or swipe left) for the next page,
  the left third (or swipe right) for the previous one.
- The status bar at the foot shows the battery, the time, the chapter, the
  page and how far through the book you are. Once you have read three pages
  at your own pace, it also shows the time left in the chapter ("12/30 ·
  8 min"). The pace is learned from your page turns; quick flicks and long
  breaks do not count.
- Chapter edge mark (Settings → Reader → Customise status bar, off by
  default) shows your place in the chapter as a small mark down the right
  edge of the page.
- Tap a footnote or endnote number and the note shows in a
  sheet at the bottom of the page. Go to note jumps to it; Close,
  Back or a tap outside the sheet keeps your place. A link that is not a
  note jumps as usual.
- Tap the top centre, or pull down from the top edge, for the light
  panel. Where the Kindle has a warm light (Oasis), the panel also
  sets the warmth.
- To select text, long-press a word, drag to extend, then copy it, look it
  up or save a highlight.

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
| Go to | Contents, Search, Back to previous place, bookmarks, footnotes, Go to % |
| This page | Bookmark this page, save or view clippings, dictionary |
| Display | Text settings, night mode, light, rotate the screen, automatic page turns |
| More | Sync, screenshot, QR code of the page, Delete book cache (asks first) |

Rows that a book or this Kindle can't use are left out.

- Search finds a word or phrase from the page you are on to the end of
  the book, then from the start. Case and accents are ignored. Results
  appear as they are found; tap one to go there, or tap anywhere else to
  stop the search. It pauses every 20 results (Find more) and stops at
  80.
- Back to previous place appears after a jump (Contents, a link, a
  bookmark, Go to %). Using it is a jump too, so it can take you forward
  again.
- Rows that open another screen end in "›".

## Getting books onto the Kindle

- Over USB: connect the Kindle to a computer and copy books anywhere on its
  drive, for example into `documents`. They show in the Library the next
  time you open it.
- Home → Get books lists what this Kindle can use:

  | Row | |
  | --- | --- |
  | Catalogues | Browse and download from OPDS catalogues (add them in Settings → Connectivity → OPDS servers) |
  | Plugins | CrossPoint's plugins, when turned on |
  | Wi-Fi transfer | Upload books from a browser on the same network |
  | Calibre | Send books from Calibre's wireless device connection |

### Wi-Fi transfer

First join a network in the Kindle's own Wi-Fi settings.
Then choose Get books → Wi-Fi transfer; it can take a few seconds while
the Kindle rejoins the network. Open the address it shows, or
`crosspoint.local`, in a browser on the same network to upload, rename and
delete books. Leaving the screen turns Wi-Fi off again. The screen keeps the
Kindle awake while you use it, and for 10 minutes after the last touch or
request. Changes sent from any other address, or from another website's
page, are refused.

### KOReader sync

Settings → Connectivity → CrossPoint Sync keeps your
place in step with KOReader and other apps through a KOReader sync server.

## Fonts

CrossPoint has one built-in font (Noto Sans). The release zip adds six
reading fonts in its `fonts` folder, all under the SIL Open Font License:

| Font | |
| --- | --- |
| Literata | Google Play Books' reading font |
| Merriweather | Made for screens; sturdy |
| EB Garamond | Classic book face |
| Lora | Calligraphic, warm |
| Noto Serif | Serif partner of the built-in Noto Sans |
| Atkinson Hyperlegible | Designed for legibility and low vision |

Pick one in Settings → Reader → Font family, or in the reader menu's
Text tool. All have real bold and italic.

Add your own the same way: a `.ttf` or `.otf` file in the drive's `fonts/`
folder works as it is (`fonts/MyFont.ttf` appears as "MyFont"). For bold
and italic, put a family's files in one folder
(`fonts/MyFont/MyFont-Regular.ttf`, `MyFont-Bold.ttf` and so on).
`.cpfont` files from
[crosspoint-fonts](https://github.com/crosspoint-reader/crosspoint-fonts)
also work; see CrossPoint's
[SD card fonts guide](https://github.com/crosspoint-reader/crosspoint-reader/blob/master/docs/sd-card-fonts.md).

## Settings

Home → Settings has CrossPoint's own settings, as on any CrossPoint
reader, arranged for a Kindle:

- Each row has a line of help under it, rows that open another screen end
  in "›", and rows this Kindle cannot use are hidden.
- Display is grouped under Light, Sleep, Pages and Appearance.
- Reader has the font, the margins (up to 250, for shorter lines on a
  large screen), the reader menu style and the daily reading goal.
- Library also has Show hidden files, Show file extensions and Clear
  reading cache.
- Controls shows Page buttons only on a Kindle with page-turn buttons.
- System holds Language, Keyboard layouts, Clock and About (the
  version).

### Look

Display → UI theme picks the look. Dyadell is the default: its header names the screen Back returns to, and tapping that name
goes back; the focused row is marked by a bar; text is set in Archivo. Lyra
and the other CrossPoint themes are still there.

### Sleep screen

Display → Sleep screen adds three choices to CrossPoint's own:

- Book info: the open book's title, author, chapter and how far you
  are.
- Highlight: one of the book's saved highlights (Book info when it has
  none).
- Rotate: cover, Book info and a highlight in turn, one per sleep.

A book without a cover sleeps on a patterned jacket with its title.

### If found

Put your contact details in a file called `if_found.txt` at
the top of the Kindle's drive. Every sleep screen then shows its first three
lines at the bottom, under "If found, please contact:".

For bigger or smaller text and menus overall, use `CPK_ZOOM` (below).

## Sleep, light and battery

- Press the power button or close the cover to sleep; press again or open
  the cover to wake. CrossPoint shows its own sleep screen and puts the
  Kindle into real suspend. For 3 seconds after waking, extra power presses
  are ignored, so a double press doesn't send it straight back to sleep.
- CrossPoint shares the Kindle's front light: it starts at the
  Kindle's level, and the level you set stays when you leave.
- Wi-Fi is off while CrossPoint runs, except during Wi-Fi transfer,
  Calibre, catalogues and sync. When you leave, Wi-Fi goes back to how it
  was.
- When you're not touching it, CrossPoint waits for input instead
  of running all the time, which saves battery.
- Once a minute, `crosspoint/crosspoint.log` gets a line
  with the battery level, current and CPU use. To compare with the Kindle's
  own reader, run Power log for the stock reader (60 min) from KUAL and
  read for the same time at the same light level; it writes
  `crosspoint/power-stock.log`.

## Leaving CrossPoint

Home → Power has:

- Sleep
- Exit to Kindle (asks first): back to the Kindle's home screen.

On a Kindle without Amazon's software (the Oasis 3 bare system), Power also
has Restart CrossPoint and, when set up, Restart Kindle; Exit to Kindle
starts the Kindle's own software. See
[Development](development.md#the-bare-system-oasis-3).

### KUAL menu

If your Kindle has KUAL, its CrossPoint Reader menu has:

| Item | |
| --- | --- |
| Start CrossPoint | Normal start |
| Start CrossPoint (verbose log) | Also logs every touch |
| Show last log | Prints the end of the last log on screen |
| Power log for the stock reader (60 min) | Logs battery use while you read in the Kindle's own reader |
| Stop the power log | Ends that log early |
| Probe this Kindle (for new models) | Saves facts about the device to `crosspoint/probe.txt` for a [device report](../README.md#reporting-a-test). Read-only; keeps only the model part of the serial number |

## Kindle-side settings (crosspoint.conf)

Settings for the Kindle side are in `extensions/crosspoint/crosspoint.conf`
on the Kindle's drive. Each is explained in the file; remove the `#` in
front of one to turn it on. Most people never need them.

| Setting | Default | |
| --- | --- | --- |
| `CPK_ZOOM` | grows with the screen: `125` on the PW3, `200` on the Scribe | Interface size in percent (100 to 200): text, menus and tap targets. `136` on the PW3 matches the Xteink X4's physical size. `100` draws on the panel's own pixels: book text is sharper (choose a font one size up to keep its size), but menus and icons are smaller |
| `CPK_FAST_WAVEFORM` | `GL16` | E-ink waveform for page turns and menus: `GL16`, `REAGL` (less flashing), `DU` or `A2` (faster, no grays), `GC16`, `AUTO` |
| `CPK_PAGE_KEYS_SWAP` | `0` | `1` swaps the two page buttons |
| `CROSSPOINT_SIM_SD` | `/mnt/us` | The folder CrossPoint treats as its storage (the whole USB drive) |
| `CPK_KEEP_WIFI` | `0` | `1` leaves Wi-Fi on while CrossPoint runs |
| `CPK_NETWORK` | on | `0` turns every network feature off |
| `CPK_KINDLE_MODE` | `classic` | `koreader` shares the Kindle as KOReader does: only the window manager is paused, and the Kindle handles the power button, cover, idle timeout and sleep (CrossPoint still shows its own sleep screen; its sleep timeout and power button settings are hidden). Not on the bare Oasis 3 |
| `CPK_POWER_LOG` | `1` | `0` turns the once-a-minute power log off |
| `CPK_DEBUG_TOUCH` | off | `1` logs every touch, page button and cover move |
| `CPK_START_TIMEOUT` | `45` | Seconds to wait for CrossPoint's first screen before giving the Kindle back. `0` waits forever |
| `CPK_TOUCH_SWAP_XY`, `CPK_TOUCH_MIRROR_X`, `CPK_TOUCH_MIRROR_Y` | from FBInk | Manual touch fixes for a model whose touch comes out wrong |
| `CPK_TOUCH_DEVICE` | automatic | Force a touchscreen device, for example `/dev/input/event1` |
| `CROSSPOINT_SIM_HTTP_PORT` | `80` | Wi-Fi transfer port (the next one is used too) |

## Files CrossPoint keeps on the Kindle

| Path | |
| --- | --- |
| `crosspoint/crosspoint.log` | The log of the current run (`crosspoint.log.old`: the one before) |
| `crosspoint/probe.txt` | The probe's device report, if you ran it |
| `.crosspoint/` | Settings, reading positions, the Library index, book caches, reading pace, Home's records |
| `fonts/` | Reading fonts |
| `if_found.txt` | Your contact details for the sleep screen, if you add it |

None of these holds Wi-Fi passwords or account logins in plain view on a
bare system; there, they are kept in the system image instead.

## Troubleshooting

| Problem | What to do |
| --- | --- |
| CrossPoint doesn't appear in the Library | See the [install guide](install.md#if-something-goes-wrong) |
| CrossPoint won't start | Look at `crosspoint/crosspoint.log` on the drive. The Kindle UI comes back after a failed start |
| Taps land on the wrong thing | Check `CPK_TOUCH_SWAP_XY` and the mirror settings above, and send a [device report](../README.md#reporting-a-test) |
| Sleep or wake misbehaves | The log records every power-button press, each suspend and what woke it. If presses are not logged at all, the Kindle isn't delivering them; restarting it (hold power 20 to 40 seconds) has fixed that before |
| The Kindle UI looks stuck after leaving | Restart the Kindle (hold power 20 to 40 seconds) |
| A book looks wrong after changing fonts or settings | Reader menu → More → Delete book cache, or Settings → Library → Clear reading cache for all books |
| Something else | Send a [device report](../README.md#reporting-a-test) with your log |
