# Changelog

Every build installs over the one before it. Settings, favourites and add-ons stay in `ux0:data/kodi-spdw/`.
Builds 12 to 17 were tested in the Vita3K emulator, without graphics. They are not confirmed on a real console yet.

## Next build

- **Crackling sound**: MP3 and AC3 come in pieces that do not fill the block the console plays, and the rest was filled with silence, many times a second. Now a block is played only when it is full. It is also twice as long (43 ms), so a short delay of the processor is not heard.

Tested on a PC with pieces of 777 to 2,048 samples: nothing is lost or added. Not confirmed on a real console yet.

## Build 17 (2026-12-28)

- **New name: Codi on Vita, based on Kodi.** It was Kodi on Vita. New title, icon, LiveArea and start-up screen, none of them with Kodi's logo.
- It installs over Kodi on Vita and Kodi SPDW: same app, same folder `ux0:data/kodi-spdw/`, nothing is lost.
- Kodi's name stays where it means Kodi: its version, its repository, its log files.

## Build 16 (2026-12-28)

- **H.264 videos are decoded by the video chip** of the console, up to 720p, instead of the processor. If the chip cannot do a video, or fails, playback goes on with the processor. Turn it off in SELECT, *Video and speed*.
- **Safe start**: hold L while Kodi starts, and it opens without the skin, services and TV that you added. It also happens by itself after two starts that did not finish.
- **Problem report**: SELECT, *Help* writes one file to send, without addresses, names of files and passwords.
- The SELECT menu has 8 entries instead of 17: the others are in *Video and speed* and *Help*.
- *Extras* says which add-ons were not seen playing on a Vita yet.
- The app is called Kodi on Vita on the console, too. It installs over Kodi SPDW.

Not confirmed: the video chip on a real console. It was only tried in the emulator.

## Build 15 (2026-12-28)

- **New SPDW skin**, made for the screen and the buttons of the Vita, in three styles: SPDW, Cinema and Arctic. Change it in SELECT, *Look*. Estuary is still there.
- **Extras** page in the SELECT menu: installs and removes Pluto TV, Samsung TV Plus, YouTube, RaiPlay, Arte +7 and the Quartz and Confluence skins, from the sites of their authors.
- **TV list**: the address of your own M3U list can be typed in *Extras*.
- Add-ons that ask for `inputstream.adaptive` can be installed. Only their plain streams play.
- Python has `AF_UNIX` sockets, which RaiPlay needs.
- Confluence and Quartz are no longer in the package. If one of them was in use, Kodi changes to the SPDW skin once.

Not confirmed: video playback in YouTube, RaiPlay and Arte +7.

## Build 14 (2026-12-28)

- **Faster to install**: the files of the app are in one data file, so the package has 9 files instead of almost 1,000.
- Smaller package: pictures are scaled to the screen of the Vita.
- Installing over an older build was tested: nothing is lost.

## Build 13 (2026-12-28)

Fixes written by [Breezyslasher](https://github.com/Breezyslasher) in pull request 1, without Widevine and InputStream Adaptive:

- Add-ons with very deep folders can be installed.
- SMB 2 and 3 and FTP network folders, and files over 2 GB.
- PyCryptodome, for add-ons that use encryption.
- Fixes for Live TV restarts, subtitle memory, damaged zip files and closing Kodi.
- `boot.log` says when the interface stands still, and where.

## Build 12 (2026-12-28)

- **Sound no longer stops** when the video is too heavy: late video jumps ahead instead.
- **New boot screen**, with an overall bar and one for each thing that is loading.
- Streams open faster: HLS is opened once instead of twice, and SlyGuy's Python proxy is off.
- **Home sections** in the SELECT menu: hide music, pictures, games and more.
- From pull request 1, by Breezyslasher: smoother Python add-ons, faster module search, local time, and network and folder fixes.

## Build 11 (2026-12-25)

- **Fixed invisible video**: Kodi never created the video textures on the Vita.
- **Video output** in the SELECT menu: Automatic, GPU or Compatible.

## Build 10 (2026-12-25)

First public release.

- Start-up updates, with a progress screen.
- Log and process viewers in the SELECT menu.
- Less work in the background, and faster menus.
