#!/bin/sh
# Build and validate FOUR SEASONS locally, then put the licences and cheat sheet in the zip.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"

if [ -f scripts/fetch-sdk.sh ]; then
  sh scripts/fetch-sdk.sh
fi

python3 tools/make_presets.py
python3 tools/make_icon.py
sh sdk/tools/build.sh ../firmware/four
python3 scripts/package.py
node sdk/tools/vibe-check.mjs sdk/build/four.wasm \
  --manifest firmware/four/firmware.json --seconds 5
