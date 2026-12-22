# Install guide

CrossPoint for Kindle installs like a book: you copy a few files onto the
Kindle over USB, and **CrossPoint Reader** shows up in the Library. Your
books, and the Kindle's own reader, are left as they are.

- [What you need](#what-you-need)
- [Install](#install)
- [Start CrossPoint](#start-crosspoint)
- [Update](#update)
- [Remove](#remove)
- [If something goes wrong](#if-something-goes-wrong)

## What you need

1. **A supported Kindle.** See the [test status](../README.md#test-status).
   An untested model may well work; if it doesn't, nothing is changed and
   the Kindle goes back to normal.
2. **A jailbreak and the Universal Hotfix.** CrossPoint runs on a
   jailbroken Kindle with KindleModding's Universal Hotfix, which makes
   `.sh` files in the `documents` folder show up in the Library. The guide
   at [kindlemodding.org](https://kindlemodding.org/jailbreaking/) does
   both and picks the right method for your firmware. To find your
   firmware version, open Settings → Device Options → Device Info on the
   Kindle.
3. **A computer and a USB cable.** The Kindle shows up on the computer as a
   drive, usually named Kindle.

You do not need KUAL or KOReader. If your Kindle has KUAL from an older
jailbreak, CrossPoint also appears in its menu.

Jailbreaking is at your own risk and may void your warranty. CrossPoint
itself changes nothing outside its own files.

## Install

1. Download `crosspoint-kindle-v<version>.zip` from this repository's
   Releases page and extract it. Inside are three folders:

   | Folder | What it holds |
   | --- | --- |
   | `documents` | `CrossPoint Reader.sh`, the Library entry that starts CrossPoint |
   | `extensions` | `crosspoint`, the app itself |
   | `fonts` | Six reading fonts (optional, 18 MB; see the [manual](manual.md#fonts)) |

2. Connect the Kindle to the computer and copy those three folders onto the
   Kindle's drive, **merging** them with the folders already there. Your
   books stay where they are.

   - **Windows:** select the three folders and drag them onto the Kindle
     drive. Windows merges folders; if it asks about files with the same
     name, choose Replace.
   - **Linux:** drag them onto the drive and choose Merge.
   - **Mac:** don't drag the folders in Finder. Finder replaces a folder
     of the same name, which would delete the books in `documents`. Open
     Terminal and run this, with your version number and the Kindle's drive
     name:

     ```sh
     ditto --norsrc --noextattr --noacl ~/Downloads/crosspoint-kindle-v0.4.0 /Volumes/Kindle
     ```

     `ditto` merges, and the options keep macOS's hidden `._` files off the
     Kindle.

3. Copy some books anywhere on the Kindle, for example into `documents`.
   EPUB works best; TXT, MD and XTC also open. Amazon's own formats (AZW,
   KFX, MOBI) do not.
4. Eject the Kindle and unplug it.

You should now have these on the Kindle's drive:

- `documents/CrossPoint Reader.sh`
- `extensions/crosspoint/bin/crosspoint`
- `fonts/` with six font folders, if you copied them

## Start CrossPoint

Tap **CrossPoint Reader** in the Kindle's Library. With KUAL, you can also
choose **CrossPoint Reader → Start CrossPoint** in its menu.

The first start takes a few seconds while CrossPoint indexes your books.
The [user manual](manual.md) explains how to get around. To go back to the
Kindle's own reader, choose **Home → Power → Exit to Kindle**.

## Update

Download the new release zip and copy its three folders onto the Kindle the
same way as when you installed it. Your settings, reading positions and
Library are kept: they live in `crosspoint/` and `.crosspoint/` on the
drive, which the zip does not touch.

The current version is in **Settings → System → About**.

## Remove

Delete these from the Kindle's drive:

- `documents/CrossPoint Reader.sh`
- `extensions/crosspoint`

To remove everything CrossPoint kept as well, also delete:

- `crosspoint/` (log files)
- `.crosspoint/` (settings, reading positions, the Library index and book
  caches; a hidden folder, so turn on hidden files on the computer to see
  it)
- `fonts/`, if you added nothing of your own there

## If something goes wrong

| Problem | What to do |
| --- | --- |
| No **CrossPoint Reader** in the Library | The Universal Hotfix is missing or was undone (a firmware update can do that). Install it from the [kindlemodding.org](https://kindlemodding.org/jailbreaking/) guide. Also check that `documents/CrossPoint Reader.sh` is on the Kindle |
| Tapping it shows an error or nothing happens | Check that `extensions/crosspoint/bin/crosspoint` is on the Kindle. Then look at `crosspoint/crosspoint.log` on the drive |
| The books in `documents` are gone after installing on a Mac | Finder replaced the folder. Copy your books back from the computer or Amazon, and use `ditto` next time (above) |
| The screen stays blank or frozen | Wait 45 seconds: if CrossPoint has not shown a screen by then, it is stopped and the Kindle comes back. Otherwise hold the power button for about 40 seconds to restart the Kindle |
| It runs but something misbehaves | See [Troubleshooting](manual.md#troubleshooting) in the manual, and please [report it](../README.md#reporting-a-test) |
