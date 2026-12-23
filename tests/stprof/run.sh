#!/bin/bash
# tests/stprof/run.sh : the account's Stremio profiles, and the move of this app's own to them (src/core/stprof.c, profiles.c)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-deprecated-declarations -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/tests/profiles/stub" -I"$ROOT/tests/sbx/stub" -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$ROOT/third_party/crypto" \
  "$ROOT/tests/stprof/test_stprof.c" "$ROOT/src/core/store.c" "$ROOT/src/core/profiles.c" "$ROOT/src/core/stprof.c" "$ROOT/src/core/profsync.c" "$ROOT/src/core/profcarry.c" "$ROOT/src/core/sbx.c" "$ROOT/src/core/sbrand.c" \
  "$ROOT/third_party/cjson/cJSON.c" "$ROOT/third_party/crypto/sbcrypto.c" "$ROOT/third_party/crypto/aes.c" "$ROOT/third_party/crypto/sha256.c" -lz -lm -lpthread -o "$ROOT/build/stprof_test"
"$ROOT/build/stprof_test"
