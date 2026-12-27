# KODI for PS Vita (unofficial)

A native port of **Kodi 21.3 "Omega"** to the PlayStation Vita: the real Kodi core, with its skins, its Python add-on system and its video player, running as a homebrew app.

By **SPDW Factory Lab**. Current version: **build 11** (experimental).

![SPDW Tweaks menu](docs/tweaks-menu.png)

*The SPDW Tweaks menu, opened with SELECT. This picture was rendered with desktop Kodi from the same window file; the readings at the top are sample values.*

> [!IMPORTANT]
> This project is not affiliated with, endorsed by or supported by Team Kodi or the XBMC Foundation. "Kodi" and its logo are trademarks of the XBMC Foundation. Please do not report problems with this port to the Kodi team.

## What works

| Area | Included |
| --- | --- |
| Interface | Estuary (default), Confluence and Quartz; other skins can be installed from repositories |
| Add-ons | Python 3.11 with `sqlite3`, `ssl`, `bz2`, `lzma`, `pyexpat`, Pillow and PyCryptodome; repositories and zip installs |
| Video | FFmpeg 6.0.1 software decoding, HLS (including AES-128) and unencrypted DASH |
| Adaptive streams | InputStream Adaptive built in: DASH, HLS and Smooth Streaming, Widevine and ClearKey |
| Live TV | IPTV Simple Client built in: M3U playlists and XMLTV guides |
| Network | HTTP and HTTPS with Kodi's certificate bundle, JSON-RPC on port 9090 |
| Network storage | SMB 2 and 3 (Windows shares and most NAS) FTP and WebDAV. Servers are not searched for: give their address in *Add network location* |
| Vita extras | SPDW Tweaks menu, start-up updates, log and process viewers, automatic memory cleanup |

### Status

| Checked on | Result |
| --- | --- |
| Real PS Vita 1000, firmware 3.65 (build 10) | Interface, add-ons, sound and playback controls work, but the video picture was invisible. Build 11 fixes the cause found in the code |
| Vita3K emulator, without graphics (build 11) | Start-up, add-on updates, playback, live streams, the three skins and the Tweaks menu run without crashes |
| **Not confirmed yet** | The video picture, its colours and smooth playback of build 11 on a real console |

Add-ons are in `ux0:data/kodi-spdw/addons/`. Folders deeper than the Vita allows an app are kept in `ux0:data/kodi-deep/`: do not change that folder by hand.

### Not available

Hardware H.264 decoding, `ctypes`, DVD, UPnP, the web server, NFS and SMB 1. Python add-ons that open files themselves cannot go past 2 GB in them; Kodi can.

## Requirements

- A PS Vita that can run homebrew. Development targets a PS Vita 1000 on firmware 3.65.
- VitaShell, or another way to install a `.vpk`.
- `libshacccg.suprx` in `ur0:data/`. It is Sony's shader compiler, needed by vitaGL, and is not provided here.

## Installation

1. Download the `.vpk` from [Releases](https://github.com/SilverCrow2323/kodi-vita/releases), copy it to the Vita and install it with VitaShell. You can also [build it yourself](#building).
2. Start **Kodi SPDW** from the LiveArea. The first start takes longest, because it downloads the add-on catalogue. Press Circle to skip.

Installing a newer build over an old one keeps your settings and add-ons. Everything the app writes is in `ux0:data/kodi-spdw/`.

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

| Setting | Values (default in bold) |
| --- | --- |
| Console speed | **444 MHz**, 333 MHz, 222 MHz |
| Maximum stream quality | 240p, 360p, **480p**, 544p |
| Video decoding | Best quality, **Fast**, Fastest |
| Video output | **Automatic**, GPU, Compatible |
| Artwork size | Small, **Normal** |
| Light interface | Off, **On** |
| Live TV | Off, **On** |
| Updates | **At start, once a day**, At every start, In background, Never |

If you hear a video but see no picture, set **Video output** to **Compatible**. It is slower, and it also works while a video is playing.

The menu can also free memory, stop running add-ons, go back to the recommended settings, and open:

- **View logs**: this session, the previous one, start-up, updates and errors.
- **Running processes**: CPU use of each thread, measured only while the window is open.

Skins and keymaps can open it with the built-in command `VitaTweaks`.

### Start-up updates

Before Kodi opens, a progress screen checks the repositories, updates add-ons and their dependencies, compiles add-on code so it opens faster, and loads the TV channels. In this mode Kodi's own background updates stay off. Circle skips it and opens Kodi right away. The result is written to `update.log`.

### If playback stutters

1. Set *Maximum stream quality* to 360p and *Video decoding* to Fastest, then start the video again.
2. Turn off *Live TV* if you do not use it.
3. Keep other plugins out of Kodi: in taiHEN's `config.txt`, add a line `*!SPDWKODI1` **above** the `*ALL` section. Plugins under `*KERNEL` are not affected. Back up the file first.
4. For 500 MHz, use [PSVshell](https://github.com/Electry/PSVshell) with a profile for Kodi only. It uses more battery and produces more heat.

## Widevine

**Experimental.** Tested on one console: Google's module downloads and loads, and protected video plays from Apple TV, Disney+, Hulu, Max, Paramount+, Crunchyroll and Frndly TV, at 270p to 720p, and from Netflix with one line of its add-on changed, as it does not recognise the Vita. 720p is near the limit. A 22-minute stretch played smoothly. For some streams the picture's colours may be slightly off, where it comes from the module without saying which colour standard it uses.

You need:

- [kubridge](https://github.com/bythos14/kubridge): `kubridge.skprx` under `*KERNEL` in `ux0:tai/config.txt`, then restart the console.
- Google's Widevine module, which is not included. The first time a video needs it, Kodi asks whether to download it from Google. This is a 1.2 GB Chrome OS image, deleted afterwards, and can take 40 minutes or more. You can also copy a 32-bit ARM `libwidevinecdm.so` to `ux0:data/kodi-spdw/cdm/`.
- To restart Kodi once the module is there, if the video does not start: about 25 MB is kept for it as Kodi starts.

Streams are limited to 480p by default, as video is decoded in software. This is in the settings of *InputStream Adaptive*. A service can refuse devices without hardware protection, as the Vita is to it, or give them a lower quality; none of those above refused it. *InputStream Helper* does not know the Vita, and is not needed: its own option to disable it is on by default here.

IPTV channels use InputStream Adaptive when the playlist asks for it with `#KODIPROP:inputstream=inputstream.adaptive`.

How it works, and its tests: [widevine/README.md](widevine/README.md).

## Live TV playlist

Set your M3U address in Kodi, in the settings of *IPTV Simple Client*. To build it into your own package instead, copy `spdw/iptv-1.xml` to `spdw/iptv-local.xml`, then set the address and `kodi_addon_instance_enabled` to `true`. Git ignores that file, and it is only applied the first time the app starts.

## Building

You need Linux, a VitaSDK from 2026-12-20 or later, `git`, `cmake`, `make`, `patch`, `curl`, `python3` with Pillow, NumPy and fontTools, and `python3.11` to precompile the Python modules.

```sh
export VITASDK=/usr/local/vitasdk PATH=$VITASDK/bin:$PATH

./deps.sh                      # libraries, FFmpeg and the Kodi source, into work/
./skins.sh                     # Confluence and Quartz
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

The result is `Kodi_SPDW.vpk`.

For a package you want to share, run `package.sh` with `PUBLIC=1`: it leaves out the add-ons below, your own playlist and the Kodi logo.

`./addons.sh` is optional: it downloads SlyGuy's Pluto TV and Samsung TV Plus add-ons into `extra/`, and `package.sh` then includes them. Those add-ons do not declare a licence, so **do not redistribute a VPK that contains them**.

### Repository layout

| Path | Contents |
| --- | --- |
| `overlay/` | Vita platform code: window, input, audio, file system, Tweaks menu |
| `patches/` | Changes to Kodi 21.3, FFmpeg 6.0.1 and IPTV Simple Client |
| `widevine/` | The Widevine runtime, and the patch for InputStream Adaptive |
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

The port is released under **GPL-2.0-or-later**, like Kodi; see [LICENSE](LICENSE) and [Kodi's licence notes](docs/KODI-LICENSE.md). Libraries in `vendor/` keep their own licences. The menu icons in `spdw/tweaks/` are resized from the Estuary skin by phil65 (Team Kodi), licensed under CC BY-SA 4.0.

Built on the work of [Team Kodi](https://github.com/xbmc/xbmc), [VitaSDK](https://vitasdk.org), [vitaGL](https://github.com/Rinnegatamante/vitaGL) by Rinnegatamante, [cpython-vita](https://github.com/SonicMastr/cpython-vita) by SonicMastr, [FFmpeg](https://ffmpeg.org), [IPTV Simple Client](https://github.com/kodi-pvr/pvr.iptvsimple) and [Vita3K](https://vita3k.org).
