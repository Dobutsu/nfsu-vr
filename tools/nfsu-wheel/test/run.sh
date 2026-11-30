#!/bin/bash
# Host test of the generic wheel driver core. Needs the patched SDL tree (tools/nfsu-wheel/build.sh
# applies the patch), or applies patches/sdl2-g923-lg4ff.diff to a scratch copy of the header.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
HDR_DIR="$ROOT/build/wheel/SDL2/src/joystick/hidapi"
OUT="$ROOT/build/wheel/test"
mkdir -p "$OUT"
if [ ! -f "$HDR_DIR/SDL_hidapi_wheel_core.h" ]; then
  echo "SDL_hidapi_wheel_core.h missing: run tools/nfsu-wheel/build.sh first" >&2; exit 1
fi
cc -std=c99 -Wall -Wextra -Wno-unused-function -Werror -O1 -fsanitize=address,undefined \
  -I "$HDR_DIR" -o "$OUT/test_hidwheel" "$ROOT/tools/nfsu-wheel/test/test_hidwheel.c"
"$OUT/test_hidwheel"
