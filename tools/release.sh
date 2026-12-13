#!/usr/bin/env bash
# Publish the current version (PROJECT_VER in CMakeLists.txt) as a GitHub release with firmware files.
#   tools/release.sh            tag vX.Y.Z on HEAD (must be pushed), build, upload
#   tools/release.sh --dry      build the files into build-release/out only
# The release firmware is built WITHOUT your secrets: no Wi-Fi networks (set it up from the phone:
# st-cousin hotspot) and the public default token "st-cousin" for tools/push.sh. Build your own for a private token.
set -euo pipefail
cd "$(dirname "$0")/.."
IDF="${IDF_PATH:-$HOME/esp/esp-idf}"
VER=$(sed -n 's/.*PROJECT_VER "\(.*\)".*/\1/p' CMakeLists.txt)
TAG="v$VER"
OUT=build-release/out
. "$IDF/export.sh" >/dev/null

# swap in the public secrets for this build only
bak=$(mktemp)
had=0; [ -f main/secrets.h ] && { cp main/secrets.h "$bak"; had=1; }
restore() { if [ $had = 1 ]; then cp "$bak" main/secrets.h; else rm -f main/secrets.h; fi; rm -f "$bak"; }
trap restore EXIT
printf '#pragma once\n#define ADMIN_TOKEN "st-cousin"\n' > main/secrets.h
touch main/CMakeLists.txt
idf.py -B build-release build 2>&1 | grep -E "error:|binary size" || true
restore; trap - EXIT

rm -rf "$OUT"; mkdir -p "$OUT"
cp build-release/st_cousin.bin "$OUT/st_cousin-$TAG-ota.bin"
( cd build-release && python -m esptool --chip esp32 merge-bin -o "out/st_cousin-$TAG-full.bin" @flash_args >/dev/null )
python3 tools/make_manual.py >/dev/null && cp build/manual.bin "$OUT/manual-$TAG.bin"
( cd "$OUT" && shasum -a 256 *.bin > SHA256SUMS.txt )
ls -l "$OUT"
[ "${1:-}" = "--dry" ] && exit 0

git rev-parse "$TAG" >/dev/null 2>&1 || { git tag -a "$TAG" -m "$TAG"; git push -q origin "$TAG"; }
notes=$(mktemp)
{
  echo "$(git log -1 --format=%s "$TAG")"
  echo
  echo "## Files"
  echo "- \`st_cousin-$TAG-full.bin\`: whole flash for a new board over USB: \`esptool --chip esp32 -p PORT -b 460800 write-flash 0x1000 st_cousin-$TAG-full.bin\`"
  echo "- \`st_cousin-$TAG-ota.bin\`: app only, for a board that already runs st-cousin (Wi-Fi update)"
  echo "- \`manual-$TAG.bin\`: user manual pack (\`roms\` partition)"
  echo
  echo "Built without any Wi-Fi network: on first start the board opens the **st-cousin** hotspot (scan the QR on the screen)."
  echo "Update token of these files: \`st-cousin\` (public). Build your own firmware for a private one (DEVELOP.md)."
  echo "The Christmas song is not included (\`tools/push.sh song your.mp3\`)."
} > "$notes"
gh release create "$TAG" -t "st-cousin $TAG" -F "$notes" "$OUT"/* || gh release upload "$TAG" "$OUT"/* --clobber
rm -f "$notes"
