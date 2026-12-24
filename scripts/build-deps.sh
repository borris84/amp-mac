#!/bin/bash
# Builds the libraries amp-mac links statically (Opus, libgsm) from pinned,
# checksummed source releases, and installs them into a prefix.
#
#   scripts/build-deps.sh <prefix> <arch: arm64|x86_64>
#
# (curl is the one that is part of macOS, with the Mac's own certificates.)
set -euo pipefail

mkdir -p "$1"
PREFIX=$(cd "$1" && pwd)
ARCH=$2
JOBS=${JOBS:-$(sysctl -n hw.ncpu)}
# The oldest macOS that it runs on (as in CMakeLists.txt)
export MACOSX_DEPLOYMENT_TARGET=13.3
CC="clang -arch $ARCH"
WORK=$PREFIX/.work

OPUS_VER=1.6.1
OPUS_SHA=6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1
GSM_VER=1.0.24
GSM_SHA=a3c40c6471928383f4abfcb2e8f24012a1f562be2f17b8d672145d5986681a92

STAMP="$PREFIX/.deps-opus$OPUS_VER-gsm$GSM_VER-$ARCH-$MACOSX_DEPLOYMENT_TARGET"
if [ -f "$STAMP" ]; then
    echo "Libraries already built in $PREFIX"
    exit 0
fi

mkdir -p "$WORK" "$PREFIX/include" "$PREFIX/lib"
cd "$WORK"

fetch() { # url sha256
    local f=${1##*/}
    [ -f "$f" ] || curl -fsSL -o "$f" "$1"
    echo "$2  $f" | shasum -a 256 -c - >/dev/null || { echo "Checksum mismatch: $f" >&2; exit 1; }
    tar xzf "$f"
}

# ----- Opus -----------------------------------------------------------------
fetch https://downloads.xiph.org/releases/opus/opus-$OPUS_VER.tar.gz $OPUS_SHA
rm -rf build-opus && mkdir build-opus
(cd build-opus
 HOST=$ARCH; [ "$ARCH" = arm64 ] && HOST=aarch64
 "../opus-$OPUS_VER/configure" --prefix="$PREFIX" --host=$HOST-apple-darwin --disable-shared \
    --enable-static --disable-doc --disable-extra-programs CC="$CC" CFLAGS="-O2" > configure.log
 make -j"$JOBS" > make.log 2>&1
 make install > install.log)

# ----- libgsm (a plain Makefile: just compile the library's sources) ---------
fetch https://www.quut.com/gsm/gsm-$GSM_VER.tar.gz $GSM_SHA
GSM_DIR=$(ls -d gsm-1.0*/ | head -1)
rm -rf build-gsm && mkdir build-gsm
for s in add code debug decode long_term lpc preprocess rpe gsm_destroy gsm_decode gsm_encode \
         gsm_explode gsm_implode gsm_create gsm_print gsm_option short_term table; do
    $CC -c -O2 -DNeedFunctionPrototypes=1 -DSASR -DWAV49 -w -I"$GSM_DIR/inc" \
        "$GSM_DIR/src/$s.c" -o build-gsm/$s.o
done
rm -f "$PREFIX/lib/libgsm.a"
ar rcs "$PREFIX/lib/libgsm.a" build-gsm/*.o
cp "$GSM_DIR/inc/gsm.h" "$PREFIX/include/"

touch "$STAMP"
echo "Libraries built in $PREFIX"
