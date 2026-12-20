# BOOKii for Linux

An unofficial replacement for the Windows and macOS file manager of the BOOKii
pen: a window and a command line in one program.

> **This is not an official application.** It is a private project, not made,
> checked or supported by the maker of the pen or any publisher. It can cause
> problems: lost files, a pen that no longer works properly, or, after a firmware
> update, one that no longer works at all. You use it at your own risk. To the
> extent the law allows, the authors accept no liability for damage to your pen,
> your data or anything else. Using it may also affect the maker's warranty or
> support.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/pen-dark.png">
  <img alt="The window with the titles on a pen" src="docs/pen-light.png">
</picture>

Built with Qt 6 (C++ and Qt Quick). The look comes from igitt: its Qt Quick
Controls style, light and dark themes, fonts and icons, as in cache, reckon and unravel.

## Install

    ./install.sh            # builds it, installs into ~/.local, adds it to the menu
    ./install.sh --remove

Needs CMake, Ninja, a C++20 compiler and Qt 6.9 or newer (it takes the newest one
in `~/Qt`, or `QT_DIR`).

## Getting a new book onto the pen

1. Tap the book's activation symbol with the pen.
2. Plug the pen in and choose "Get new titles and updates" (or `bookii sync`).
3. Eject the pen before unplugging it.

You can also pick a book from the catalogue without tapping it first.

## Command line

| Command | What it does |
| --- | --- |
| `bookii` | opens the window |
| `bookii status` / `bookii list` | state of the pen / titles on it |
| `bookii sync` | download tapped titles and updates |
| `bookii search tessloff quiz` | search the online catalogue |
| `bookii add 9662` / `bookii remove 9662` | install or remove a title |
| `bookii mp3 list\|add\|get\|remove` | your own music |
| `bookii rec list\|add\|get\|remove` | recordings made with stickers |
| `bookii backup` / `bookii backups` | copy everything on the pen to the computer / list the copies |
| `bookii restore` | put the newest backup back, or the one you name |
| `bookii firmware` | compare firmware versions |
| `bookii firmware --install` | make a backup, then put new firmware on the pen |
| `bookii report` | show the pen's usage log, and send it to its maker if you agree |
| `bookii video` | play videos from books over Bluetooth |
| `bookii eject` | detach the pen safely |

`--pen FOLDER` points to a pen that is not found by itself.

## Backups

"Back up the pen" in the "…" menu copies every file on the pen to
`Documents/BOOKii backups` and checks the copy. Into the same folder goes the
maker's own file of the firmware the pen has, if the server still offers it.

"Restore a backup…" puts back what is missing on the pen or differs. What came to
the pen later stays, and so do its settings, waiting list and usage log.

**What a backup cannot do:** save the whole firmware chip inside the pen, or revive
a pen that no longer starts. Other devices, such as the M-VAVE FM-1, have a boot
mode in their chip through which the firmware can be read and written even when it
is broken. The chip in the BOOKii (SONiX SN95302) seems to have
[something like it](https://github.com/jindroush/albituzka/issues/19), but I found
neither a description nor a program for it.

So there is one way back after an update, and only for a pen that still starts:
"Put firmware … back, too" (`bookii restore --firmware`) hands the pen the old
version as if it were an update. It is not known whether the pen accepts an older
version, and it carries the same risk as any update.

## Firmware

The program only puts the update on the pen. The pen installs it itself: eject and
unplug it, make sure the battery is full, then switch it on. It takes about six to
ten minutes and the pen switches off at the end. Do not switch it off or plug it
in meanwhile. To call an update off before switching the pen on, delete
`firmwareV….bin` (and `imageisoV….iso`) from its `configure` folder.

**There is a risk.** Most reports are of updates that worked, but a few pens were
dead afterwards and nobody has found a way to revive them:
[albituzka issue 19](https://github.com/jindroush/albituzka/issues/19),
[mikrocontroller.net](https://www.mikrocontroller.net/topic/553354). What the
program does about it:

- It copies only what is out of date and leaves the pen's settings alone, like
  [Project Otter](https://github.com/DonPavlov/project-otter).
- It makes a backup first, and asks again if the present firmware is not to be had.
- It checks the checksums inside the firmware before anything goes to the pen,
  and compares the copy on the pen with the original.

It cannot protect against the pen losing power while it installs the update.

## Videos

Unplug the pen and switch it on, choose "Connect" under "Videos" (or run
`bookii video`) and tap a video symbol in the book. The video opens in your
browser. Bluetooth has to be switched on.

## Differences from the official program

- The usage log goes to the vendor only when you send it. The official program
  sends it whenever it updates the pen. It holds title numbers, one per use.
- A downloaded title replaces the old one only once it is complete, and stays on
  the pen's waiting list until then.

## The code

| Folder | Content |
| --- | --- |
| `src/core/` | the pen, backups, the server, finding and ejecting the drive, Bluetooth |
| `src/cli.cpp` | the command line |
| `src/penmanager.*`, `src/rowmodel.*` | what the window needs: background work, lists |
| `qml/` | the window |
| `style/` | igitt's style with only its light and dark themes; otherwise unchanged |
| `tests/` | tests with a simulated pen, a local server and a stand-in for BlueZ |

Run the tests, which never touch a real pen:

    cmake -B build-debug -G Ninja -DCMAKE_PREFIX_PATH=~/Qt/6.12.0/gcc_64
    cmake --build build-debug && ctest --test-dir build-debug --output-on-failure

## How the pen works

Worked out from the macOS file manager 1.6 and the Windows firmware updater.

| On the pen | Content |
| --- | --- |
| `configure/settings.ini` | `firmwareVersion=`, `ImageVersion=` |
| `configure/tbd.txt` | tapped titles still to be downloaded: 16-byte records, `MID=9662`, zero bytes, CR LF |
| `configure/log.txt` | titles used, in the same form |
| `configure/firmwareV94.bin`, `imageisoV92.iso` | an update to install |
| `book/09662_en.kii` | audio of title 9662 (`_en` is used for every language) |
| `book/09662_en.txt`, `.png` | name, version and so on; cover |
| `mp3/`, `diyrecord/` | own music; recordings |

Server, no login needed:

- `…/Medienserver-1.0/api/download/versions/`: published version of every title.
- `…/api/download/medias?mids="09662","00008"`: details; the quotes are required.
  Its `versionCount` is *not* the published version.
- `https://www.bookii-streamingservice.de/files/<publisher>/<no>/<version>/<5-digit no>_en.kii`
- `https://www.bookii-streamingservice.de/files/<publisher>/<no>/<no>_en.png`
- `…/api/software/firmware/version/`, `…/imageiso/version/`: newest versions; the
  files are `files/software/firmwareV<n>.bin` and `imageisoV<n>.iso`.
- `POST …/api/penStatistics/123`: usage report, a JSON list such as `["9662","9662"]`.

Firmware: at 0x100 the chip's name backwards, at 0x108 the number of modules, from
0x10a one 16-byte entry each, with the sum of the module's 16-bit words (layout from
[Albituzka](https://github.com/jindroush/albituzka)).

The file is a plain image of the pen's 16 MB flash chip. At 0x246000 it holds a CD
image with the Windows and macOS programs, which the pen shows as a second, read-only
USB drive; `imageisoV92.iso` goes to the same place. So this part of the chip can be
read over USB: on a pen with firmware 62 and image 92 it was identical to the maker's
files. The program before it cannot be read that way.

Videos: the pen is a Bluetooth LE device named BOOKii with service `fff0`. It sends
the address as notifications of characteristic `fff1`: `AA`, number of parts, part
number (from 0) and ASCII text make up one part. `BB` (alive, or switching off) and
`CC` (the tapped title) carry no address.

## Licences

MIT, see [LICENSE](LICENSE). `style/`: MIT. `fonts/`: Inter, SIL Open Font License. `icons/`: Lucide, ISC. The
licence texts are in those folders.

BOOKii is a name of its owner, used here only to say which pen this program is for.
Titles, covers, audio and firmware belong to their publishers and are not part of
this repository: the program loads them from the maker's server.
