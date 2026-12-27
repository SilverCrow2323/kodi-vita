#!/usr/bin/env bash
# InputStream Adaptive, with Widevine, built into Kodi (the Vita has no .so libraries):
#   isa.sh <work> <prefix> <kodi> -> <prefix>/lib/libisa.o
# Everything in it but its three entry points is made local. Its classes, its
# Bento4 and pugixml, and its copy of Kodi's add-on headers would otherwise be
# merged by name, without a word, with Kodi's and IPTV Simple's.
set -euo pipefail
W=$(realpath "$1") P=$(realpath "$2") K=$(realpath "$3") T=$(cd "$(dirname "$0")" && pwd); J=${JOBS:-$(nproc)}
I=$W/src/isa O=$W/build/isa; mkdir -p "$W"/{src,build,log}
fetch() { # DIR URL REF
  [ -d "$1" ] || { git init -q "$1.new"; git -C "$1.new" fetch -q --depth 1 "$2" "$3"; git -C "$1.new" -c advice.detachedHead=false checkout -q FETCH_HEAD; mv "$1.new" "$1"; }; }
run() { local log=$W/log/$1; shift; "$@" >"$log" 2>&1 || { tail -20 "$log"; echo "ERROR: see $log"; exit 1; }; }
fetch "$W/src/bento4" https://github.com/xbmc/Bento4 1.6.0-641-3-Omega
C=$(cat "$T/widevine/patches/inputstream.adaptive.commit")
fetch "$I" https://github.com/xbmc/inputstream.adaptive "$C"
# the patch as it is now, on the commit it is for
git -C "$I" reset -q --hard "$C"; git -C "$I" clean -qfd; git -C "$I" apply "$T/widevine/patches/inputstream.adaptive-omega.patch"
Q=$O/prefix; mkdir -p "$Q/kodi"
TC=(-DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5)
F="-w -mtune=cortex-a9 -mfpu=neon -ffunction-sections -fdata-sections -I$Q/include -I$P/include -I$W/src/pugixml/src"
run isa-bento4 cmake -S "$W/src/bento4" -B "$O/bento4" "${TC[@]}" -DBUILD_APPS=OFF -DCMAKE_INSTALL_PREFIX="$Q" -DCMAKE_CXX_FLAGS="$F"
run isa-bento4 cmake --build "$O/bento4" -j"$J" --target install
arm-vita-eabi-g++ -std=gnu++17 -Os $F -c "$W/src/pugixml/src/pugixml.cpp" -o "$O/pugixml.o"
rm -f "$Q/lib/libpugixml.a"; arm-vita-eabi-ar rcs "$Q/lib/libpugixml.a" "$O/pugixml.o"
# what ISA's build takes from Kodi's
cat > "$Q/kodi/KodiConfig.cmake" <<K
set(KODI_INCLUDE_DIR $K/xbmc/addons/kodi-dev-kit/include/kodi)
set(CORE_SYSTEM_NAME vita)
macro(build_addon target prefix libs)
  add_library(\${target} STATIC \${\${prefix}_SOURCES})
  target_link_libraries(\${target} \${\${libs}})
endmacro()
K
run isa-configure cmake -S "$I" -B "$O/isa" "${TC[@]}" -DKodi_DIR="$Q/kodi" -DCMAKE_PREFIX_PATH="$Q" \
  -DCMAKE_FIND_ROOT_PATH_MODE_{INCLUDE,LIBRARY,PACKAGE}=BOTH \
  -DPUGIXML_INCLUDE_DIRS="$W/src/pugixml/src" -DPUGIXML_LIBRARIES="$Q/lib/libpugixml.a" -DBENTO4_INCLUDE_DIR="$Q/include" -DBENTO4_LIBRARY="$Q/lib/libap4.a" -DRAPIDJSON_INCLUDES="$P/include" \
  -DENABLE_VITA_CDM=ON -DVITA_CDM_DIR="$T/widevine" -DVITA_CDM_DATA="ux0:data/kodi-spdw/cdm" -DBUILD_TESTING=OFF -DCMAKE_CXX_STANDARD=17 \
  -DCMAKE_C_FLAGS="$F" -DCMAKE_CXX_FLAGS="$F"
run isa cmake --build "$O/isa" -j"$J"
# one object, its COMDAT groups dissolved: the linker joins those by name even where the names are local
arm-vita-eabi-ld -r --force-group-allocation -o "$O/all.o" --whole-archive "$O/isa/libinputstream.adaptive.a" --no-whole-archive \
  --start-group $(find "$O/isa/lib" -name '*.a') "$Q"/lib/lib{ap4,pugixml}.a --end-group -u cdm_reserve
E="ADDON_Create ADDON_GetTypeVersion ADDON_GetTypeMinVersion"
arm-vita-eabi-objcopy $(printf -- '--redefine-sym %s=isa_%s ' $(for e in $E; do echo $e $e; done)) "$O/all.o" "$O/named.o"
arm-vita-eabi-objcopy $(printf -- '--keep-global-symbol=isa_%s ' $E) --keep-global-symbol=cdm_reserve "$O/named.o" "$P/lib/libisa.o"
echo "OK InputStream Adaptive"
# the kernel plugin that answers the module's own Linux system calls
run cdm-bridge cmake -S "$T/widevine" -B "$O/bridge" -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="-I$P/include" -DCMAKE_EXE_LINKER_FLAGS="-L$P/lib"
run cdm-bridge cmake --build "$O/bridge"
cp "$O/bridge/kodi_cdm.skprx" "$P/lib/"; echo "OK kodi_cdm.skprx"
