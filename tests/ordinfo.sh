#!/bin/sh
# Run the real CacheRDD ORDINFO callback over a disposable DBFCDX work area.
# No Caché server or C binding required. Put Harbour's hbmk2 on PATH.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# Include the production constants and callback, excluding the network driver.
sed -n '1,/^ANNOUNCE CACHERDD/{ /^ANNOUNCE CACHERDD/!p; }
  /^STATIC FUNCTION CACHE_ORDERINDEX(/,/^STATIC FUNCTION CACHE_ORDLSTCLEAR(/{ /^STATIC FUNCTION CACHE_ORDLSTCLEAR(/!p; }' cacherdd.prg > "$tmp/check.prg"
cat tests/ordinfo.prg >> "$tmp/check.prg"
hbmk2 "$tmp/check.prg" -i"$PWD" -gtstd -quiet -o"$tmp/check"
(cd "$tmp" && ./check)
