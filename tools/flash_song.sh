#!/bin/sh
# Write an MP3 into the "song" partition (0x330000, 576 KB) for mode 1.
# The whole partition is erased first, so everything after the file reads 0xFF (the player stops there).
#   tools/flash_song.sh path/to/song.mp3 [port]
set -e
SONG="$1"; PORT="${2:-/dev/cu.usbserial-0001}"
[ -f "$SONG" ] || { echo "usage: $0 song.mp3 [port]"; exit 1; }
[ "$(wc -c < "$SONG")" -le 589824 ] || { echo "MP3 larger than 576 KB"; exit 1; }
. ~/esp/esp-idf/export.sh >/dev/null 2>&1
esptool -p "$PORT" -b 115200 erase-region 0x330000 0x90000
esptool -p "$PORT" -b 115200 write-flash 0x330000 "$SONG"
