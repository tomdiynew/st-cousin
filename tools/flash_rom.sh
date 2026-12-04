#!/bin/sh
# Write your own NES ROM (.nes, iNES header) into the "roms" partition (0x360000, 640 KB) for mode 5.
#   tools/flash_rom.sh path/to/game.nes [port]
set -e
ROM="$1"; PORT="${2:-/dev/cu.usbserial-0001}"
[ -f "$ROM" ] || { echo "usage: $0 game.nes [port]"; exit 1; }
head -c 4 "$ROM" | grep -q "NES" || { echo "not an iNES file"; exit 1; }
[ "$(wc -c < "$ROM")" -le 655360 ] || { echo "ROM larger than 640 KB"; exit 1; }
. ~/esp/esp-idf/export.sh >/dev/null 2>&1
esptool -p "$PORT" -b 115200 write-flash 0x360000 "$ROM"
