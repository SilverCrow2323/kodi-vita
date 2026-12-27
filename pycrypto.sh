#!/usr/bin/env bash
# PyCryptodome as a module inside Python: pycrypto.sh <source of pycryptodomex> <prefix> -> <prefix>/lib/libpycrypto.a
# (CROSS= and PYINC= build it for the computer, for its tests)
set -euo pipefail; export LC_ALL=C; T=$(cd "$(dirname "$0")" && pwd); S=$(realpath "$1"); P=$(realpath "$2"); O=${OBJ:-$T/obj/crypto}; rm -rf "$O"; mkdir -p "$O"; X=${CROSS-arm-vita-eabi-}
F="-O2 -w -DNDEBUG -D_GNU_SOURCE -DHAVE_STDINT_H -DHAVE_MEMALIGN -DSYS_BITS=${BITS:-32} -DLTC_NO_ASM -fPIC -I$S/src -I$S/src/libtom -I${PYINC:-$P/include/python3.11}"
if [ -n "$X" ]; then F=${F/-fPIC/-mtune=cortex-a9 -mfpu=neon}; else F="$F -DHAVE_UINT128"; fi
# each of its libraries is one object here, whose names get the library's: some have the same, and OpenSSL has others
python3 - "$S" > "$O/modules" <<'P'
import re, sys
text = open(sys.argv[1] + "/setup.py").read()
for name, body in re.findall(r'Extension\("Crypto\.([\w.]+)",(.*?)py_limited_api', text, re.S):
    if name not in ("Cipher._raw_aesni", "Hash._ghash_clmul"):  # a PC's processor
        print("Cryptodome." + name, *re.findall(r"src/\w+\.c", body))
P
while read -r M SRC; do
  N=${M//./_}; L=
  for c in $SRC; do o="$O/$N-$(basename "$c" .c).o"; ${X}gcc $F -c "$S/$c" -o "$o"; L="$L $o"; done
  ${X}ld -r --force-group-allocation $L -o "$O/$N.o"; rm $L
  ${X}nm --defined-only -g "$O/$N.o" | awk '$2=="T"{print $3}' | sort > "$O/$N.used"
  sed "s/.*/& ${N}__&/" "$O/$N.used" > "$O/$N.map"; sed "s/.*/${N}__&/" "$O/$N.used" > "$O/$N.keep"
  ${X}objcopy --redefine-syms="$O/$N.map" "$O/$N.o"; ${X}objcopy --keep-global-symbols="$O/$N.keep" "$O/$N.o"
  while read -r f; do echo "$M $f"; done < "$O/$N.used" >> "$O/all"
done < "$O/modules"
{ awk '{n=$1; gsub(/\./,"_",n); print "extern int " n "__" $2 "();"}' "$O/all"
  echo 'static const struct { const char *name; void *address; } functions[] = {'
  awk '{print $1 "." $2, $1, $2}' "$O/all" | sort | awk '{n=$2; gsub(/\./,"_",n); print "{ \"" $1 "\", (void *)" n "__" $3 " },"}'; echo '};'; } > "$O/table.h"
${X}gcc $F -I"$O" -c "$T/python/crypto/_vitacffi.c" -o "$O/vitacffi.o"
mkdir -p "$P/lib"; rm -f "$P/lib/libpycrypto.a"; ${X}ar rcs "$P/lib/libpycrypto.a" "$O"/*.o; echo "OK PyCryptodome, $(wc -l < "$O/all") functions"
# the Python half, for package.sh: its own but for two files, and without its tests
rm -rf "$P/lib/pycrypto"; mkdir -p "$P/lib/pycrypto/Crypto"; cp -r "$S/lib/Cryptodome" "$P/lib/pycrypto/"; rm -rf "$P/lib/pycrypto/Cryptodome/SelfTest"; find "$P/lib/pycrypto" -name '*.pyi' -delete -o -name py.typed -delete
cp "$T/python/crypto/_raw_api.py" "$P/lib/pycrypto/Cryptodome/Util/"; cp "$T/python/crypto/Crypto.py" "$P/lib/pycrypto/Crypto/__init__.py"
