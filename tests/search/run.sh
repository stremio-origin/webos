#!/bin/bash
set -eu
cd "$(dirname "$0")/../.."
mkdir -p build
cc -std=gnu11 -O1 -g -ffunction-sections -fdata-sections -Wl,--gc-sections \
  -pthread -Isrc -Ithird_party/cjson ${SB_ASAN:+-fsanitize=address,undefined --param asan-globals=0} \
  tests/search/test.c src/core/anime_index.c third_party/cjson/cJSON.c -lm -o build/test-search
build/test-search tests/search
if [ -s assets/anime.tsv ]; then build/test-search assets; fi
