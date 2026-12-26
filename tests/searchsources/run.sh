#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT HUP INT TERM
awk '/^static void live\(void\) \{/{p=1} /^\/\* the QR for typing/{p=0} p{print} /^static void refresh_source\(void\)/{print}' "$ROOT/src/screens/search.c" > "$TMP/search-functions.inc"
cc -std=c99 -Wall -Wextra -Wno-misleading-indentation -I"$TMP" "$ROOT/tests/searchsources/test.c" -o "$TMP/test"
"$TMP/test"
