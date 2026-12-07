#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="${REPO:-$(cd "$SCRIPT_DIR/.." && pwd)}"

export PSPDEV="${PSPDEV:-$HOME/pspdev}"
export PATH="$PSPDEV/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"

BUILD="${BUILD:-$HOME/psp-work/build-mkxpz-psp}"
RUBY_PSP_PREFIX="${RUBY_PSP_PREFIX:-$HOME/psp-work/ruby-3.1-psp-install}"

if [ "${1:-}" = "--clean" ]; then
  rm -rf "$BUILD"
fi
mkdir -p "$BUILD"
cd "$BUILD"

if [ ! -f build.ninja ]; then
  psp-cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DRUBY_PSP_PREFIX="$RUBY_PSP_PREFIX" "$REPO/psp"
fi
cmake --build .
mkdir -p "$REPO/psp/out"
cp -f EBOOT.PBP "$REPO/psp/out/EBOOT.PBP"
ls -lh "$REPO/psp/out/EBOOT.PBP"
