#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
g++ -std=c++17 -Wall -Wextra -Werror -O2 -I. tests/test_raster_languages.cpp -o "$tmp/generate"
"$tmp/generate" "$tmp"
python3 tests/check_xl.py "$tmp"
if command -v gs >/dev/null 2>&1; then
 for f in "$tmp"/generated-*.ps; do
   gs -q -dSAFER -dBATCH -dNOPAUSE -sDEVICE=nullpage "$f"
 done
 echo 'PostScript interpreted by Ghostscript (mono/RGB, 300/600 dpi, two pages each)'
else
 echo 'Ghostscript not installed; PS interpreter check skipped'
fi
