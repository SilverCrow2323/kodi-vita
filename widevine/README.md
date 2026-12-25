# Widevine for Kodi Vita

A runtime that runs the user's unmodified 32-bit ARM `libwidevinecdm.so`, and a
patch that puts it under InputStream Adaptive (ISA).

Built into this Kodi by `isa.sh`, and tested on one Vita.

| | |
|---|---|
| Runtime, adapter and ISA's patched decrypter | tested on Linux with a stand-in module |
| All of ISA (Omega) with the runtime | runs on a Vita; clear and ClearKey DASH also play in Vita3K |
| Kernel bridge `kodi_cdm.skprx` | runs on a Vita |
| Google's real module, 4.10.2662.3 | runs unmodified under qemu-arm: loads, makes licence requests, starts again, and decodes clear H.264 to the same pictures as FFmpeg |
| The download, from Google | gets that module, on Linux and on a Vita |
| Real licences on a Vita | a song played in full; a 508x254 video started, and played on after skipping |
| Long playback of protected video, its speed, closing it and starting another | not checked |

## How it fits together

```
add-on -> Kodi -> InputStream Adaptive -> media::CdmAdapter (adapter/)
   -> service thread -> ELF loader and glibc stand-ins (runtime/)
   -> libwidevinecdm.so -> decrypted sample -> ISA -> Kodi's own decoders
```

- `runtime/`: from VitaSurf, branch `wv-speed`, commit `1935152` (GPLv2).
  Changed in names and paths, and `cdm_fetch` to need only curl and zlib. `vproc` has the cached `/proc/self/maps`.
- `adapter/cdm_service`: one thread makes every call into the module, which is
  loaded once per process. If the module aborts or hangs, callers get errors
  and Widevine stays off until Kodi is restarted; Kodi itself goes on.
- `adapter/vita_cdm_adapter`: ISA's `media::CdmAdapter` over that. A licence's
  keys have arrived when `UpdateSession` returns, as ISA expects.
- `adapter/cdm_reserve`: keeps the module's addresses before the heap grows.
- `patches/`: for the ISA commit in `inputstream.adaptive.commit`. Besides the
  build, a sample that was not wholly decrypted is an error (upstream can hide a
  failed part of a `cbcs` sample), and a stream being opened keeps its
  representation when the CDM refuses its key (upstream frees it, and crashes).
- Some licences let video out of the module only as pictures. ISA then uses the
  module's own decoder, as on a computer (`DecryptAndDecodeFrame`).

## Where the module comes from

It is Google's, and is never in this repository or a release. It is the same
32-bit ARM file InputStream Helper downloads on a Raspberry Pi, where Linux can
load it directly.

When a stream needs Widevine and there is no module, ISA asks whether to get it
from Google (`adapter/cdm_get`). If the user agrees, `runtime/cdm_fetch`
downloads a Chrome OS recovery image, checks it, takes the module out and
deletes the image. VitaSurf took about 36 minutes for this on a Vita, and it
needs 1.3 GB free. Stopping it keeps what was downloaded, and playing the
stream again carries on. The stream then opens, unless its address has expired
meanwhile, or there is no memory left for the module until Kodi restarts.

A user can also copy the file to `ux0:data/kodi-spdw/cdm/libwidevinecdm.so`.

A module of Widevine's size also needs `kubridge.skprx` under `*KERNEL` in
`ux0:tai/config.txt`.

## How it is built into Kodi

- `isa.sh` patches and builds ISA, then joins it into one object whose names are
  local but for its entry points. `dlopen` and `dlsym` in `VitaCompat.c` give
  Kodi those. Everything is without `-fPIC`: `vita-elf-create` refuses its
  relocations.
- `main.cpp` calls `cdm_reserve` before vitaGL takes the free memory.
- `package.sh` puts `kodi_cdm.skprx` in the VPK's root.
- The module goes in `ux0:data/kodi-spdw/cdm`, ISA's `special://home/cdm`.

An add-on then uses ISA as anywhere else:

```python
li.setProperty("inputstream", "inputstream.adaptive")
li.setProperty("inputstream.adaptive.license_type", "com.widevine.alpha")
li.setProperty("inputstream.adaptive.license_key",
               "https://licence.example/path|Content-Type=application/octet-stream|R{SSM}|")
```

## To find out on hardware

- Whether destroying an instance after each playback is safe there too, as it
  is under qemu. VitaSurf keeps its instances until it exits.
- The time a frame takes to decrypt (VitaSurf measured 1.6 to 3.2 ms), and to
  decode in the module.
- Whether a licence renewal, which holds the service thread, starves playback.
- The colours of a picture the module decoded: it does not say which standard
  they use, ISA does not read it from the stream, and Kodi then guesses BT.601
  for a small picture.

## Tests

```bash
widevine/tests/run.sh
```

```bash
widevine/tests/run-decrypter.sh
```

```bash
widevine/tests/fetch-test.sh
```

The first needs `gcc-arm-linux-gnueabihf`, `g++-arm-linux-gnueabihf` and
`qemu-user`, the last `mke2fs` and the headers of libcurl and zlib. The first
two fetch the sources they need. None uses Widevine. `adapter-test real MODULE
DIR`, from the first, tries a module you have; it contacts no server.
