#!/bin/sh
# build-dav1d.sh PREFIX CROSS [CFLAGS...]: dav1d, the AV1 decoder FFmpeg uses (it has none of its own), into PREFIX,
# with the compiler CROSS-gcc. Called by build-ffmpeg.sh. dav1d's own build wants Meson, which VitaSDK's image doesn't
# have: it comes down to the few lines below (its files are those of src/meson.build, for a 32-bit ARM with NEON).
# (Its source is the one Ubuntu's own package is made from, or deps/dav1d-1.4.1.tar.xz if you've put it there.)
set -eu
here="$(cd "$(dirname "$0")/.." && pwd)"
prefix=$1; cross=$2; shift 2
ver=1.4.1
sha=8d407dd5fe7986413c937b14e67f36aebd06e1fa5cfec679d10e548476f2d5f8
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
if [ -f "$here/deps/dav1d-$ver.tar.xz" ]; then cp "$here/deps/dav1d-$ver.tar.xz" "$work/d.tar.xz"
else
  for u in "http://archive.ubuntu.com/ubuntu/pool/universe/d/dav1d/dav1d_$ver.orig.tar.xz" "https://downloads.videolan.org/pub/videolan/dav1d/$ver/dav1d-$ver.tar.xz"; do
    curl -fsSL -o "$work/d.tar.xz" "$u" && echo "$sha  $work/d.tar.xz" | sha256sum -c - >/dev/null 2>&1 && break
  done
fi
echo "$sha  $work/d.tar.xz" | sha256sum -c -
mkdir "$work/s" "$work/o"
tar -C "$work/s" --strip-components=1 -xJf "$work/d.tar.xz"
cat > "$work/s/config.h" <<'X'
#pragma once
#define ARCH_AARCH64 0
#define ARCH_ARM 1
#define ARCH_LOONGARCH 0
#define ARCH_LOONGARCH32 0
#define ARCH_LOONGARCH64 0
#define ARCH_PPC64LE 0
#define ARCH_RISCV 0
#define ARCH_RV32 0
#define ARCH_RV64 0
#define ARCH_X86 0
#define ARCH_X86_32 0
#define ARCH_X86_64 0
#define CONFIG_16BPC 1
#define CONFIG_8BPC 1
#define CONFIG_LOG 0
#define ENDIANNESS_BIG 0
#define HAVE_ASM 1
#define HAVE_AS_FUNC 1
#define HAVE_C11_GENERIC 1
#define HAVE_CLOCK_GETTIME 1
#define HAVE_MEMALIGN 1
#define HAVE_UNISTD_H 1
#define TRIM_DSP_FUNCTIONS 1
X
printf '#define DAV1D_VERSION "%s"\n' "$ver" > "$work/s/vcs_version.h"
soname=$(sed -n "s/^dav1d_soname_version *= *'\([0-9.]*\)'.*/\1/p" "$work/s/meson.build")
sed "s/@DAV1D_API_VERSION_MAJOR@/${soname%%.*}/; s/@DAV1D_API_VERSION_MINOR@/$(echo "$soname" | cut -d. -f2)/; s/@DAV1D_API_VERSION_PATCH@/$(echo "$soname" | cut -d. -f3)/" "$work/s/include/dav1d/version.h.in" > "$work/s/include/dav1d/version.h"
f="-std=gnu11 -O3 -ffast-math -fomit-frame-pointer -fvisibility=hidden -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -w -I$work/s -I$work/s/include -I$work/s/include/dav1d $*"
# (how much is left out, told while it plays: the player eases a decoder that falls behind (media/video.c), and
#  dav1d takes this only as it's opened. Both are looked at anew for each picture)
cat >> "$work/s/src/lib.c" <<'X'
void dav1d_ease(Dav1dContext *const c, const int filters, const int all);
void dav1d_ease(Dav1dContext *const c, const int filters, const int all) {
    c->inloop_filters = filters ? DAV1D_INLOOPFILTER_ALL : DAV1D_INLOOPFILTER_NONE;
    c->decode_frame_type = all ? DAV1D_DECODEFRAMETYPE_ALL : DAV1D_DECODEFRAMETYPE_REFERENCE;
}
X
# (its memory asked for where FFmpeg's is, when this is for the app: build-ffmpeg.sh)
[ -z "${LV_MALLOC:-}" ] || f="$f -Dmalloc=lv_malloc -Dmemalign=lv_memalign -Drealloc=lv_realloc -Dfree=lv_free"
cd "$work/s/src"
{
  for c in cdf cpu ctx data decode dequant_tables getbits intra_edge itx_1d lf_mask lib log mem msac obu pal picture qm ref refmvs scan tables thread_task warpmv wedge arm/cpu; do [ -f $c.c ] && echo "$c.c $(echo $c | tr / _).o"; done
  for c in cdef_apply cdef fg_apply filmgrain ipred_prepare ipred itx lf_apply loopfilter looprestoration lr_apply mc recon; do
    echo "${c}_tmpl.c ${c}_8.o -DBITDEPTH=8"; echo "${c}_tmpl.c ${c}_16.o -DBITDEPTH=16"
  done
  for c in msac refmvs looprestoration_common cdef cdef16 filmgrain filmgrain16 ipred ipred16 itx itx16 loopfilter loopfilter16 looprestoration looprestoration16 mc mc16; do echo "arm/32/$c.S s_$c.o"; done
} | xargs -P "$(nproc)" -L 1 sh -c 'in=$1; out=$2; shift 2; '"$cross"'gcc '"$f"' "$@" -c "$in" -o '"$work"'/o/"$out"' sh
[ "$(ls "$work/o" | wc -l)" -ge 65 ] || { echo "dav1d: not all of it was built"; exit 1; }
mkdir -p "$prefix/lib" "$prefix/include/dav1d"
rm -f "$prefix/lib/libdav1d.a"
"${cross}ar" rcs "$prefix/lib/libdav1d.a" "$work"/o/*.o
cp "$work"/s/include/dav1d/*.h "$prefix/include/dav1d/"
echo "dav1d $ver: $prefix"
