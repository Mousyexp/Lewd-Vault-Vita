#!/bin/sh
# build-jpeg.sh [PREFIX CROSS [CFLAGS...]]: libjpeg-turbo with its NEON code, into deps/jpeg. VitaSDK's own has none of
# it, and nearly every picture in the app is a JPEG: a comic's page takes a fifth less time to decode with this one, a
# small picture to make half. Run it once in VitaSDK's image (docs/GUIDE.md, "Building it"); without it the app links
# VitaSDK's. The files are those of its CMakeLists.txt, for a 32-bit ARM. (Its source is the one Ubuntu's own package
# is made from, or deps/libjpeg-turbo-2.1.5.tar.gz if you've put it there.)
set -eu
here="$(cd "$(dirname "$0")/.." && pwd)"
prefix=${1:-$here/deps/jpeg}; cross=${2:-arm-vita-eabi-}
[ $# -lt 2 ] || shift 2
ver=2.1.5
sha=254f3642b04e309fee775123133c6464181addc150499561020312ec61c1bf7c
tag="$ver $(cksum < "$0")"
[ -f "$prefix/lib/libjpeg.a" ] && [ "$(cat "$prefix/.ver" 2>/dev/null)" = "$tag" ] && { echo "libjpeg-turbo $ver: already built"; exit 0; }
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
if [ -f "$here/deps/libjpeg-turbo-$ver.tar.gz" ]; then cp "$here/deps/libjpeg-turbo-$ver.tar.gz" "$work/j.tar.gz"
else
  for u in "http://archive.ubuntu.com/ubuntu/pool/main/libj/libjpeg-turbo/libjpeg-turbo_$ver.orig.tar.gz" "https://downloads.sourceforge.net/libjpeg-turbo/libjpeg-turbo-$ver.tar.gz"; do
    curl -fsSL -o "$work/j.tar.gz" "$u" && echo "$sha  $work/j.tar.gz" | sha256sum -c - >/dev/null 2>&1 && break
  done
fi
echo "$sha  $work/j.tar.gz" | sha256sum -c -
mkdir "$work/s" "$work/o"
tar -C "$work/s" --strip-components=1 -xzf "$work/j.tar.gz"
cat > "$work/s/jconfig.h" <<X
#define JPEG_LIB_VERSION 62
#define LIBJPEG_TURBO_VERSION $ver
#define LIBJPEG_TURBO_VERSION_NUMBER 2001005
#define C_ARITH_CODING_SUPPORTED 1
#define D_ARITH_CODING_SUPPORTED 1
#define MEM_SRCDST_SUPPORTED 1
#define WITH_SIMD 1
#define BITS_IN_JSAMPLE 8
X
cat > "$work/s/jconfigint.h" <<X
#define BUILD "vita"
#undef inline
#define INLINE __inline__ __attribute__((always_inline))
#define THREAD_LOCAL
#define PACKAGE_NAME "libjpeg-turbo"
#define VERSION "$ver"
#define SIZEOF_SIZE_T 4
#define HAVE_BUILTIN_CTZL
#define FALLTHROUGH __attribute__((fallthrough));
X
sed 's/@COPYRIGHT_YEAR@/2023/' "$work/s/jversion.h.in" > "$work/s/jversion.h"
sed 's/^#cmakedefine.*//' "$work/s/simd/arm/neon-compat.h.in" > "$work/s/simd/arm/neon-compat.h"
# (every Vita has NEON: known from the start, not found out by each thread anew)
sed -i 's/^static THREAD_LOCAL unsigned int simd_support = ~0;/static unsigned int simd_support = JSIMD_NEON;/; s/^static THREAD_LOCAL /static /' "$work/s/simd/arm/aarch32/jsimd.c"
grep -q '^static unsigned int simd_support = JSIMD_NEON;' "$work/s/simd/arm/aarch32/jsimd.c"
f="-std=gnu11 -O3 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -ffunction-sections -fdata-sections -w -I$work/s -I$work/s/simd/arm $*"
cd "$work/s"
{
  for c in $(sed -n '/^set(JPEG_SOURCES/,/)/p' CMakeLists.txt | tr -d '()' | tr ' ' '\n' | grep '\.c$') jaricom.c jcarith.c jdarith.c; do echo "$c"; done
  for c in jcgray jcphuff jcsample jdmerge jdsample jfdctfst jidctred jquanti jdcolor jfdctint; do echo "simd/arm/$c-neon.c"; done
  for c in jchuff-neon.c jsimd_neon.S jsimd.c; do echo "simd/arm/aarch32/$c"; done
} | xargs -P "$(nproc)" -L 1 sh -c 'exec '"$cross"'gcc '"$f"' -c "$1" -o '"$work"'/o/"$(echo "$1" | tr /. __)".o' sh
[ "$(ls "$work/o" | wc -l)" -eq 64 ] || { echo "libjpeg-turbo: not all of it was built"; exit 1; }
mkdir -p "$prefix/lib" "$prefix/include"
rm -f "$prefix/lib/libjpeg.a"
"${cross}ar" rcs "$prefix/lib/libjpeg.a" "$work"/o/*.o
cp jpeglib.h jmorecfg.h jerror.h jconfig.h "$prefix/include/"
echo "$tag" > "$prefix/.ver"
echo "libjpeg-turbo $ver: $prefix"
