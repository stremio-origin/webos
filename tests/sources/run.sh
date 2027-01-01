#!/bin/bash
# tests/sources/run.sh : the lists' "fastest" and "best quality", a torrent's verdict, and what each torrent gave here
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
${CC:-cc} -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -DSB_BEST_SEEN -Wall -Wextra -Wno-unused-parameter -Wno-unused-const-variable -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/sources/test.c" "$ROOT/src/core/best.c" "$ROOT/src/core/p2pseen.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$ROOT/build/sources_test"
"$ROOT/build/sources_test"
