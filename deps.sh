#!/usr/bin/env bash
# Dipendenze di Kodi 21.3 per PS Vita -> ./work/prefix. Serve VITASDK impostato.
# Uso: ./deps.sh [cartella]   (NO_FFMPEG=1 per saltare FFmpeg)
set -euo pipefail
: "${VITASDK:?imposta VITASDK}"; export PATH="$VITASDK/bin:$PATH"
T=$(cd "$(dirname "$0")" && pwd); W=$(realpath -m "${1:-$T/work}"); P=$W/prefix; J=${JOBS:-$(nproc)}
mkdir -p "$W"/{src,build,log,pk} "$P"/{lib,include}
CC=arm-vita-eabi-gcc CXX=arm-vita-eabi-g++ AR=arm-vita-eabi-ar
R=https://github.com/vitasdk/packages/releases/download/master
for p in vitaGL vitaShaRK libmathneon SceShaccCgExt taihen kubridge zlib cpython3 curl openssl-1.1.1 freetype fribidi harfbuzz libass libjpeg-turbo libpng libxml2 xz bzip2 expat tinyxml2 libogg libvorbis zstd; do
  [ -s "$W/pk/$p.txz" ] || curl -fsSL -o "$W/pk/$p.txz" "$R/$p.tar.xz"; tar xf "$W/pk/$p.txz" -C "$P"; done; echo "OK pacchetti VitaSDK"
get(){ [ -d "$W/src/$3" ] || git -c advice.detachedHead=false clone -q --depth 1 -b "$2" "$1" "$W/src/$3"; }
get https://github.com/fmtlib/fmt 9.1.0 fmt; get https://github.com/gabime/spdlog v1.12.0 spdlog
get https://github.com/taglib/taglib v1.13.1 taglib; get https://github.com/Tencent/rapidjson master rapidjson
get https://github.com/google/flatbuffers v23.3.3 flatbuffers; get https://github.com/graeme-hill/crossguid master crossguid
get https://github.com/xbmc/libdvdnav master libdvdnav; get https://github.com/xbmc/libdvdread master libdvdread
[ -d "$W/src/pcre-8.39" ] || tar xf "$T/vendor/pcre3_8.39.orig.tar.bz2" -C "$W/src"
[ -d "$W/src/lzo-2.10" ] || tar xf "$T/vendor/lzo2_2.10.orig.tar.gz" -C "$W/src"
[ -d "$W/src/libcdio-2.1.0" ] || tar xf "$T/vendor/libcdio_2.1.0.orig.tar.bz2" -C "$W/src"
cm(){ local n=$1 d=$2; shift 2
  { cmake -S "$W/src/$d" -B "$W/build/$n" -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$P" -DCMAKE_PREFIX_PATH="$P" "-DCMAKE_FIND_ROOT_PATH=$P;$VITASDK/arm-vita-eabi" -DBUILD_SHARED_LIBS=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 "$@" && cmake --build "$W/build/$n" -j"$J" && cmake --install "$W/build/$n"; } >"$W/log/$n" 2>&1 || { echo "ERRORE $n, vedi $W/log/$n"; exit 1; }; echo "OK $n"; }
# il pacchetto curl gia' pronto usa simboli di OpenSSL 1.0.2: va ricompilato con 1.1.1
get https://github.com/curl/curl curl-8_17_0 curl; rm -f "$P/lib/libcurl.a"
cm curl curl -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DENABLE_IPV6=OFF -DCURL_DISABLE_SOCKETPAIR=ON -DHAVE_FCNTL_O_NONBLOCK=OFF -DHAVE_PIPE2=OFF -DCMAKE_C_FLAGS=-DOPENSSL_NO_UI_CONSOLE -DENABLE_THREADED_RESOLVER=OFF -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF -DCURL_CA_BUNDLE=none -DCURL_CA_PATH=none -DCURL_USE_LIBPSL=OFF -DCURL_USE_OPENSSL=ON -DCURL_ZSTD=ON -DCMAKE_REQUIRED_FLAGS=-pthread -DOPENSSL_ROOT_DIR="$P" -DOPENSSL_USE_STATIC_LIBS=ON
cm fmt fmt -DFMT_TEST=OFF -DFMT_DOC=OFF
cm spdlog spdlog -DCMAKE_CXX_FLAGS=-U__STRICT_ANSI__ -DSPDLOG_FMT_EXTERNAL=ON -DSPDLOG_BUILD_EXAMPLE=OFF -DSPDLOG_NO_THREAD_ID=ON
cm taglib taglib -DBUILD_TESTING=OFF -DBUILD_BINDINGS=OFF -DBUILD_EXAMPLES=OFF
cm pcre pcre-8.39 -DPCRE_SUPPORT_UTF=ON -DPCRE_SUPPORT_UNICODE_PROPERTIES=ON -DPCRE_BUILD_PCREGREP=OFF -DPCRE_BUILD_TESTS=OFF
cm lzo lzo-2.10 -DENABLE_STATIC=ON -DENABLE_SHARED=OFF
cp "$T/vendor/sqlite/sqlite3.h" "$P/include"; get https://github.com/SonicMastr/cpython-vita 3.11 cpython; "$T/pymods.sh" "$W/src/cpython" "$P"
get https://github.com/python-pillow/Pillow 10.4.0 pillow; "$T/pillow.sh" "$W/src/pillow" "$P"
[ -d "$W/src/pycryptodomex" ] || { curl -fsSL -o "$W/pk/pycryptodomex.tgz" https://files.pythonhosted.org/packages/source/p/pycryptodomex/pycryptodomex-3.23.0.tar.gz; echo "71909758f010c82bc99b0abf4ea12012c98962fbf0583c2164f8b84533c2e4da  $W/pk/pycryptodomex.tgz" | sha256sum -c --quiet; tar xf "$W/pk/pycryptodomex.tgz" -C "$W/src"; mv "$W/src/pycryptodomex-3.23.0" "$W/src/pycryptodomex"; }; "$T/pycrypto.sh" "$W/src/pycryptodomex" "$P"
get https://github.com/zeux/pugixml v1.14 pugixml; get https://github.com/kodi-pvr/pvr.iptvsimple Omega iptvsimple
O=$W/build/small; mkdir -p "$O"; cd "$O"
$CC -O2 -DSQLITE_OS_OTHER=1 -DSQLITE_THREADSAFE=1 -DSQLITE_MUTEX_PTHREADS -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_WAL -DSQLITE_TEMP_STORE=3 -DSQLITE_ENABLE_COLUMN_METADATA -c "$T/vendor/sqlite/sqlite3.c"; rm -f "$P/lib/libsqlite3.a"; $AR rcs "$P/lib/libsqlite3.a" sqlite3.o; cp "$T/vendor/sqlite/sqlite3.h" "$P/include"; echo "OK sqlite"
for f in tinystr tinyxml tinyxmlerror tinyxmlparser; do $CXX -O2 -DTIXML_USE_STL -c "$T/vendor/tinyxml/$f.cpp"; done; $AR rcs "$P/lib/libtinyxml.a" tiny*.o; cp "$T"/vendor/tinyxml/*.h "$P/include"; echo "OK tinyxml"
for f in fstrcmp fmemcmp fstrcasecmp fstrcmpi nmalloc; do $CC -O2 -w -D_GNU_SOURCE -I"$T/vendor/fstrcmp" -c "$T/vendor/fstrcmp/lib/$f.c"; done; $AR rcs "$P/lib/libfstrcmp.a" fstr*.o fmem*.o nmalloc.o; cp "$T/vendor/fstrcmp/lib/fstrcmp.h" "$P/include"; echo "OK fstrcmp"
mkdir -p stub; vita-libs-gen "$T/vendor/stub/SceShaccCg.yml" stub >/dev/null 2>&1 && make -C stub >/dev/null 2>&1 && cp stub/libSceShaccCg_stub.a "$P/lib/" && echo "OK stub SceShaccCg" || echo "stub SceShaccCg: uso quello dell'SDK"
cd "$W"; cp -r src/rapidjson/include/rapidjson src/flatbuffers/include/flatbuffers "$P/include/"; mkdir -p "$P/include/crossguid" "$P/include/cdio"
sed 's/\r$//;0,/#include/s//#include <cstdint>\n#include/' src/crossguid/include/crossguid/guid.hpp > "$P/include/crossguid/guid.hpp"; cp src/libcdio-2.1.0/include/cdio/*.h "$P/include/cdio/"
cmake -S src/flatbuffers -B build/flatc -DCMAKE_BUILD_TYPE=Release -DFLATBUFFERS_BUILD_TESTS=OFF >log/flatc 2>&1 && cmake --build build/flatc --target flatc -j"$J" >>log/flatc 2>&1; echo "OK flatc (PC)"
if [ -z "${NO_FFMPEG:-}" ]; then
  get https://github.com/FFmpeg/FFmpeg n6.0.1 ffmpeg; sed -i -E "s/\\b01([bf:])/11\\1/g" src/ffmpeg/libavcodec/arm/mlpdsp_armv5te.S; sed -i 's#require_pkg_config libxml2 libxml-2.0 libxml2/libxml/xmlversion.h xmlCheckVersion#require libxml2 libxml/xmlversion.h xmlCheckVersion -lxml2 -llzma -lz -lm#' src/ffmpeg/configure; git -C src/ffmpeg apply "$T/patches/ffmpeg-hls-vita.patch" || true; mkdir -p build/ffmpeg; cd build/ffmpeg
  # libpostproc (GPL) si compila a parte; il resto e' LGPL perche' OpenSSL 1.1.1 non e' compatibile con --enable-gpl
  FC=(--prefix="$P" --enable-cross-compile --cross-prefix=arm-vita-eabi- --arch=armv7-a --cpu=cortex-a9 --target-os=none --enable-neon --disable-shared --enable-static --disable-runtime-cpudetect --disable-programs --disable-doc --disable-debug --disable-avdevice --disable-devices --disable-encoders --disable-muxers --enable-encoder=aac,wmav2,png,mjpeg --enable-muxer=adts,asf,ipod,spdif --enable-version3 --enable-pthreads --enable-zlib --extra-cflags="-O2 -D_GNU_SOURCE -D_BSD_SOURCE -I$P/include -I$P/include/libxml2 -I$T/compat -mfloat-abi=hard -fno-short-enums" --extra-ldflags="-L$P/lib -Wl,-q" --pkg-config=false)
  { ../../src/ffmpeg/configure "${FC[@]}" --disable-everything --enable-gpl --enable-postproc --disable-network && make -j"$J" && make install \
    && make distclean \
    && ../../src/ffmpeg/configure "${FC[@]}" --enable-network --enable-openssl --enable-libxml2 --extra-libs="-lssl -lcrypto -lpthread -lz -lm" && make -j"$J" && make install && python3 "$T/enum32.py" "$P/include"; } >"$W/log/ffmpeg" 2>&1 || { echo "ERRORE ffmpeg"; exit 1; }; echo "OK ffmpeg"; fi
cd "$W"; get https://github.com/xbmc/xbmc 21.3-Omega xbmc; echo "OK sorgente Kodi 21.3"
"$T/isa.sh" "$W" "$P" "$W/src/xbmc"
"$T/iptv.sh" "$W/src/iptvsimple" "$W/src/pugixml" "$W/src/xbmc" "$P"
echo "Dipendenze pronte in $P"
