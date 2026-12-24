#!/bin/bash
# tests/streamwide/run.sh : many stream addons asked at once, some of them dead, while the catalogs load (the real net.c)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
CURL=(); [ "$(uname)" = Darwin ] && CURL=(-DSB_MAC -lcurl)
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -O1 -g -fsanitize=${SAN:-address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" $(sdl2-config --cflags) \
  "$ROOT/tests/streamwide/test.c" "$ROOT/src/core/net.c" "$ROOT/third_party/cjson/cJSON.c" $(sdl2-config --libs) ${CURL[@]+"${CURL[@]}"} -lpthread -ldl -o "$ROOT/build/streamwide_test"
python3 "$ROOT/tests/streamwide/server.py" 8931 & S=$!; trap 'kill $S' EXIT
"$ROOT/build/streamwide_test" http://127.0.0.1:8931
