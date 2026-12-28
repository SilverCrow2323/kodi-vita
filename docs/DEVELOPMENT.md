# Development notes

Official `21.3-Omega` source + `patches/` + `overlay/` + `compat/`.

## Tested in Vita3K

These checks used a build with a stand-in OpenGL (`link-null.sh`, `tools/nullgl.c`), some of them on earlier builds.

- Full start-up, databases, Python services, and the SPDW skin, Estuary and Quartz.
- H.264 + AAC from file and HTTP; live HLS with AES over HTTPS; unencrypted DASH.
- IPTV Simple with 904 channels, a gzip guide and multi-resolution streams.
- Python `sqlite3`, `ssl`, threads, accented file names, `xbmcgui`, Pillow.
- SlyGuy Pluto TV and Samsung TV Plus with local mock data.
- A skin installed from a test repository.
- The Tweaks menu: every entry, saving, use over a video and in all three skins.

The emulator cannot confirm real drawing with vitaGL, NEON code, speed or audible sound.

## Memory

- The heap is 224 MB. Status goes to `boot.log` every 30 s.
- Artwork over 1024 px is reduced while decoding, one large picture at a time. If memory runs out, the picture is skipped.
- Above three quarters of the heap, artwork that is not on screen is freed automatically (`Tweaks.cpp`).
- Video and audio queues are limited to 16 MB and 2 MB, the file cache to 8 MB.

## Threads and kernel objects

- pthread-embedded creates one kernel semaphore per mutex, and Kodi had more than 8,600. `LightSema.c` creates them only when a thread has to wait.
- pthread-embedded ignores `CLOCK_MONOTONIC` in conditions, which made Python spin; see `__wrap_pthread_condattr_setclock`.
- `KernelObjects.c` counts kernel objects and logs each refusal.
- `StackTrace.c` logs the stack on unhandled exceptions. Do not wrap `__throw_system_error`: it breaks exceptions.
- Link libpthread with `--whole-archive`, or `std::thread` is reported as disabled.

- `FastThreads.c` replaces thread-local storage (a linked list in pthread-embedded) with an array, and recursive mutexes with a version that does not need `pthread_self`. In the emulator this cut the first opening of Pluto TV from about 18.3 s to 15 s. In this SDK `PTHREAD_MUTEX_RECURSIVE` is 1 and `ERRORCHECK` is 2.
- Priorities: audio 130, interface 144, everything else 159.

## Storage

- 30 s after each start the PVR manager checked the artwork of every channel, one database access at a time, and the guide wrote once per channel. With 900 channels this kept the card busy for a long time. The first is disabled and the second is a single transaction. File opens up to the first Pluto TV menu went from 4,528 to 1,171.
- SQLite uses `synchronous=OFF` and `journal_mode=PERSIST`. A power cut during a write can damage a database.
- `python311.zip` stays open (`python/sitecustomize.py`) instead of being reopened for each module.

## One file

- `spdw/pak.py` puts all files of the app in `data.pak`, but for `eboot.bin`, `sce_sys` and `LICENSE.md`. The VPK went from 1,491 files to 9: installers write small files slowly.
- `PackFiles.c` answers the `sceIo` calls for `app0:` from it (`--wrap` in `link.sh`), so Python, FFmpeg and Kodi need no change. The index is in memory: a file that does not exist costs no access to the card.
- Without `data.pak` the app reads loose files, as before. `python3 spdw/pak.py unpack <folder> <file>` opens one.
- `spdw/lighten.py` scales pictures to the screen and drops what is never used.

## Boot screen

- `BootScreen.c` draws the animation and both progress bars in software, on a thread of its own, straight to the display. It starts first in `main()` and ends when the home screen is ready, so loading does not wait for it. Kodi's own splash is turned off.
- `vita_boot_step()` starts an element and `vita_boot_item()` reports its progress. Where Kodi gives no progress, the bar of the element is an estimate.
- Its memory is freed only when the display shows another frame.
- `art.py` packs the pictures and letters into `art/boot.bin`. `tools/boot-preview.sh` plays the animation on a PC.

## Start-up updates

- `StartupUpdate.cpp` runs before the skin loads; `spdw/prepare.py` compiles the add-ons. Files: `update.log`, `last_update.txt`, `update.now` (forces a run), `prepared.json`.
- To test with a mock server, use a third-party repository: Kodi accepts official updates only from `mirrors.kodi.tv`.

## Network and streams

- `sceNetInit` gets up to 4 MB, shared by all connections.
- `ffmpeg-hls-vita.patch` opens a single HLS variant within the limit set in the Tweaks menu. Opening them all stalled the network.
- Reading the CA bundle takes about 2 s per connection, so `CaCacheVita.c` keeps it in memory.
- Kodi's own HTTPS needs `<catrustfile>` in `advancedsettings.xml`.
- `python/sitecustomize.py` disables reverse DNS, which can block local servers at start-up.
- FFmpeg needs networking and OpenSSL for HLS. OpenSSL 1.1.1 excludes `--enable-gpl`, so libpostproc is built separately.

## Python

- `app0:` is read-only, so bundled modules must be precompiled (`spdw/bytecode.py`, with Python 3.11 on the PC). This cut the first opening of Pluto TV in the emulator from 20.7 s to 8.6 s.
- Python exits if stdin, stdout or stderr are invalid.
- `pyexpat` must use CPython's internal expat, to match `_elementtree`.
- `ceval.c` is rebuilt with computed gotos (`pymods.sh`), which the VitaSDK package lacks.

- In Python 3.11 a waiting thread asks only its own interpreter for the GIL, so an add-on that computed stopped all the others. `patches/cpython-gil.patch` asks the holder.
- SlyGuy's add-ons send every piece of a video through a web server in Python. `prepare.py` turns off that option once (`proxy_enabled`); the user can turn it on again.

## Video

- vitaGL's `glIsTexture(0)` returns true. Kodi uses that call to decide whether to create the YUV textures, so it never created them and skipped every frame: sound and controls worked, the picture did not. `--wrap=glIsTexture` corrects it.
- Drawing is in `overlay/xbmc/platform/vita/VideoDrawVita.cpp`. **GPU** uploads three 8-bit planes and converts them with `spdw/shaders/vita_yuv.*`. **Compatible** converts with swscale and draws with the interface shader.
- **Automatic** starts with GPU, reads some pixels back and switches to Compatible if nothing was drawn.
- vitaGL reports every GLSL shader as compiled, so a failed shader does not show up as an error. Check the `video:` lines in `boot.log`.
- There is no deinterlacing or colour primaries conversion.

- Sound comes first: when decoding is more than 0.7 s late, `VideoPlayerVideo.cpp` drops packets up to a key frame that is on time. Otherwise the video queue fills up, reading stops and the sound runs dry. Look for `audio:` and `too slow` in `boot.log`.
- HLS streams are opened once. Upstream opens them twice, for an option our FFmpeg does not have.

## Interface

- The Tweaks window is `overlay/xbmc/platform/vita/Tweaks.cpp`, window 12020, `vitatweaks`. Its XML comes from `spdw/tweaks.py`.
- Logs and processes are `InfoWindow.cpp`, window 12021, `vitainfo`. Vita3K does not report thread run time, so the CPU percentages still need checking on a console.
- Keep these windows `KEEP_IN_MEMORY`. With `LOAD_EVERY_TIME` the Tweaks window was deleted while one of its controls was still handling the button press.
- SELECT together with another button is ignored, so it does not clash with PSVshell.
- `art.py` creates the start-up and LiveArea pictures; the drawings in `art/src` come from `tools/logo.py`. It strips the hinting from NotoSans, which recent FreeType versions render badly.

## Video chip

`VideoCodecVita.cpp` is a normal Kodi codec around SceVideodec. The decoder writes planar YUV 4:2:0 into contiguous, uncached memory, and `sceDmacMemcpy` moves it into Kodi's own buffers, so the renderer does not change.

- It holds an FFmpeg codec for whatever the chip refuses or fails on, and hands over the packets since the start if no picture came out yet.
- `GetAllowedReferences()` must stay 0. With 2, the renderer had too few buffers and playback stopped after four pictures.
- `WinSystemVitaGLES.cpp` keeps 20 MB of contiguous memory out of vitaGL's pools.
- `hwvideo.try` exists from the start of the decoder to the 25th picture. If it is there at the next start, the console stopped in between, and the chip stays off.
- Baseline, Main and High, 8 bit, progressive. Interlaced video goes to FFmpeg, which can deinterlace.

## Skin

`spdw/skin.py` makes `skin.spdw` when packaging: Estuary for the secondary windows, and `skin/` for the home screens, lists, TV channels, bars and colours. The three styles are three colour files, and `Home.xml` includes only the one in use. To look at it on a PC, run `python3 spdw/skin.py <kodi> <folder> -` and use the folder as a skin in desktop Kodi (for Kodi 20, lower `xbmc.gui` to 5.16.0).

- A `colordiffuse` of `00000000` means "none" to Kodi, which draws white. Use `01000000`.
- A list that is hidden never loads. Rows stay visible while `Container(id).IsUpdating`.
- Backdrops behind lists are only in Arctic: they are one more large picture for every row.

## Extras

`Extras.cpp` installs add-ons through Kodi's own installer. Kodi never installs a repository as a dependency, so SlyGuy's comes first, through `repository.spdw.slyguy`, which holds only its address and is off the rest of the time. Dependencies on `inputstream.*` and `resource.images.*` are read as optional. `python/socket.py` gives `AF_UNIX` sockets a port on the loopback, for add-ons that insist on them.

## Notes on the fixes by Breezyslasher

- Use a VitaSDK without extra packages installed: a newer `fmt` in it hides the one Kodi needs.
- Python gets its home with `Py_SetPythonHome`: with `PYTHONHOME` alone it looks for files beside its executable, for which the console (not Vita3K) answers `ENODEV`, and it exits.
- `DirectoryVita.cpp` does not `stat()` what it lists: the directory entry has the type, size and date. With a `stat()` of each entry, listing the root of `ux0:` took a whole console down (the emulator does not show it). The likely reason is the slash at the end of folders (`ux0:/app/`), as VitaSurf looks them up without it and is fine.
- A path has at most 10 names after the drive; one more fails with `EINVAL`. Add-ons are unpacked in `addons-temp/` and not in `addons/temp/`, which is a folder deeper than where they go. An add-on too deep for `addons/` (YouTube, Plex) goes in `ux0:kodi-addons/`, which has 2 names more; `special://home/addons/<id>/` finds it there (`DeepAddons.cpp`). One still too deep there is not installed, and an error says why.
- PyCryptodome's C code is in the executable (`pycrypto.sh`). `python/crypto/` has what calls it without `ctypes`, and the name `Crypto` for `Cryptodome`.
- Enums are as short as they can be here. Kodi's `(int*)&m_mode` in ActiveAE wrote past a 1-byte one, into the vtable pointer after it, and Kodi crashed as it closed. Look for such casts first when memory is overwritten.
- FreeType here finds no letters in NotoMono, so `package.sh` has Estuary use NotoSans for it.
- With the screen off the Vita stops the interface thread: Kodi, and tests of it, wait until it is on.
- The SDK's `localtime_r()` fails where the local time is before 1970, so near 0 west of Greenwich. `LocalTime.c` takes its place. The emulator is on UTC and does not show it.
- The Vita refuses to connect a UDP socket to port 0, as programs do to learn their own address. `Sockets.c` uses port 9 then, and turns the numbers of `SO_ERROR` into ours.
- IPTV Simple waited for its update thread before it stopped the connection thread, which starts it once the channels are loaded. Loading is slow here, so IPTV Merge restarted the client in between, and Live TV was gone until Kodi was started again. `patches/iptvsimple-vita.patch` stops the connection thread first.
- Kodi froze when Live TV was restarted with a channel list open: the interface held the graphics lock and waited for the guide update, that one for its progress popup, and the popup for the graphics lock. The popup of `UpdateEPG` now goes after `m_updateEvent`.
- The SDK's `off_t` has 32 bits. `stat64()`, `fstat64()` and `lseek64()` in `LargeFiles.c` have 64, from the Vita's own calls, for files over 2 GB. `struct stat64` is ours, in `compat/vita_port.h`.
- `smb://` is `SmbVita.cpp` on libsmb2 (LGPL 2.1), as there is no Samba here. A context is for one thread and one share, so each open file has its own, and idle ones are kept for 30 s. Guests use SMB 2: 3.1.1 wants a signature, which they have no key for.
- `POLLPRI` and `POLLIN` are the same number in the SDK. curl took data that was waiting for an error, and FTP servers, which send first, failed now and then. `curl.sh` builds curl without `POLLPRI`.
- Paths have at most 10 names for an app. A plugin in the system's shell can go to 13, so tests over FTP do not show this limit. `DeepPaths.c` keeps what is deeper in `ux0:data/kodi-deep`, for all that opens files in the program: the linker sends it the eight `sceIo` calls that take a path. Other programs see the deep files there, and not where Kodi does.
- A `stat()` takes 2 ms on a memory card, and Python made one per folder of `sys.path` for each module: half of the 8 s that `urllib3` took. `sitecustomize.py` believes a folder that was looked at in the last 5 s.
- When closing takes more than 25 s, `Standstill.c` lists in `boot.log` every thread that waits, with a stack for `addr2line`; after 60 s it ends the program. Settings are saved by then. Seen once: `PVR Manager: Stopping` with IPTV Simple in a refresh that did not end; cause not found yet.
- Kodi does not call `Py_Finalize()` here: add-ons leave threads behind, and Python aborted (`drop_gil: GIL is not locked`) as Kodi closed.
- `chmod()` always failed (EINVAL), and `shutil.copytree()` with it: PlexKodiConnect's service did not start. That error is no error now, in `DeepPaths.c`.
- `st_ino` is always 0, so `os.path.samefile()` was true for any two files and `shutil.copyfile()` over a file that exists failed: PlexKodiConnect's second sync stopped at once. `python/sitecustomize.py` compares the names.
- `CVirtualDirectory` lent its `m_pDir` to the thread that loads a folder, and the window cleared it when the user went on to another one: a crash after the add-on had answered (from a crash file; not reproduced in the emulator). The load keeps its own reference now.
- The music scan did not look at `m_bStop` for paths that do not exist: with PlexKodiConnect's albums (HTTP paths, 0.5 s each) Kodi took minutes to close.
- Each add-on has its own Python interpreter and read the same modules from the card again: about 10 s for `urllib3` and `requests` alone, for each service at start-up. `SharedFiles.c` (`_vitashare`) keeps compiled modules and folder listings for all of them, at most 10 MB; `DeepPaths.c` tells it of every change below an `addons` folder, and it is emptied when memory is low.
- `Standstill.c` says in `boot.log` where the interface is when it has not drawn for 5 s: what it waits for, and a stack for `addr2line`.
- libass keeps every subtitle line it has drawn, up to 128 MB and more by default. `DVDSubtitlesLibass.cpp` limits it to 8 MB.

## Build traps

- Enums are short on Vita: FFmpeg needs `-fno-short-enums` and headers processed by `enum32.py`.
- SQLite with `SQLITE_OS_OTHER` disables mutexes: it needs `SQLITE_MUTEX_PTHREADS` and the change in `vendor/`.
- Paths start with `ux0:` or `app0:`, not `/`.
- libc's iconv has no encodings; `VitaIconv.c` replaces it.
- `CLOCK_MONOTONIC_RAW` is declared but unsupported: video would stay at zero.
- `-Wl,--no-warnings` also hides missing symbols. Do not use it.
- libturbojpeg contains a zlib without gzip, so `-lz` must come first in the link.
- `vita-elf-create` needs about 4 KB free between code and data; `link.sh` adds the gap.
- IPTV Simple is linked into `eboot.bin`, with `dlopen`/`dlsym` handled in `VitaCompat.c`. The `.so` in the package is a placeholder.
- After changing a Kodi source file, remove its entry from `obj/state.json` to force `ubuild.py` to rebuild it.
