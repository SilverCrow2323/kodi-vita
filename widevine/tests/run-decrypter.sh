#!/usr/bin/env bash
# InputStream Adaptive's own Widevine decrypter, with the patch, over the
# runtime (decrypter-test.cc). Native, with the sanitizers.
# Fetches InputStream Adaptive, Kodi's add-on headers, Bento4 and RapidJSON.
#   tests/run-decrypter.sh [OUT_DIR]
# ISA, KODI, BENTO4 (an install prefix), RAPIDJSON: directories to use instead.
set -eo pipefail
R=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:-$(mktemp -d)}
[ $# -gt 0 ] || trap 'rm -rf "${OUT:?}"' EXIT
mkdir -p "$OUT/obj" "$OUT/module"

fetch() { # DIR URL REF
  [ -d "$1" ] && return
  git init -q "$1"
  git -C "$1" fetch -q --depth 1 "$2" "$3"
  git -C "$1" checkout -q FETCH_HEAD
}
if [ -z "$ISA" ]; then
  ISA=$OUT/isa
  if [ ! -d "$ISA" ]; then
    fetch "$ISA" https://github.com/xbmc/inputstream.adaptive \
      "$(cat "$R/patches/inputstream.adaptive.commit")"
    git -C "$ISA" apply "$R/patches/inputstream.adaptive-omega.patch"
  fi
fi
if [ -z "$KODI" ]; then
  KODI=$OUT/kodi
  fetch "$KODI" https://github.com/xbmc/xbmc Omega
fi
if [ -z "$BENTO4" ]; then
  BENTO4=$OUT/bento4
  if [ ! -d "$BENTO4" ]; then
    fetch "$OUT/bento4-src" https://github.com/xbmc/Bento4 1.6.0-641-3-Omega
    cmake -S "$OUT/bento4-src" -B "$OUT/bento4-build" -DBUILD_APPS=OFF \
      -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$BENTO4" \
      -DCMAKE_POLICY_VERSION_MINIMUM=3.5 > "$OUT/bento4.log"
    cmake --build "$OUT/bento4-build" -j "$(nproc)" --target install >> "$OUT/bento4.log" 2>&1
  fi
fi
if [ -z "$RAPIDJSON" ]; then
  RAPIDJSON=$OUT/rapidjson
  fetch "$RAPIDJSON" https://github.com/Tencent/rapidjson 5ec44fb9206695e5293f610b0a46d21851d0c966
fi

# gc-sections: SrvBroker names parts of the add-on that are not in this test
CF="-O1 -g -w -ffunction-sections -fdata-sections -fsanitize=address,undefined
  -fno-sanitize=vptr -fno-sanitize-recover=undefined -DISA_VITA_CDM
  -I$ISA/src -I$ISA/lib/cdm -I$R/adapter -I$R/runtime -I$BENTO4/include
  -I$RAPIDJSON/include -I$KODI/xbmc/addons/kodi-dev-kit/include"
PIDS=()
for f in "$R"/tests/decrypter-test.cc "$R"/adapter/{cdm_get,cdm_service,vita_cdm_adapter}.cc \
    "$ISA"/lib/cdm/cdm/debug.cpp \
    "$ISA"/src/decrypters/widevine/{WVDecrypter,WVCdmAdapter,WVCencSingleSampleDecrypter,CdmFixedBuffer,CdmTypeConversion}.cpp \
    "$ISA"/src/decrypters/Helpers.cpp "$ISA"/src/{SrvBroker,CompSettings,CompKodiProps,CompResources}.cpp \
    "$ISA"/src/utils/{Base64Utils,DigestMD5Utils,FileUtils,StringUtils,Utils,CryptoUtils,UrlUtils}.cpp; do
  [ -f "$f" ] || continue
  g++ -std=c++17 $CF -c "$f" -o "$OUT/obj/$(basename "$f").o" & PIDS+=($!)
  [ $((${#PIDS[@]} % $(nproc))) != 0 ] || { for p in "${PIDS[@]}"; do wait "$p"; done; PIDS=(); }
done
gcc $CF -c "$ISA/src/decrypters/widevine/jsmn.c" -o "$OUT/obj/jsmn.o" & PIDS+=($!)
gcc $CF -c "$R/runtime/cdm_log.c" -o "$OUT/obj/cdm_log.o" & PIDS+=($!)
for p in "${PIDS[@]}"; do wait "$p"; done
g++ -w -g -std=c++17 -fPIC -shared -fvisibility=hidden -fno-exceptions -fno-rtti \
  -DFAKE_INTERFACE=10 -I"$ISA/lib/cdm/cdm/media/cdm/api" \
  -o "$OUT/module/libwidevinecdm.so" "$R/tests/fake-cdm.cpp" -lpthread
g++ -fsanitize=address,undefined -Wl,--gc-sections -o "$OUT/decrypter-test" "$OUT"/obj/*.o \
  "$BENTO4/lib/libap4.a" -lpthread -ldl
ASAN_OPTIONS=detect_leaks=0 timeout 60 "$OUT/decrypter-test" "$OUT/module" "$(mktemp -d)"
