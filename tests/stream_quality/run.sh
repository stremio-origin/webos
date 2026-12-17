#!/bin/bash
set -eu
cd "$(dirname "$0")/../.."
mkdir -p build
cc -std=gnu11 -O1 -g -ffunction-sections -fdata-sections -Wl,--gc-sections \
  -DSB_BEST_PURE -Isrc -Ithird_party/cjson ${SB_ASAN:+-fsanitize=address,undefined --param asan-globals=0} \
  tests/stream_quality/test.c src/core/best.c -lm -o build/test-stream-quality
build/test-stream-quality
