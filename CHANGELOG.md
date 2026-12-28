# Changelog

Every build installs over the one before it. Settings, favourites and add-ons stay in `ux0:data/kodi-spdw/`.
Builds 12 to 15 were tested in the Vita3K emulator, without graphics. They are not confirmed on a real console yet.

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
