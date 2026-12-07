#!/usr/bin/env bash
set -euo pipefail

export PSPDEV="$HOME/pspdev"
export PATH="$PSPDEV/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"

REPO="/mnt/e/mkxp-zp"
BUILD="$HOME/psp-work/build-hello"

rm -rf "$BUILD"
mkdir -p "$BUILD"
cd "$BUILD"

psp-cmake -G Ninja -DCMAKE_BUILD_TYPE=Release "$REPO/psp/hello"
cmake --build .
cp -f EBOOT.PBP "$REPO/psp/hello/EBOOT.PBP"
ls -lh "$REPO/psp/hello/EBOOT.PBP"
