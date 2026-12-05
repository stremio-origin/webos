#!/bin/bash
# tools/warp/build.sh [webos]: the built-in Cloudflare WARP (tools/warp/warp.go) as build/webos/libsbwarp.so, loaded by the
# app when WARP is on (core/netproxy.c). Needs Go (GO=path/to/go) and zig (ZIG), as tools/build-engine.sh.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
GO="${GO:-go}"; ZIG="${ZIG:?ZIG: the zig compiler}"
T="$ROOT/build/warp-tc"; mkdir -p "$T" "$ROOT/build/webos"
printf '#!/bin/sh\nexec "%s" cc -target arm-linux-gnueabi.2.17 -mcpu=cortex_a9 -mfloat-abi=softfp "$@"\n' "$ZIG" > "$T/cc"; chmod +x "$T/cc"
cd "$ROOT/tools/warp"
CGO_ENABLED=1 GOOS=linux GOARCH=arm GOARM=7 CC="$T/cc" "$GO" build -trimpath -ldflags "-s -w" -buildmode=c-shared -o "$ROOT/build/webos/libsbwarp.so" .
rm -f "$ROOT/build/webos/libsbwarp.h"
ls -l "$ROOT/build/webos/libsbwarp.so"
