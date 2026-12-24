#!/bin/bash
# Builds Ampersand.app for Apple silicon and Intel in one, and the zip for a release:
#
#   scripts/build-app.sh [<version>]
#
# -> dist/Ampersand.app and dist/amp-mac.zip (the app, the licenses and a short read-me).
# Needs Xcode (or its command line tools) and CMake.
#
# There is no Apple developer certificate: the app gets an "ad hoc" signature, which 
# Apple silicon needs to run anything, but which doesn't say who made it.
set -euo pipefail
cd "$(dirname "$0")/.."
VERSION=${1:-}
JOBS=${JOBS:-$(sysctl -n hw.ncpu)}

for a in arm64 x86_64; do
    JOBS=$JOBS scripts/build-deps.sh build/deps-$a $a
    cmake -S . -B build/release-$a -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=$a \
        -DAMP_DEPS="$PWD/build/deps-$a" -DAMP_RELEASE_VERSION="$VERSION" > build/cmake-$a.log
    cmake --build build/release-$a -j"$JOBS" --target amp-mac > build/build-$a.log 2>&1 || 
        { grep -A5 error build/build-$a.log; exit 1; }
done

rm -rf dist
mkdir -p dist
cp -R build/release-arm64/Ampersand.app dist/
EXE=dist/Ampersand.app/Contents/MacOS/Ampersand
lipo -create build/release-{arm64,x86_64}/Ampersand.app/Contents/MacOS/Ampersand -output "$EXE"
strip -S -x "$EXE"
RES=dist/Ampersand.app/Contents/Resources
mkdir -p $RES
cp LICENSE $RES/LICENSE.txt
cp amp-core/src/rnnoise/COPYING $RES/LICENSE-RNNoise.txt
cp build/deps-arm64/.work/opus-*/COPYING $RES/LICENSE-Opus.txt
cp build/deps-arm64/.work/gsm-*/COPYRIGHT $RES/LICENSE-libgsm.txt
codesign --force --sign - dist/Ampersand.app
codesign --verify --strict dist/Ampersand.app

STAGE=dist/stage/Ampersand
mkdir -p $STAGE
cp -R dist/Ampersand.app LICENSE $STAGE/
sed "s/@VERSION@/${VERSION:-development build}/" scripts/README-mac.txt > $STAGE/README.txt
(cd dist/stage && ditto -c -k --keepParent Ampersand ../amp-mac.zip)
rm -rf dist/stage
lipo -info "$EXE"
ls -l dist/amp-mac.zip
