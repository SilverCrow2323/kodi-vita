#!/usr/bin/env bash
# Pillow come moduli interni di Python: pillow.sh <sorgente Pillow 10.4.0> <prefix> -> <prefix>/lib/libpillow.a
set -e; S=$1; P=$2; O=$(dirname "$0")/obj/pil; mkdir -p "$O"; O=$(realpath "$O"); rm -f "$O"/*.o
F="-O2 -w -D_GNU_SOURCE -DNDEBUG -fwrapv -ffunction-sections -fdata-sections -DHAVE_LIBJPEG -DHAVE_LIBZ -DPILLOW_VERSION=\"10.4.0\" -DHAVE_UNISTD_H -I$P/include/python3.11 -I$P/include -I$P/include/freetype2 -I$S/src/libImaging -I$S/src"
for f in "$S"/src/libImaging/*.c "$S"/src/{_imaging,_imagingft,_imagingmath,_imagingmorph,decode,encode,map,outline,path}.c; do arm-vita-eabi-gcc $F -c "$f" -o "$O/$(basename "$(dirname "$f")")_$(basename "$f" .c).o"; done
rm -f "$P/lib/libpillow.a"; arm-vita-eabi-ar rcs "$P/lib/libpillow.a" "$O"/*.o; echo OK Pillow
