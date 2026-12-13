#!/bin/sh
# The Vita app's portable parts on this PC: the vault core (src/core) against the golden vaults, the
# sites' readers against saved answers, both fed broken input (fuzz_test.c); the GIF decoder
# (gif_test.c) and the picture decoder (src/media/image.c, image_test.c) against saved files and broken
# copies of them.
set -e
cd "$(dirname "$0")/.."
out="${TMPDIR:-/tmp}/lv-vita-test"
fixtures=tests/fixtures
# build NAME SOURCES...: tests/NAME_test.c with the sources named, into $out-NAME
build() {
  name=$1; shift
  ${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers \
    -o "$out-$name" "tests/${name}_test.c" "$@" -lm
}
build core src/core/vault.c src/core/lvcrypt.c && "$out-core" "$fixtures"
build booru src/core/booru.c src/core/json.c && "$out-booru"
build manga src/core/manga.c src/core/json.c && "$out-manga"
build discover src/core/discover.c src/core/json.c && "$out-discover"
build conv src/core/conv.c src/core/json.c && "$out-conv"
build favmerge src/core/favmerge.c && "$out-favmerge"
build fuzz src/core/booru.c src/core/manga.c src/core/json.c src/core/vault.c src/core/lvcrypt.c && "$out-fuzz" "$fixtures"
build mediainfo src/core/mediainfo.c && "$out-mediainfo" tests/media
build gif && "$out-gif" tests/gif
# (the picture decoder needs libpng, libjpeg-turbo and libwebp's headers: skipped, and said, without them)
if printf '#include <png.h>\n#include <turbojpeg.h>\n#include <webp/decode.h>\n' | ${CC:-cc} -E - >/dev/null 2>&1; then
  # (the libraries' own complaints about the broken copies, thousands of lines, aren't shown)
  build image src/media/image.c -lpng -lturbojpeg -ljpeg -lwebp && "$out-image" tests/image 2>/dev/null
else
  echo "image: skipped (no libpng, libjpeg-turbo or libwebp headers here)"
fi
# The Wi-Fi page (tools/wifi_page.html) in Chromium against a stand-in for the Vita's server: needs
# python3, node and Playwright with its Chromium (skipped, and said, without them)
pw=$(node -e 'try{console.log(require.resolve("playwright"))}catch{try{console.log(require("path").join(require("child_process").execSync("npm root -g").toString().trim(),"playwright","index.js"))}catch{}}' 2>/dev/null)
if command -v python3 >/dev/null && [ -n "$pw" ] && [ -f "$pw" ]; then
  d=$(mktemp -d); port=$((20000 + $$ % 20000))
  python3 tests/wifi/stand_in.py tools/wifi_page.html $port "$d" & srv=$!
  sleep 1
  r=0; node tests/wifi/page_test.mjs "$pw" "http://127.0.0.1:$port/" "$d" || r=$?
  kill $srv; rm -rf "$d"; [ $r = 0 ]
else
  echo "wifi page: skipped (no python3, node or Playwright here)"
fi
