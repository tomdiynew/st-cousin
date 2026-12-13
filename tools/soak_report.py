#!/usr/bin/env python3
"""Summary of tools/soak.sh: hours covered, offline checks, restarts, heap trend."""
import csv, os
rows = list(csv.DictReader(open(os.path.expanduser("~/Library/Logs/st-cousin-soak.csv"))))
if not rows:
    raise SystemExit("no data yet")
ok = [r for r in rows if r["ok"] == "1"]
print("from %s to %s: %d checks, %d offline" % (rows[0]["time"], rows[-1]["time"], len(rows), len(rows) - len(ok)))
restarts = sum(1 for a, b in zip(ok, ok[1:]) if int(b["uptime_s"]) < int(a["uptime_s"]))
print("restarts:", restarts, "(details: ~/Library/Logs/st-cousin-soak-resets.log)")
if ok:
    print("longest uptime: %.1f h" % (max(int(r["uptime_s"]) for r in ok) / 3600))
    heaps = [int(r["free_heap"]) for r in ok]
    print("free heap: first %d, last %d, lowest %d; lowest ever (min_free_heap) %d" %
          (heaps[0], heaps[-1], min(heaps), min(int(r["min_free_heap"]) for r in ok)))
    print("rssi: %s .. %s dBm" % (min(int(r["rssi"]) for r in ok), max(int(r["rssi"]) for r in ok)))
