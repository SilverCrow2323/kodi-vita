#!/usr/bin/env bash
# Moduli C di Python mancanti: pymods.sh <sorgente cpython-vita> <prefix> -> <prefix>/lib/libpymods.a
# gli addon che calcolano non devono fermare gli altri (patches/cpython-gil.patch)
grep -q request_gil_drop "$1/Python/ceval_gil.h" || git -C "$1" apply "$(realpath "$(dirname "$0")")/patches/cpython-gil.patch"
set -e; S=$1; P=$2; O=$(dirname "$0")/obj/py; mkdir -p "$O"; O=$(realpath "$O"); rm -f "$O"/*.o
F="-O2 -w -D_GNU_SOURCE -DNDEBUG -fwrapv -ffunction-sections -fdata-sections -I$P/include/python3.11 -I$P/include/python3.11/internal -I$S/Include/internal -I$P/include"
for f in "$S"/Modules/_sqlite/*.c; do arm-vita-eabi-gcc $F -DMODULE_NAME='"sqlite3"' -DPy_BUILD_CORE_MODULE -I"$S/Modules/_sqlite" -c "$f" -o "$O/sq_$(basename "$f" .c).o"; done
for m in _bz2module _lzmamodule pyexpat audioop; do arm-vita-eabi-gcc $F -DPy_BUILD_CORE_MODULE -c "$S/Modules/$m.c" -o "$O/$m.o"; done
# pyexpat con la sua libreria interna (simboli PyExpat_*): deve combaciare con _elementtree
X="-I$S/Modules/expat -DHAVE_EXPAT_CONFIG_H -DXML_POOR_ENTROPY -DXML_STATIC"
for m in xmlparse xmlrole xmltok; do arm-vita-eabi-gcc $X $F -c "$S/Modules/expat/$m.c" -o "$O/ex_$m.o"; done; arm-vita-eabi-gcc $X $F -DPy_BUILD_CORE_MODULE -c "$S/Modules/pyexpat.c" -o "$O/pyexpat.o"
# ciclo dell'interprete con i salti calcolati: il pacchetto di VitaSDK e' compilato senza
arm-vita-eabi-gcc $F -O3 -std=gnu11 -mtune=cortex-a9 -mfpu=neon -DPy_BUILD_CORE -DHAVE_COMPUTED_GOTOS=1 -DUSE_COMPUTED_GOTOS=1 -I"$S/Python" -c "$S/Python/ceval.c" -o "$O/../ceval.o"; arm-vita-eabi-ar r "$P/lib/libpython3.11.a" "$O/../ceval.o"
rm -f "$P/lib/libpymods.a"; arm-vita-eabi-ar rcs "$P/lib/libpymods.a" "$O"/*.o; echo OK moduli Python
