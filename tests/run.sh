#!/bin/sh
# The Vita app's portable parts on this PC: the vault core (src/core) against the golden vaults, the
# sites' readers against saved answers, both fed broken input (fuzz_test.c); the GIF decoder
# (gif_test.c) and the picture decoder (src/media/image.c, image_test.c) against saved files and broken
# copies of them; the video player and the Browser's downloads (src/media, src/core/net.c); the Google
# Drive sync (src/core/drive.c, drive_files.c, drive_sync.c) and how it puts two devices' lists together (fold.c, lists.c).
set -e
cd "$(dirname "$0")/.."
out="${TMPDIR:-/tmp}/lv-vita-test"
fixtures=tests/fixtures
# Nobody's Google key in the code or in how it's built: everyone puts in their own (docs/GUIDE.md, "Google Drive")
if grep -rlE '[0-9]{6,}-[a-z0-9]{20,}\.apps\.googleusercontent\.com|GOCSPX-[A-Za-z0-9_-]{20,}|LV_GOOGLE_TV' AGENTS.md README.md CMakeLists.txt .github src tools docs tests --exclude=run.sh; then
  echo "A Google key, or a way for one to get into a build: see the files above"; exit 1
fi
# Every site's icon is in the package (they're listed there one by one)
for f in sites/*.png ui/*.png decor/*.png decor/*.tsv tools/fonts/letters/*; do
  [ ! -f "$f" ] || grep -q "FILE $f " CMakeLists.txt || { echo "Not in the package (CMakeLists.txt): $f"; exit 1; }
done
# build NAME SOURCES...: tests/NAME_test.c with the sources named, into $out-NAME. (It ends the run itself when that fails: "build x && ..." wouldn't, set -e or not)
build() {
  name=$1; shift
  ${CC:-cc} -std=c11 -D_DEFAULT_SOURCE -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers \
    -o "$out-$name" "tests/${name}_test.c" "$@" -lm || { echo "tests/${name}_test.c couldn't be built"; exit 1; }
}
# (the small sums everything drawn is made of, against the C library's; the pictures with round corners, against how they were first made.
#  -ffp-contract=off: a compiler may round a product and a sum in one go, in one of the two and not the other; the Vita's processor can't)
build quick -std=gnu11 -fno-builtin && "$out-quick"
build rounded -std=gnu11 -ffp-contract=off && "$out-rounded"
build core -D_GNU_SOURCE src/core/vault.c src/core/lvcrypt.c src/core/pcsync.c src/core/json.c && "$out-core" "$fixtures"
build booru src/core/booru.c src/core/json.c && "$out-booru"
build manga src/core/manga.c src/core/json.c && "$out-manga"
build discover src/core/discover.c src/core/json.c && "$out-discover"
build conv src/core/conv.c src/core/json.c && "$out-conv"
# (a torrent by way of each of the five Debrid services, all made up, and which torrents are wanted)
build debrid -D_GNU_SOURCE src/core/booru.c src/core/shows.c src/core/logos.c src/core/json.c -lpthread && "$out-debrid"
build shows -D_GNU_SOURCE src/core/shows.c src/core/logos.c src/core/booru.c src/core/json.c && "$out-shows"
# (a show's own logo: where one's to be had, and what the pages that have one name)
build logos -D_GNU_SOURCE src/core/logos.c && "$out-logos"
build tmdb -D_GNU_SOURCE src/core/booru.c src/core/json.c && "$out-tmdb"
# (from one Vita to another, made up here: one that breaks off, answers late, is full or says no)
build near -std=gnu11 -D_GNU_SOURCE src/core/near.c -lpthread && "$out-near"
build subs src/core/subs.c && "$out-subs"
build jav -D_GNU_SOURCE src/core/jav.c src/core/shows.c src/core/logos.c src/core/booru.c src/core/json.c src/core/vault.c src/core/lvcrypt.c && "$out-jav"
build comics -D_GNU_SOURCE src/core/comics.c src/core/shows.c src/core/logos.c src/core/manga.c src/core/booru.c src/core/json.c && "$out-comics"
build favmerge src/core/favmerge.c && "$out-favmerge"
# (two devices' lists made one: its rules, made-up months on several devices, memory running out, damaged lists)
build fold -std=gnu11 -D_GNU_SOURCE src/core/lvcrypt.c && "$out-fold" "$fixtures"
# (memory running out and the card failing, at every place where the vault's core asks for either)
build scarce -D_GNU_SOURCE -include tests/scarce.h src/core/vault.c src/core/lvcrypt.c src/core/pcsync.c src/core/json.c src/core/favmerge.c && "$out-scarce" "$fixtures"
# (memory running out while a site's answer is read)
build scarce_read -D_GNU_SOURCE -include tests/scarce.h src/core/booru.c src/core/manga.c src/core/json.c && "$out-scarce_read"
build fuzz src/core/booru.c src/core/manga.c src/core/json.c src/core/vault.c src/core/lvcrypt.c && "$out-fuzz" "$fixtures"
build mediainfo src/core/mediainfo.c && "$out-mediainfo" tests/media tests/media/front.mp4 3.5 32 24 tests/media/short.webm 12.25 32 24 tests/media/upright.mp4 1 90 160 tests/media/turned.mp4 1 90 160
build gif && "$out-gif" tests/gif
# (the picture decoder needs libpng, libjpeg-turbo and libwebp's headers: skipped, and said, without them)
if printf '#include <png.h>\n#include <stdio.h>\n#include <jpeglib.h>\n#include <webp/encode.h>\n' | ${CC:-cc} -E - >/dev/null 2>&1; then
  # (the libraries' own complaints about the broken copies, thousands of lines, aren't shown)
  # (an AVIF's read by FFmpeg: its pictures' part is skipped, and said, without that)
  if printf '#include <libavcodec/avcodec.h>\n' | ${CC:-cc} -E - >/dev/null 2>&1; then avif="-DAVIF src/media/avif.c -lavcodec -lavutil"; else avif=; echo "image: AVIF skipped (no FFmpeg headers here)"; fi
  build image src/media/image.c src/media/resize.c $avif -lpng -ljpeg -lwebp && "$out-image" tests/image 2>/dev/null
  # (a show's wide picture made of its poster, blurred and shaded: to the bit what it was when each pixel was worked out by itself;
  #  and as the Vita works it out, eight at a time, where there's a compiler and an emulator for that)
  build wide -std=gnu11 -ffp-contract=off -D_GNU_SOURCE -lpng -lwebp && "$out-wide"
  if command -v arm-linux-gnueabihf-gcc >/dev/null && command -v qemu-arm-static >/dev/null; then
    arm-linux-gnueabihf-gcc -std=gnu11 -D_GNU_SOURCE -O3 -mcpu=cortex-a9 -mfpu=neon -idirafter /usr/include -idirafter "/usr/include/$(${CC:-cc} -print-multiarch)" -static -o "$out-wide-arm" tests/wide_test.c -Wl,--unresolved-symbols=ignore-all -lm && qemu-arm-static "$out-wide-arm"
  else echo "wide: as the Vita does it skipped (no ARM compiler or emulator here)"; fi
  build webpanim src/media/webpanim.c -lwebp && "$out-webpanim" tests/webp
  # (a comic's pages: which are fetched and made first, on a made-up site and card where everything goes wrong)
  build pages -std=gnu11 -Wno-clobbered -Wno-format-truncation src/media/image.c src/media/resize.c src/core/manga.c src/core/json.c -lpng -ljpeg -lwebp -lpthread && "$out-pages"
  # (a show's logo made to fit a banner, and the names lettered for those that have none)
  if command -v pkg-config >/dev/null && pkg-config --exists freetype2; then
    build letter -D_GNU_SOURCE $(pkg-config --cflags freetype2) src/media/mark.c src/media/letter.c -lpng -lwebp $(pkg-config --libs freetype2) && "$out-letter" tools/fonts/letters 2>/dev/null
  else echo "letter: skipped (no FreeType here)"; fi
else
  echo "image, webpanim, pages, letter: skipped (no libpng, libjpeg-turbo or libwebp headers here)"
fi
# (which picture of a video is for which refresh of the screen)
build pace && "$out-pace"
# (the memory small pictures are cut from: no two share a page, and all of it comes back)
build pieces && "$out-pieces"
# (small jobs and a page's threads, begun by helpers)
build aside -D_GNU_SOURCE -lpthread && "$out-aside"
# (the large textures kept from page to page: none is anyone's twice, none is lost, none kept when memory's short)
build bigs -D_GNU_SOURCE -lpthread && "$out-bigs"
# (a picture made as small as it's drawn, as it comes from the decoder)
build less && "$out-less"
# (sound at twice the speed: its pitch kept, no clicks)
build stretch && "$out-stretch"
# The video player (player_test.c), and the downloads it plays from (net_test.c, stream_test.c, heads_test.c, against a
# site that breaks off, is busy or expires: tests/net/stand_in.py): tests/player/vita.h stands in for the
# Vita's own headers. They need FFmpeg and its libraries, or libcurl and python3 (skipped, and said,
# without them)
sdk=$(mktemp -d)
for h in vita2d psp2/audioout psp2/avplayer psp2/gxm psp2/rtc psp2/sysmodule psp2/videodec psp2/io/devctl psp2/io/dirent psp2/io/fcntl \
  psp2/io/stat psp2/net/net psp2/net/netctl psp2/kernel/cpu psp2/kernel/processmgr psp2/kernel/sysmem psp2/kernel/threadmgr; do
  mkdir -p "$sdk/$(dirname $h)"; echo "#include \"$PWD/tests/player/vita.h\"" >"$sdk/$h.h"
done
has() { for h; do echo "#include <$h>"; done | ${CC:-cc} -E - >/dev/null 2>&1; }
# (a video played while it comes: the download and the rule for when to play, on made-up lines in made-up time; and one that comes in
#  pieces: its lists, each piece's place, its key, damaged ones)
hlsd=$(mktemp -d) # (such a one, for the tests further down too)
if has openssl/evp.h; then
  build buffer -std=gnu11 -I"$sdk" src/media/hls.c -lcrypto -lpthread
  d=$(mktemp -d); r=0; "$out-buffer" "$d" || r=$?; rm -rf "$d"; [ $r = 0 ]
  ! command -v ffmpeg >/dev/null || sh tests/hls_media.sh "$hlsd"
  build hls -std=gnu11 src/media/hls.c -lcrypto
  if [ -f "$hlsd/hls_p.m3u8" ]; then "$out-hls" "$hlsd"; else "$out-hls"; fi
else
  echo "buffer, hls: skipped (no OpenSSL headers here)"
fi
# (the threads' waiting for each other)
build cond -std=gnu11 -I"$sdk" -lpthread && "$out-cond"
# (and their locks, with the system's semaphores used up as well)
build locks -std=gnu11 -I"$sdk" -lpthread && "$out-locks"
# (what the Vita writes down of an app that closed by itself, read at the next start)
if has zlib.h; then build dump -std=gnu11 -lz && "$out-dump"; else echo "dump: skipped (no zlib headers here)"; fi
# (what each thread was at, left on the card as it goes)
build trail -std=gnu11 src/core/trail.c -lpthread && "$out-trail"
# (whose turn it is on the cores: no job holds a frame up for long)
build threads -std=gnu11 -I"$sdk" -lpthread && "$out-threads"
# (the list of open files: no file to two threads at once, on a list as unlocked as the C library's)
build files -std=gnu11 src/core/files.c -lpthread && "$out-files"
# (what everything on the screen moves by)
build motion -std=gnu11 -I"$sdk" && "$out-motion"
# (lists gone through with a direction held)
build hold -std=gnu11 -I"$sdk" && "$out-hold"
# (the fingers on the screen: every tap found, and nothing else taken for one)
build touch && "$out-touch"
# (what the Wi-Fi check goes by)
build speed -lpthread && "$out-speed"
# (the Library's moving previews, as the GPU reads them)
build blocks src/media/blocks.c && "$out-blocks"
# (the moving previews as they are kept on the card: read back whole, and what is cut off or damaged refused)
build reel -D_GNU_SOURCE src/media/reel.c src/core/lvcrypt.c && "$out-reel"
# (the memory card's own upkeep)
build card -I"$sdk" src/core/card.c && "$out-card"
# (the Library's kept copies, many to a file: what's put there comes back as it was, or not at all; memory and card failing at every place)
build shelf -std=gnu11 -D_GNU_SOURCE -include tests/scarce.h src/core/shelf.c src/core/lvcrypt.c -lpthread && "$out-shelf"
# (the Library's cards decoded before they're wanted: what's gone on with, what makes room for what, and one vault left for another)
build ahead -std=gnu11 -D_GNU_SOURCE src/core/shelf.c src/core/lvcrypt.c -lpthread && "$out-ahead"
if command -v ffmpeg >/dev/null && has libavformat/avformat.h libavcodec/avcodec.h libswresample/swresample.h libswscale/swscale.h; then
  build player -std=gnu11 -DLV_FF_MOV -I"$sdk" src/core/lvcrypt.c src/core/card.c src/media/bigmem.c src/media/vmem.c -lavformat -lavcodec -lswresample -lswscale -lavutil -lpthread
  d=$(mktemp -d); sh tests/player_media.sh "$d"; mv "$hlsd/pieces.ts" "$d/"
  # (what FFmpeg says of a download broken off is no news)
  r=0; "$out-player" "$d" 2>"$d/said" || { r=$?; cat "$d/said"; }
  rm -rf "$d"; [ $r = 0 ]
  # (a picture out of a far video: shot.c)
  shd=$(mktemp -d); sh tests/shot_media.sh "$shd"
  build shot -std=gnu11 src/media/shot.c -lavformat -lavcodec -lavutil -lm && { "$out-shot" "$shd" 2>"$shd/said" || { r=$?; cat "$shd/said"; exit $r; }; }
  rm -rf "$shd"
  # (and what's saved of one that came in pieces: an MP4 of the same pictures and sound)
  build remux -std=gnu11 src/media/remux.c -lavformat -lavcodec -lavutil && "$out-remux" "$hlsd"
else
  echo "player: skipped (no FFmpeg or its libraries here)"
fi
if command -v python3 >/dev/null && has curl/curl.h openssl/ssl.h; then
  port=$((20000 + ($$ + 1) % 12000))
  for t in net stream heads; do
    build $t -std=gnu11 -Wno-incompatible-pointer-types -I"$sdk" $([ $t != stream ] || echo src/media/hls.c) -lcurl -lssl -lcrypto -lpthread
    d=$(mktemp -d); n=0; r=0; run=
    # (its tests four at a time, each with a site of its own: they wait a lot)
    for k in $("$out-$t" list); do
      ( export LV_FILES="$hlsd"; python3 tests/net/stand_in.py $((port + n)) & srv=$!
        sleep 1; mkdir "$d/$k"; r=0
        "$out-$t" "http://127.0.0.1:$((port + n))" "$d/$k" $k >"$d/$k.txt" 2>&1 || r=$?
        kill $srv; exit $r ) & run="$run $!"
      n=$((n + 1))
      [ $((n % 4)) != 0 ] || { for p in $run; do wait $p || r=1; done; run=; }
    done
    for p in $run; do wait $p || r=1; done
    [ $r = 0 ] && echo "$t: ok ($n tests)" || cat "$d"/*.txt
    rm -rf "$d"; [ $r = 0 ]
    port=$((port + n))
  done
  # (the Google Drive sync, against a Drive that goes wrong now and then: its parts four at a time as well. Memory, the card and
  #  the connection fail where the test says; small pieces, so that a big file needn't be big)
  wrap=; for f in malloc calloc realloc strdup fopen fread fwrite fclose rename remove lv_http_req lv_http_req_file lv_many_req; do wrap="$wrap -Wl,--wrap=$f"; done
  build drive -std=gnu11 -D_GNU_SOURCE -DCHUNK=524288u -DSMALL=262144u -fno-builtin-strdup -Wno-incompatible-pointer-types -Wno-format-truncation -I"$sdk" \
    src/core/drive_files.c src/core/drive_sync.c src/core/md5.c src/core/fold.c src/core/lists.c src/core/lists_card.c \
    src/core/net.c src/core/json.c src/core/favmerge.c src/core/vault.c src/core/lvcrypt.c $wrap -lcurl -lssl -lcrypto -lpthread
  d=$(mktemp -d); n=0; r=0; run=
  for k in $("$out-drive" list); do
    ( mkdir "$d/$k"
      python3 -I tests/drive_mock.py $((port + n)) "$d/$k/pc" "$d/$k/drive" --quiet & srv=$!
      sleep 1; r=0
      "$out-drive" "http://127.0.0.1:$((port + n))" "$d/$k" $k >"$d/$k.txt" 2>&1 || r=$?
      kill $srv; exit $r ) & run="$run $!"
    n=$((n + 1))
    [ $((n % 4)) != 0 ] || { for p in $run; do wait $p || r=1; done; run=; }
  done
  for p in $run; do wait $p || r=1; done
  [ $r = 0 ] && echo "drive: ok ($n parts)" || cat "$d"/*.txt
  rm -rf "$d"; [ $r = 0 ]
else
  echo "net, stream, heads, drive: skipped (no python3 or libcurl here)"
fi
rm -rf "$sdk" "$hlsd"
# The two pages the Vita serves over Wi-Fi (tools/wifi_page.html, drive_page.html, as tools/embed-wifi-page.py puts them into
# the app) in Chromium against a stand-in for its server: needs python3, node and Playwright with its Chromium (skipped,
# and said, without them)
pw=$(node -e 'try{console.log(require.resolve("playwright"))}catch{try{console.log(require("path").join(require("child_process").execSync("npm root -g").toString().trim(),"playwright","index.js"))}catch{}}' 2>/dev/null)
if command -v python3 >/dev/null && [ -n "$pw" ] && [ -f "$pw" ]; then
  python3 tools/embed-wifi-page.py --check
  d=$(mktemp -d); port=$((20000 + $$ % 12000)); r=0; run=
  for t in page:wifi_page key:drive_page; do
    ( mkdir "$d/${t%:*}"
      python3 tools/embed-wifi-page.py ${t#*:}.html >"$d/${t%:*}.html"
      python3 tests/wifi/stand_in.py "$d/${t%:*}.html" $port "$d/${t%:*}" & srv=$!
      sleep 1; r=0
      node tests/wifi/${t%:*}_test.mjs "$pw" "http://127.0.0.1:$port/" "$d/${t%:*}" || r=$?
      kill $srv; exit $r ) & run="$run $!"
    port=$((port + 1))
  done
  for p in $run; do wait $p || r=1; done
  rm -rf "$d"; [ $r = 0 ]
else
  echo "wifi pages: skipped (no python3, node or Playwright here)"
fi
