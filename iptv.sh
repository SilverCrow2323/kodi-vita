#!/usr/bin/env bash
# IPTV Simple Client come componente interno (su Vita non esistono librerie .so): iptv.sh <pvr.iptvsimple> <pugixml> <kodi> <prefix>
set -e; S=$1; X=$2; K=$3; P=$4; T=$(cd "$(dirname "$0")" && pwd); O=$T/obj/iptv; mkdir -p "$O"; rm -f "$O"/*.o
patch -d "$S" -p1 -N -r- < "$T/patches/iptvsimple-vita.patch" >/dev/null || true
# "kodi" rinominato: le classi inline del kit addon non si mescolano con quelle del programma
F="-std=gnu++17 -Os -w -mtune=cortex-a9 -mfpu=neon -ffunction-sections -fdata-sections -DTARGET_POSIX -DTARGET_VITA -D_GNU_SOURCE -DNDEBUG -DBUILD_KODI_ADDON -DADDON_GLOBAL_VERSION_MAIN_USED -DADDON_GLOBAL_VERSION_GENERAL_USED -DADDON_GLOBAL_VERSION_FILESYSTEM_USED -DADDON_GLOBAL_VERSION_NETWORK_USED -DADDON_GLOBAL_VERSION_TOOLS_USED -DADDON_INSTANCE_VERSION_PVR_USED -DIPTV_VERSION=21.11.0 -Dkodi=kodi_iptv -I$S/src -I$X/src -I$T/overlay/xbmc -I$T/compat -I$K/xbmc -I$K/xbmc/addons/kodi-dev-kit/include -I$P/include"
printf '%s\n' "$X/src/pugixml.cpp" $(find "$S/src" -name '*.cpp') | xargs -P2 -I{} sh -c 'arm-vita-eabi-g++ '"$F"' -c "{}" -o "'"$O"'/$(basename "{}").o"'
rm -f "$P/lib/libiptvsimple.a"; arm-vita-eabi-ar rcs "$P/lib/libiptvsimple.a" "$O"/*.o; echo "OK IPTV Simple"
