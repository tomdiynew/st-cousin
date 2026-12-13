#!/usr/bin/env bash
# Update the board over Wi-Fi, no USB (the Mac and the board on the same network):
#   tools/push.sh info              version, mode, slot, free heap, IP
#   tools/push.sh fw                build and upload new firmware (OTA, rolls back if it does not get online)
#   tools/push.sh song file.mp3     MP3 into the "song" partition (max 576 KB)
# The board is found by its MAC (DHCP address); HOST=10.188.253.123 (or HOST=st-cousin.local) skips the search.
set -euo pipefail
cd "$(dirname "$0")/.."
# The board's MAC as macOS arp prints it (no leading zeros): env BOARD_MAC, file .board_mac, else the original board
MAC="${BOARD_MAC:-$(cat .board_mac 2>/dev/null || echo a4:cf:12:81:71:4)}"
[ -f .admin_token ] || { echo "no .admin_token: run tools/setup.sh first (DEVELOP.md)" >&2; exit 1; }
TOKEN="$(cat .admin_token)"
IDF="${IDF_PATH:-$HOME/esp/esp-idf}"

alive() { curl -s -m 3 "http://$1/api/info" | grep -q '"version"'; }
find_board() {
    if [ -n "${HOST:-}" ]; then echo "$HOST"; return; fi
    if [ -f .board_ip ] && alive "$(cat .board_ip)"; then cat .board_ip; return; fi
    local ip
    ip=$(arp -an | awk -v m="($MAC)" 'index($0, " at " substr(m,2,length(m)-2) " ") {gsub(/[()]/,"",$2); print $2; exit}')
    if [ -z "$ip" ] || ! alive "$ip"; then   # wake the ARP table: ping the whole /24 of every active interface
        for net in $(ifconfig | awk '/inet / && $2 != "127.0.0.1" {split($2,a,"."); print a[1]"."a[2]"."a[3]}' | sort -u); do
            for i in $(seq 1 254); do ping -c1 -W1 -t1 "$net.$i" >/dev/null 2>&1 & done
        done
        wait
        ip=$(arp -an | awk -v m="($MAC)" 'index($0, " at " substr(m,2,length(m)-2) " ") {gsub(/[()]/,"",$2); print $2; exit}')
    fi
    [ -n "$ip" ] && alive "$ip" || { echo "board not found on the network (is it on Wi-Fi?)" >&2; exit 1; }
    echo "$ip" > .board_ip
    echo "$ip"
}

post() {  # post FILE PATH
    local ip; ip=$(find_board)
    echo "board $ip: uploading $(wc -c < "$1" | tr -d ' ') bytes to $2"
    curl -sS --fail-with-body -m 300 -H "X-Token: $TOKEN" -H "Content-Type: application/octet-stream" \
         --data-binary @"$1" "http://$ip$2"; echo
}

case "${1:-}" in
  info) curl -sS -m 5 "http://$(find_board)/api/info"; echo ;;
  fw)
    . "$IDF/export.sh" >/dev/null 2>&1
    touch main/CMakeLists.txt  # re-read the git commit for the settings page footer
    idf.py build 2>&1 | grep -E "error:|binary size"
    post build/st_cousin.bin /api/ota
    echo "restarting into the new firmware; it confirms itself after 15 s on Wi-Fi (else it rolls back)" ;;
  manual)  # the user manual pack (manual/ -> build/manual.bin) into the "roms" partition
    python3 tools/make_manual.py | tail -1
    post build/manual.bin /api/part/roms ;;
  song)
    [ -f "${2:-}" ] || { echo "usage: $0 song file.mp3"; exit 1; }
    post "$2" /api/part/song ;;
  *) sed -n '2,7p' "$0" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
