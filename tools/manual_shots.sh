#!/bin/sh
# Make the manual's pictures (manual/img):
#  - every screen, from the simulator (tools/sim), quantised PNG 280x240
#  - every tab of the settings page from the live board (headless Chrome; tools/push.sh finds the board), WebP
# The page is served by a small local proxy (this repo's page, the board's API) so it matches the code here.
set -e
cd "$(dirname "$0")/.."
sh tools/sim/build.sh >/dev/null
O=$(mktemp -d)
T=1796843100  # Wed 9 Dec 2026 19:05 UTC (Lisbon)
r() { n=$1; m=$2; sc=$3; end=$4; shift 4; mkdir -p "$O/raw/$n"; env "$@" build/sim/sim "$O/raw/$n" "$m" "$sc" "$end" 4 >/dev/null 2>&1; }
r xmas 1 "" 4200 SIM_TIME=$T
r menu 3 "300:short,700:short" 1500 SIM_TIME=$T
r cl_work 2 "" 2400 SIM_CLAUDE=working SIM_TIME=$T
r cl_wait 2 "" 2400 SIM_CLAUDE=waiting SIM_CLAUDE2=1 SIM_TIME=$T
r cl_done 2 "" 2400 SIM_CLAUDE=done SIM_TIME=$T
r cl_sleep 2 "" 2400 SIM_TIME=$T
r cal_today 3 "" 1200 SIM_TIME=$T SIM_TODO=5 SIM_ALARMS=1
r cal_month 3 "300:long" 1500 SIM_TIME=$T SIM_TODO=5
r cal_weather 3 "300:long,700:long" 1800 SIM_TIME=$T SIM_TODO=5
r cal_todo 3 "300:long,700:long,1100:long" 2200 SIM_TIME=$T SIM_TODO=5
r cal_notime 3 "" 1200
r todo 4 "" 1200 SIM_TIME=$T SIM_TODO=9
r todo_empty 4 "" 1200 SIM_TIME=$T
r alarm 3 "" 1700 SIM_TIME=$T SIM_ALARM=1
r setup 3 "" 1200 SIM_TIME=$T SIM_SETUP=1
r games 5 "300:right" 1000
r g_snake 5 "200:right,300:left,400:ok,1300:right" 2500
r g_bricks 5 "200:right,400:ok,700:down" 1800
r g_blocks 5 "200:right,300:right,400:ok,900:left" 3500
r trello 7 "" 1200 SIM_TIME=$T SIM_TRELLO=1
r trello_watch 7 "300:right" 1200 SIM_TIME=$T SIM_TRELLO=1
r trello_queue 7 "300:right,600:right" 1500 SIM_TIME=$T SIM_TRELLO=1
r sites 8 "" 1200 SIM_TIME=$T SIM_SITES=1
r panel 1 "300:long,1500:short" 2000 SIM_TIME=$T
r eyecare 6 "" 1200 SIM_TIME=$T
# the eye break comes after 20 min: a second simulator with a 1 s work time
SIM_CFLAGS=-DWORK_MS=1000 SIM_OUT="$O/sim-eye" sh tools/sim/build.sh >/dev/null
mkdir -p "$O/raw/eyebreak"; SIM_TIME=$T "$O/sim-eye" "$O/raw/eyebreak" 6 "" 7600 4 >/dev/null 2>&1
r lights 3 "300:short,400:left,500:left,600:left,700:left,800:ok,1000:ok,1200:ok" 1600 SIM_TIME=$T
r a_list 3 "300:short,400:left,500:left,600:left,800:ok" 1400 SIM_TIME=$T SIM_ALARMS=1
r a_edit 3 "300:short,400:left,500:left,600:left,800:ok,1000:ok,1200:ok,1300:right" 1800 SIM_TIME=$T SIM_ALARMS=1
r a_timer 3 "300:short,400:left,500:left,600:left,800:ok,1000:left,1100:ok" 1500 SIM_TIME=$T SIM_ALARMS=1
IP=$(cat .board_ip)
TOK=$(cat .admin_token)  # the page may have a password: the dev token passes
cat > "$O/proxy.py" <<PY
import http.server, urllib.request
PAGE = open("main/www/index.html", "rb").read().replace(b"</head>", b"<style>*{transition:none!important}</style></head>")
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        if self.path.startswith("/api"):
            b, ct = urllib.request.urlopen(urllib.request.Request("http://$IP" + self.path, headers={"X-Token": "$TOK"}), timeout=5).read(), "application/json"
        else:
            b, ct = PAGE, "text/html"
        self.send_response(200); self.send_header("Content-Type", ct); self.end_headers(); self.wfile.write(b)
http.server.HTTPServer(("127.0.0.1", 8977), H).serve_forever()
PY
python3 "$O/proxy.py" & P=$!
sleep 1
C="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
mkdir -p "$O/page"
for t in xmas claude cal todo alarm sys sites; do
  "$C" --headless=new --disable-gpu --hide-scrollbars --user-data-dir="$O/chrome" --window-size=500,1600 \
    --force-device-scale-factor=1.5 --virtual-time-budget=5000 --screenshot="$O/page/$t.png" "http://127.0.0.1:8977/#$t" >/dev/null 2>&1
done
kill $P
python3 - "$O" <<'PY'
import glob, os, sys
from PIL import Image
O = sys.argv[1]
for f in glob.glob("manual/img/*"):
    os.remove(f)
for d in sorted(glob.glob(O + "/raw/*")):
    fs = sorted(glob.glob(d + "/f_*.ppm"))
    q = Image.open(fs[-1]).convert("RGB").quantize(colors=64, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    q.save("manual/img/%s.png" % os.path.basename(d), optimize=True)
for f in sorted(glob.glob(O + "/page/*.png")):
    im = Image.open(f).convert("RGB")
    w, h = im.size
    px, bg = im.load(), im.getpixel((w - 3, h - 3))
    y = h - 1
    while y > 0 and all(sum(abs(a - b) for a, b in zip(px[x, y], bg)) < 12 for x in range(0, w, 5)):
        y -= 1
    im = im.crop((0, 0, w, min(h, y + 20)))
    im = im.resize((400, round(im.size[1] * 400 / w)), Image.LANCZOS)
    im.save("manual/img/page_%s.webp" % os.path.basename(f)[:-4], quality=35, method=6)
for f in sorted(glob.glob("manual/img/*")):
    print("%-24s %6d" % (os.path.basename(f), os.path.getsize(f)))
PY
rm -rf "$O"
