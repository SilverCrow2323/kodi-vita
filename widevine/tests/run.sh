#!/usr/bin/env bash
# The Widevine runtime's tests, on Linux: Kodi's adapter, the ELF loader and
# the glibc stand-ins, with a stand-in module and no part of Widevine.
#
# On ARM, under qemu-arm, the runtime's own loader loads the module, as on the
# Vita. Natively dlopen does, with the sanitizers watching the adapter.
#
# Needs gcc-arm-linux-gnueabihf, g++-arm-linux-gnueabihf, qemu-user, g++, git.
#   tests/run.sh [OUT_DIR]
# ISA=DIR uses a checkout of InputStream Adaptive that has the patch;
# otherwise the commit the patch is for is fetched. VERBOSE=1 shows the log.
set -eo pipefail
R=$(cd "$(dirname "$0")/.." && pwd)
OUT=${1:-$(mktemp -d)}
[ $# -gt 0 ] || trap 'rm -rf "${OUT:?}"' EXIT
mkdir -p "$OUT"
ISA_COMMIT=$(cat "$R/patches/inputstream.adaptive.commit")

if [ -z "$ISA" ]; then
  ISA=$OUT/isa
  if [ ! -d "$ISA" ]; then
    git init -q "$ISA"
    git -C "$ISA" fetch -q --depth 1 https://github.com/xbmc/inputstream.adaptive "$ISA_COMMIT"
    git -C "$ISA" checkout -q FETCH_HEAD
    git -C "$ISA" apply "$R/patches/inputstream.adaptive-omega.patch"
  fi
fi
INC="-DISA_VITA_CDM -I$ISA/lib/cdm -I$R/adapter -I$R/runtime"
API="-I$ISA/lib/cdm/cdm/media/cdm/api"
ADAPTER="$R/adapter/cdm_service.cc $R/adapter/vita_cdm_adapter.cc
  $ISA/lib/cdm/cdm/debug.cpp $R/tests/adapter-test.cc"
# cdm_adapter.h's other classes are not this code's to warn about
WARN="-Wall -Wextra -Wno-unused-parameter"
FAILED=0

# build NAME CC CXX RUNTIME FLAGS...: OUT/NAME/adapter-test and its modules
build() {
  local d=$OUT/$1 cc=$2 cxx=$3 runtime=$4 f v pids=() p
  shift 4
  mkdir -p "$d"
  for f in $ADAPTER; do
    $cxx "$@" $WARN -std=c++17 $INC -c "$f" -o "$d/$(basename "$f").o" & pids+=($!)
  done
  for f in $runtime; do
    $cc "$@" $WARN -std=gnu99 -I"$R/runtime" -c "$R/runtime/$f.c" -o "$d/$f.c.o" & pids+=($!)
  done
  for v in 10 11 12; do
    mkdir -p "$d/$v"
    $cxx "$@" -w -std=c++17 -fPIC -shared -fvisibility=hidden -fno-exceptions -fno-rtti \
      -static-libstdc++ -static-libgcc -DFAKE_INTERFACE=$v $API \
      -Wl,-z,separate-code -Wl,-z,max-page-size=0x10000 \
      -o "$d/$v/libfakecdm.so" "$R/tests/fake-cdm.cpp" -lpthread & pids+=($!)
  done
  for p in "${pids[@]}"; do wait "$p"; done
  $cxx "$@" -o "$d/adapter-test" "$d"/*.o -lpthread -lm -ldl
}

# run NAME RUNNER CASE MODULE [ENV...]
run() {
  local d=$OUT/$1 runner=$2 case=$3 module=$4 log
  shift 4
  log=$d/$case-$(echo "$module $*" | cksum | cut -d' ' -f1).log
  mkdir -p "$d/store"
  if env "$@" timeout 60 $runner "$d/adapter-test" "$case" "$module" \
      "$(mktemp -d "$d/store/XXXXXX")/a/b/" >"$log" 2>&1; then
    echo "$(basename "$d"): $(tail -1 "$log") $*"
    [ -z "$VERBOSE" ] || cat "$log"
  else
    echo "$(basename "$d"): FAILED: $case $*"
    tail -30 "$log"
    return 1
  fi
}

# in the background; collect waits for all
PIDS=()
go() { run "$@" & PIDS+=($!); }
collect() {
  local p
  for p in "${PIDS[@]}"; do wait "$p" || FAILED=1; done
  PIDS=()
}

cases() {
  local d=$OUT/$1 c v
  for v in 10 11 12; do go "$1" "$2" playback "$d/$v/libfakecdm.so" INTERFACE=$v; done
  for c in bad-samples decoder licences threads hang; do go "$1" "$2" $c "$d/11/libfakecdm.so"; done
  go "$1" "$2" no-file "$d/nothing.so" GOOD="$d/11/libfakecdm.so"
  echo "this is a text, not a library" > "$d/text.so"
  go "$1" "$2" not-elf "$d/text.so" GOOD="$d/11/libfakecdm.so"
  collect
}

ARM="-O1 -g"
for m in arm thumb; do
  build $m arm-linux-gnueabihf-gcc arm-linux-gnueabihf-g++ \
    "cdm_log elf_arm glibc_shim vproc" $ARM -m$m &
  PIDS+=($!)
done
build asan gcc g++ cdm_log -O1 -g -fsanitize=address,undefined \
  -fno-sanitize=vptr -fno-sanitize-recover=undefined & # a CDM has no run-time types
PIDS+=($!)
build tsan gcc g++ cdm_log -O1 -g -fsanitize=thread &
PIDS+=($!)
collect
[ $FAILED = 0 ] || { echo "the build failed"; exit 1; }

QEMU="qemu-arm -L /usr/arm-linux-gnueabihf"
for m in arm thumb; do
  cases $m "$QEMU"
  # laid out a segment at a time, as a module of Widevine's size is
  go $m "$QEMU" playback "$OUT/$m/11/libfakecdm.so" INTERFACE=11 CDM_SEGMENTED=1
  # the runtime catches what a module's abort() would do to the process
  go $m "$QEMU" abort "$OUT/$m/11/libfakecdm.so"
  go $m "$QEMU" tabort "$OUT/$m/11/libfakecdm.so"
  # a 64-bit module, and one cut short
  go $m "$QEMU" wrong-arch "$OUT/asan/11/libfakecdm.so" GOOD="$OUT/$m/11/libfakecdm.so"
  head -c 9000 "$OUT/$m/11/libfakecdm.so" > "$OUT/$m/short.so"
  go $m "$QEMU" not-loaded "$OUT/$m/short.so" GOOD="$OUT/$m/11/libfakecdm.so"
  collect
done
cases asan "env ASAN_OPTIONS=detect_leaks=0"
cases tsan "setarch -R"

# the runtime's own tests, from VitaSurf: the stand-ins against glibc, and
# the loader on modules with words changed
CC="arm-linux-gnueabihf-gcc $ARM -marm -std=gnu99 -w -I$R/runtime"
$CC -static -Wl,--wrap=vsnprintf -o "$OUT/shim-test" "$R/tests/shim-test.c" \
  "$OUT"/arm/{glibc_shim,elf_arm,cdm_log,vproc}.c.o -lpthread -lm
$CC -static -o "$OUT/elf-fuzz" "$R/tests/elf-fuzz.c" \
  "$OUT"/arm/{elf_arm,vproc}.c.o -lpthread
# -g0: with the build's path in it, each place would fuzz another module
$CC -g0 -fPIC -shared -nostartfiles -Wl,-z,max-page-size=0x1000 -Wl,-z,separate-code \
  -Wl,--hash-style=both -o "$OUT/small.so" "$R/tests/small-module.c"
qemu-arm "$OUT/shim-test" > "$OUT/shim.log" 2>&1 & PIDS+=($!)
qemu-arm "$OUT/elf-fuzz" "$OUT/small.so" "${ROUNDS:-4000}" "${SEED:-1}" \
  > "$OUT/fuzz.log" 2>&1 & PIDS+=($!)
CDM_SEGMENTED=1 qemu-arm "$OUT/elf-fuzz" "$OUT/small.so" "${ROUNDS:-4000}" "${SEED:-1}" \
  > "$OUT/fuzz-segmented.log" 2>&1 & PIDS+=($!)
collect
cat "$OUT/shim.log" "$OUT/fuzz.log" "$OUT/fuzz-segmented.log"

[ $FAILED = 0 ] || { echo "FAILED"; exit 1; }
echo "all passed"
