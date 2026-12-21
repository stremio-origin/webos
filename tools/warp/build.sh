#!/bin/bash
# The built-in Cloudflare WARP (tools/warp/warp.go) as a library the app loads when WARP is on (core/netproxy.c).
#   tools/warp/build.sh [webos]          -> build/webos/libsbwarp.so (ARMv7 soft-float, glibc; Samsung takes the same one). Needs Go and zig (ZIG)
#   tools/warp/build.sh android <abi>    -> build/android-jni/<abi>/libsbwarp.so (armeabi-v7a, arm64-v8a, x86_64). Needs Go and ANDROID_HOME's NDK
# Go: GO=path/to/go, 1.26 or newer (go.mod).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
GO="${GO:-go}"; TARGET="${1:-webos}"
cd "$ROOT/tools/warp"
case "$TARGET" in
  webos)
    ZIG="${ZIG:?ZIG: the zig compiler}"
    T="$ROOT/build/warp-tc"; mkdir -p "$T" "$ROOT/build/webos"
    printf '#!/bin/sh\nexec "%s" cc -target arm-linux-gnueabi.2.17 -mcpu=cortex_a9 -mfloat-abi=softfp "$@"\n' "$ZIG" > "$T/cc"; chmod +x "$T/cc"
    OUT="$ROOT/build/webos/libsbwarp.so"
    CGO_ENABLED=1 GOOS=linux GOARCH=arm GOARM=7 CC="$T/cc" "$GO" build -trimpath -ldflags "-s -w" -buildmode=c-shared -o "$OUT" . ;;
  android)
    ABI="${2:-armeabi-v7a}"
    : "${ANDROID_HOME:=${ANDROID_SDK_ROOT:-}}"; [ -n "$ANDROID_HOME" ] || { echo "Set ANDROID_HOME"; exit 1; }
    NDK="${ANDROID_NDK:-$ANDROID_HOME/ndk/27.2.12479018}"; BIN="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
    case "$ABI" in
      armeabi-v7a) A=(GOARCH=arm GOARM=7); CC="$BIN/armv7a-linux-androideabi24-clang" ;;
      arm64-v8a)   A=(GOARCH=arm64);       CC="$BIN/aarch64-linux-android24-clang" ;;
      x86_64)      A=(GOARCH=amd64);       CC="$BIN/x86_64-linux-android24-clang" ;;
      *) echo "abi?"; exit 1 ;;
    esac
    OUT="$ROOT/build/android-jni/$ABI/libsbwarp.so"; mkdir -p "$(dirname "$OUT")"
    env CGO_ENABLED=1 GOOS=android "${A[@]}" CC="$CC" "$GO" build -trimpath -ldflags "-s -w -extldflags=-Wl,-soname,libsbwarp.so" -buildmode=c-shared -o "$OUT" . ;;
  *) echo "tools/warp/build.sh [webos | android <abi>]"; exit 1 ;;
esac
rm -f "${OUT%.so}.h"
ls -l "$OUT"
