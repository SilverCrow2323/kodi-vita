<h1 align="center"><img src="docs/logo/codi-on-vita.png" alt="Codi on Vita, based on Kodi (unofficial)" width="720"></h1>

<p align="center"><b>A media center for the PlayStation Vita, based on Kodi 21.3 "Omega".</b><br>Unofficial native port. Current version: <b>build 17</b> (experimental). <a href="https://github.com/SilverCrow2323/spdw-lab/tree/main/codi-on-vita">Test version</a> | <a href="https://github.com/SilverCrow2323/kodi-vita/releases">Releases</a> | <a href="CHANGELOG.md">Changelog</a></p>

## About

Codi on Vita is built from Kodi's own source, it is not a lookalike: Kodi's core, its Python add-on system and its video player, compiled for the console and running as a homebrew app. Around it there is what a Vita needs: a skin made for a 5-inch screen and its buttons, a menu under SELECT to adjust speed and video, and a page that installs add-ons with one button.

It was started from scratch by **SPDW Factory Lab**, with fixes by [Breezyslasher](https://github.com/Breezyslasher). It is experimental and still being made faster. It comes without films, channels or playlists: what you watch is up to you.

![The start-up screen](docs/boot-screen.png)

*The start-up screen, drawn on a PC by the same code. The progress in it is made up.*

![The three styles and the TV channels](docs/looks.png)

*The SPDW skin: SPDW style and TV channels above, Cinema and Arctic below. Rendered with desktop Kodi; channels, titles and pictures are samples.*

> [!IMPORTANT]
> Codi on Vita is not Kodi: it is a modified, unofficial port of it. This project is not affiliated with, endorsed by or supported by Team Kodi or the XBMC Foundation. "Kodi" and its logo are trademarks of the XBMC Foundation. Please do not report problems with this port to the Kodi team.

## What works

| Area | Included |
| --- | --- |
| Interface | The SPDW skin, made for this screen and these buttons, in three styles (SPDW, Cinema, Arctic), and Estuary. Others can be installed |
| Add-ons | Python 3.11 with `sqlite3`, `ssl`, `bz2`, `lzma`, `pyexpat` and Pillow; repositories and zip installs |
| Video | H.264 up to 720p on the video chip of the console, everything else with FFmpeg 6.0.1; HLS (including AES-128) and unencrypted DASH |
| Live TV | IPTV Simple Client built in: M3U playlists and XMLTV guides |
| Network | HTTP and HTTPS with Kodi's certificate bundle, JSON-RPC on port 9090 |
| Network storage | SMB 2 and 3, FTP and WebDAV. Servers are not searched for: give their address in *Add network location* |
| Vita extras | SPDW Tweaks menu, start-up updates, log and process viewers, automatic memory cleanup |

### Status

| Checked on | Result |
| --- | --- |
| Real PS Vita 1000, firmware 3.65 (build 11) | Interface, add-ons, video picture, sound and playback controls work, but it was still slow |
| Vita3K emulator, without graphics (build 16) | Start-up, the video chip (its pictures are identical to those of FFmpeg), live streams, changing look, installing and removing add-ons, safe start and the problem report |
| **Not confirmed yet** | Builds 12 to 16 on a real console: **the video chip**, installation time, speed, boot screen, the new skin, YouTube, RaiPlay and Arte, heavy videos, and SMB, FTP and files over 2 GB |

### Not available

`ctypes`, `inputstream.adaptive` (so no DRM streams), DVD, UPnP, the web server, NFS and SMB 1. Python add-ons that open files themselves cannot go past 2 GB in them; Kodi can.

## Requirements

- A PS Vita that can run homebrew. Development targets a PS Vita 1000 on firmware 3.65.
- VitaShell, or another way to install a `.vpk`.
- `libshacccg.suprx` in `ur0:data/`. It is Sony's shader compiler, needed by vitaGL, and is not provided here.

## Installation

1. Download the `.vpk` from [Releases](https://github.com/SilverCrow2323/kodi-vita/releases), copy it to the Vita and install it with VitaShell. You can also [build it yourself](#building).
2. Start **Codi on Vita** from the LiveArea. The first start takes longest, because it downloads the add-on catalogue. Press Circle to skip.

What changed in each build is in the [changelog](CHANGELOG.md).

Installing a newer build over an old one keeps your settings, favourites and add-ons: do not delete the old one first, there is no need. Everything the app writes is in `ux0:data/kodi-spdw/`.

## Controls

| Button | Action |
| --- | --- |
| D-pad / left stick | Move |
| Cross | Select |
| Circle | Back |
| Triangle | Context menu |
| Square | Stop |
| Start | Play / pause |
| L / R | Page up / page down |
| **Select** | Open or close the SPDW Tweaks menu |
| **Select (hold)** | Switch between the menus and full-screen video |
| Touch screen | Mouse pointer |

## SPDW Tweaks

A native window that works with every skin and over a playing video. It shows CPU clock, frame rate, memory in use and battery, and saves each change right away in `tweaks.ini`.

**Look** changes the style or the skin. **Extras** installs, and removes, what is not in the package, each from its author's own site:

- the address of your M3U list, for Live TV;
- Pluto TV and Samsung TV Plus, by SlyGuy (it adds his repository first);
- YouTube, RaiPlay and Arte +7, from Kodi's repository;
- the Quartz and Confluence skins, from Kodi's repository.

`inputstream.adaptive` does not exist here. Add-ons that ask for it can still be installed, but only their plain streams play.

| Setting | Values (default in bold) |
| --- | --- |
| Console speed | **444 MHz**, 333 MHz, 222 MHz |
| Maximum stream quality | 240p, 360p, **480p**, 544p |
| Video chip | Off, **On**. H.264 up to 720p. If the chip cannot do a video, the processor does it |
| Video decoding | (Without the chip) Best quality, **Fast**, Fastest |
| Video output | **Automatic**, GPU, Compatible |
| Artwork size | Small, **Normal** |
| Light interface | Off, **On** |
| Live TV | Off, **On** |
| Home sections | Shows or hides Movies, TV shows, Music, Music videos, Pictures, Radio, Games and Weather. **Only Movies and TV shows are shown at first** |
| Updates | **At start, once a day**, At every start, In background, Never |

If you hear a video but see no picture, set **Video output** to **Compatible**. It is slower, and it also works while a video is playing.

**Help** has what to do when something is wrong:

- **Save a problem report**: one file, `ux0:data/kodi-spdw/report.txt`, to attach to an [issue](https://github.com/SilverCrow2323/kodi-vita/issues/new/choose). Addresses, names of files and passwords are taken out, but read it before you share it.
- **Safe start**: see below.
- Stop add-ons that are stuck, view the logs, and see what is using the CPU.

Skins and keymaps can open it with the built-in command `VitaTweaks`.

### If Codi does not open

Hold **L** while it starts. Codi opens with its own skin, and without the add-ons that run by themselves and the TV channels. Nothing is deleted: remove what gives problems and start again. It also happens by itself after two starts that did not finish.

### Start-up updates

Before Codi opens, a progress screen checks the repositories, updates add-ons and their dependencies, compiles add-on code so it opens faster, and loads the TV channels. In this mode Kodi's own background updates stay off. Circle skips it and opens Codi right away. The result is written to `update.log`.

### If playback stutters

1. In SELECT, *Video and speed*, see if *Video chip* says "in use". If it says "not for the last video", the processor is doing the work.
1. Set *Maximum stream quality* to 360p and *Video decoding* to Fastest, then start the video again.
2. Turn off *Live TV* if you do not use it.
3. Keep other plugins out of Codi: in taiHEN's `config.txt`, add a line `*!SPDWKODI1` **above** the `*ALL` section. Plugins under `*KERNEL` are not affected. Back up the file first.
4. For 500 MHz, use [PSVshell](https://github.com/Electry/PSVshell) with a profile for Codi only. It uses more battery and produces more heat.

## Live TV playlist

Set your M3U address in Codi, in the settings of *IPTV Simple Client*. To build it into your own package instead, copy `spdw/iptv-1.xml` to `spdw/iptv-local.xml`, then set the address and `kodi_addon_instance_enabled` to `true`. Git ignores that file, and it is only applied the first time the app starts.

## Building

You need Linux, a VitaSDK from 2026-12-20 or later, `git`, `cmake`, `make`, `patch`, `curl`, `python3` with Pillow, NumPy and fontTools, and `python3.11` to precompile the Python modules.

```sh
export VITASDK=/usr/local/vitasdk PATH=$VITASDK/bin:$PATH

./deps.sh                      # libraries, FFmpeg and the Kodi source, into work/
git -C work/src/xbmc apply "$PWD/patches/kodi-21.3-vita.patch"

A="K=$PWD/work/src/xbmc P=$PWD/work/prefix G=$PWD/gen"
python3 ubuild.py $A           # Kodi itself
make -k -f build.mk $A objs    # Vita platform code
./link.sh "$PWD/work/prefix"

# Kodi's texture tool, for the PC (needs the LZO2, GIF, PNG and JPEG development packages)
cmake -S work/src/xbmc/tools/depends/native/TexturePacker/src -B work/build/tp \
  -DKODI_SOURCE_DIR="$PWD/work/src/xbmc" -DARCH_DEFINES="-DTARGET_POSIX;-DTARGET_LINUX"
cmake --build work/build/tp

IPTV_SRC=$PWD/work/src/iptvsimple \
PILLOW_SRC=$PWD/work/src/pillow \
./package.sh "$PWD/work/src/xbmc" "$PWD/work/prefix" "$PWD/work/build/tp/TexturePacker"
```

The result is `Codi_on_Vita.vpk`.

For a package you want to share, run `package.sh` with `PUBLIC=1`: it leaves out the add-ons below and your own playlist. No package contains the Kodi logo as its icon.

`./addons.sh` is optional: it downloads SlyGuy's Pluto TV and Samsung TV Plus add-ons into `extra/`, and `package.sh` then includes them. Those add-ons do not declare a licence, so **do not redistribute a VPK that contains them**.

### Repository layout

| Path | Contents |
| --- | --- |
| `overlay/` | Vita platform code: window, input, audio, file system, Tweaks menu |
| `patches/` | Changes to Kodi 21.3, FFmpeg 6.0.1 and IPTV Simple Client |
| `compat/`, `python/` | Missing system headers and Python start-up files |
| `gen/` | Python bindings and other files generated from the Kodi source |
| `spdw/` | Default settings, colours, Tweaks window and packaging helpers |
| `vendor/` | Small third-party libraries |
| `tools/` | OpenGL stand-in for emulator tests without a GPU |

[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) explains the design choices and the Vita-specific traps found so far. Comments in the code are mostly in Italian.

## Reporting a problem

Open an issue with your console model and firmware, what you were doing, and these files from `ux0:data/kodi-spdw/`:

- `boot.log` (and `boot.old.log`, from the previous start)
- `temp/kodi.log`
- `update.log`, for add-on update problems

Remove passwords, account tokens and private playlist links from the logs before you post them.

## Content

This app does not come with media. You are responsible for the add-ons and sources you install, and for having the right to watch what you stream.

## Licence and credits

The port is released under **GPL-2.0-or-later**, like Kodi; see [LICENSE](LICENSE) and [Kodi's licence notes](docs/KODI-LICENSE.md). The SPDW skin (`skin/`) is based on Estuary, by phil65 and Ichabod Fletchman, and keeps its CC BY-SA 4.0 licence. Libraries in `vendor/` keep their own licences. The menu icons in `spdw/tweaks/` are resized from the Estuary skin by phil65 (Team Kodi), licensed under CC BY-SA 4.0.

The SPDW logos in `art/src/` belong to SPDW Factory Lab.

Thanks to [Breezyslasher](https://github.com/Breezyslasher) for a large set of fixes: add-ons with deep folders, SMB, FTP, files over 2 GB, PyCryptodome, Live TV, subtitles and faster add-ons.

Built on the work of [Team Kodi](https://github.com/xbmc/xbmc), [VitaSDK](https://vitasdk.org), [vitaGL](https://github.com/Rinnegatamante/vitaGL) by Rinnegatamante, [cpython-vita](https://github.com/SonicMastr/cpython-vita) by SonicMastr, [FFmpeg](https://ffmpeg.org), [IPTV Simple Client](https://github.com/kodi-pvr/pvr.iptvsimple) and [Vita3K](https://vita3k.org).

---

<p align="center"><picture><source media="(prefers-color-scheme: dark)" srcset="docs/logo/spdw-factory-dark.png"><img src="docs/logo/spdw-factory-light.png" alt="SPDW Factory" width="240"></picture></p>
