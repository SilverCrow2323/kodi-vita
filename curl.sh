#!/usr/bin/env bash
# curl 8.17 with OpenSSL 1.1.1: curl.sh <work> <prefix>. The package of VitaSDK is for OpenSSL 1.0.2.
set -euo pipefail; W=$(realpath "$1") P=$(realpath "$2"); J=${JOBS:-$(nproc)}; S=$W/src/curl
[ -d "$S" ] || git -c advice.detachedHead=false clone -q --depth 1 -b curl-8_17_0 https://github.com/curl/curl "$S"
# POLLPRI is the same number as POLLIN in the SDK: with data waiting, as an FTP server sends first, curl
# took a new connection for a failed one
grep -q "define POLLPRI 0" "$S/lib/select.h" || sed -i -E 's|^#include <(sys/)?poll.h>$|&\n#undef POLLPRI\n#define POLLPRI 0|' "$S/lib/select.h"
rm -f "$P/lib/libcurl.a"; mkdir -p "$W/log"
cmake -S "$S" -B "$W/build/curl" -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$P" -DCMAKE_PREFIX_PATH="$P" "-DCMAKE_FIND_ROOT_PATH=$P;$VITASDK/arm-vita-eabi" -DBUILD_SHARED_LIBS=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DENABLE_IPV6=OFF -DCURL_DISABLE_SOCKETPAIR=ON -DHAVE_FCNTL_O_NONBLOCK=OFF -DHAVE_PIPE2=OFF -DCMAKE_C_FLAGS=-DOPENSSL_NO_UI_CONSOLE -DENABLE_THREADED_RESOLVER=OFF -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF -DCURL_CA_BUNDLE=none -DCURL_CA_PATH=none -DCURL_USE_LIBPSL=OFF -DCURL_USE_OPENSSL=ON -DCURL_ZSTD=ON -DCMAKE_REQUIRED_FLAGS=-pthread -DOPENSSL_ROOT_DIR="$P" -DOPENSSL_USE_STATIC_LIBS=ON >"$W/log/curl" 2>&1
cmake --build "$W/build/curl" -j"$J" >>"$W/log/curl" 2>&1; cmake --install "$W/build/curl" >>"$W/log/curl" 2>&1; echo "OK curl"
