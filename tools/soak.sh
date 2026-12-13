#!/bin/sh
# Long-run check: every 5 min record the board's state; on a restart also save the reset reason + previous boot's log.
#   nohup tools/soak.sh > /dev/null 2>&1 &      results: ~/Library/Logs/st-cousin-soak.csv (+ st-cousin-soak-resets.log)
#   python3 tools/soak_report.py                summary
HOST="${HOST:-10.188.253.123}"
CSV="$HOME/Library/Logs/st-cousin-soak.csv"
RES="$HOME/Library/Logs/st-cousin-soak-resets.log"
[ -f "$CSV" ] || echo "time,ok,version,uptime_s,free_heap,min_free_heap,rssi,mode" > "$CSV"
last=0
while true; do
    j=$(curl -s -m 8 "http://$HOST/api/info")
    now=$(date '+%Y-%m-%d %H:%M:%S')
    if [ -z "$j" ]; then
        echo "$now,0,,,,,," >> "$CSV"
    else
        line=$(printf '%s' "$j" | python3 -c 'import json,sys
d=json.load(sys.stdin)
print(",".join(str(d.get(k,"")) for k in ("version","uptime_s","free_heap","min_free_heap","rssi","mode")))')
        echo "$now,1,$line" >> "$CSV"
        up=$(echo "$line" | cut -d, -f2)
        if [ -n "$up" ] && [ "$up" -lt "$last" ]; then
            { echo "===== $now: restarted (uptime $last -> $up)"; curl -s -m 10 "http://$HOST/api/log" | head -80; } >> "$RES"
        fi
        [ -n "$up" ] && last=$up
    fi
    sleep 300
done
