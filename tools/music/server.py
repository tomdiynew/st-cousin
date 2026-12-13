#!/usr/bin/env python3
"""
st-cousin music server: lets the board play the songs on this computer over the LAN.

  GET /api/list                 -> {"tracks":[{"id","t" title,"f" folder,"d" seconds}], "count"}   (CORS *, for the board page)
  GET /stream/<id>?t=<s>&k=<kbps> -> the track from second t, re-encoded by ffmpeg to MP3 mono 32 kHz (k kbps, default 64)
  GET /api/next?id=<id>&order=0|1|2&fmt=kv -> the track after <id>: 0 = in order, 1 = shuffle, 2 = the same one again
                                   fmt=kv answers "id=..&d=..&t=.." (form-encoded: the board has no JSON parser)

Folders: ~/.config/st-cousin/music.json {"dirs": [...], "port": 4960}; defaults below. Durations come from ffprobe
once per file and are cached in ~/.cache/st-cousin-music.json (path + size + mtime).
Every 5 min it tells the board where it is (POST /api/settings music_srv=<ip>:<port>), because DHCP addresses change;
the board's address comes from ~/.config/st-cousin/host (written by tools/claude/install.sh) or ST_COUSIN.
"""
import hashlib
import json
import os
import random
import shutil
import socket
import subprocess
import sys
import threading
import time
import unicodedata
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HOME = os.path.expanduser("~")
CONF = os.path.join(HOME, ".config/st-cousin/music.json")
CACHE = os.path.join(HOME, ".cache/st-cousin-music.json")
DEFAULT_DIRS = ["/Volumes/SSD1G/relax/music-video", "/Volumes/SSD1G/download/aTom/music-video",
                "/Volumes/SSD1G/download/昭和金曲"]
EXTS = {".mp3", ".m4a", ".flac", ".wav", ".ogg", ".opus", ".aac", ".mp4", ".webm", ".mkv"}
os.environ["PATH"] = "/opt/homebrew/bin:/usr/local/bin:" + os.environ.get("PATH", "/usr/bin:/bin")
FFMPEG = shutil.which("ffmpeg") or "ffmpeg"
FFPROBE = shutil.which("ffprobe") or "ffprobe"


def log(*a):
    print(time.strftime("%Y-%m-%d %H:%M:%S"), *a, flush=True)


def load_conf():
    c = {"dirs": DEFAULT_DIRS, "port": 4960}
    try:
        with open(CONF) as f:
            c.update(json.load(f))
    except FileNotFoundError:
        pass
    return c


CFG = load_conf()
LOCK = threading.Lock()
TRACKS = []   # [{"id","t","f","d","path"}] sorted by folder, then name
BY_ID = {}


def probe(path):
    try:
        out = subprocess.run([FFPROBE, "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", path],
                             capture_output=True, text=True, timeout=30).stdout.strip()
        return int(float(out))
    except Exception:
        return 0


def scan():
    try:
        with open(CACHE) as f:
            cache = json.load(f)
    except Exception:
        cache = {}
    found = []
    for root in CFG["dirs"]:
        if not os.path.isdir(root):
            log("missing folder", root)
            continue
        r = root.rstrip("/")
        base = os.path.basename(os.path.dirname(r)) + "/" + os.path.basename(r)  # relax/music-video vs aTom/music-video
        for d, dirs, files in os.walk(root):
            dirs[:] = sorted(x for x in dirs if not x.startswith("."))
            for n in sorted(files):
                if n.startswith(".") or os.path.splitext(n)[1].lower() not in EXTS:
                    continue
                p = os.path.join(d, n)
                rel = os.path.relpath(d, root)
                folder = base if rel == "." else base + "/" + rel
                found.append((p, unicodedata.normalize("NFC", folder), unicodedata.normalize("NFC", os.path.splitext(n)[0])))
    tracks, changed = [], False
    for p, folder, title in found:
        st = os.stat(p)
        key = "%s|%d|%d" % (p, st.st_size, int(st.st_mtime))
        if key not in cache:
            cache[key] = probe(p)
            changed = True
        tid = hashlib.sha1(p.encode()).hexdigest()[:12]
        tracks.append({"id": tid, "t": title, "f": folder, "d": cache[key], "path": p})
    if changed:
        os.makedirs(os.path.dirname(CACHE), exist_ok=True)
        with open(CACHE, "w") as f:
            json.dump(cache, f)
    with LOCK:
        TRACKS[:] = tracks
        BY_ID.clear()
        BY_ID.update({t["id"]: t for t in tracks})
    log("library: %d tracks in %d folders" % (len(tracks), len({t["f"] for t in tracks})))


def rescan_loop():
    while True:
        try:
            scan()
        except Exception as e:
            log("scan failed:", e)
        time.sleep(600)


def lan_ip(target):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect((target, 80))
        return s.getsockname()[0]
    finally:
        s.close()


def board_host():
    h = os.environ.get("ST_COUSIN")
    if not h:
        try:
            with open(os.path.join(HOME, ".config/st-cousin/host")) as f:
                h = f.read().strip()
        except FileNotFoundError:
            h = "st-cousin.local"
    return h


def announce_loop():
    last = None
    while True:
        try:
            board = board_host()
            me = "%s:%d" % (lan_ip(socket.gethostbyname(board)), CFG["port"])
            req = urllib.request.Request("http://%s/api/settings" % board, method="GET")
            cur = json.load(urllib.request.urlopen(req, timeout=8)).get("music_srv")
            if cur != me:
                data = urllib.parse.urlencode({"music_srv": me}).encode()
                urllib.request.urlopen(urllib.request.Request("http://%s/api/settings" % board, data=data), timeout=8)
                log("told the board (%s) the server is %s (was %r)" % (board, me, cur))
            elif last != me:
                log("board %s already knows %s" % (board, me))
            last = me
        except Exception as e:
            log("announce failed:", e)
        time.sleep(300)


class H(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"  # the stream ends when the connection closes

    def log_message(self, fmt, *a):
        pass

    def head(self, code, ctype, length=None):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Access-Control-Allow-Origin", "*")
        self.send_header("Cache-Control", "no-store")
        if length is not None:
            self.send_header("Content-Length", str(length))
        self.end_headers()

    def send(self, code, body, ctype="application/json; charset=utf-8"):
        b = body.encode() if isinstance(body, str) else body
        self.head(code, ctype, len(b))
        self.wfile.write(b)

    def do_GET(self):
        u = urllib.parse.urlsplit(self.path)
        q = dict(urllib.parse.parse_qsl(u.query))
        if u.path == "/api/list":
            with LOCK:
                l = [{k: t[k] for k in ("id", "t", "f", "d")} for t in TRACKS]
            return self.send(200, json.dumps({"tracks": l, "count": len(l)}, ensure_ascii=False))
        if u.path == "/api/next":
            return self.next_track(q)
        if u.path.startswith("/stream/"):
            return self.stream(u.path[8:], q)
        if u.path == "/":
            return self.send(200, "st-cousin music server: %d tracks. Open the board's page, tab Music.\n" % len(TRACKS),
                             "text/plain; charset=utf-8")
        self.send(404, '{"error":"not found"}')

    def next_track(self, q):
        with LOCK:
            l = list(TRACKS)
        if not l:
            return self.send(404, '{"error":"empty library"}')
        i = next((k for k, t in enumerate(l) if t["id"] == q.get("id")), -1)
        order = q.get("order", "0")
        if order == "2" and i >= 0:
            t = l[i]
        elif order == "1":
            t = random.choice([x for x in l if x["id"] != q.get("id")] or l)
        else:
            t = l[(i + 1) % len(l)]
        if q.get("fmt") == "kv":
            return self.send(200, urllib.parse.urlencode({"id": t["id"], "d": t["d"], "t": t["t"]}), "text/plain; charset=utf-8")
        self.send(200, json.dumps({k: t[k] for k in ("id", "t", "f", "d")}, ensure_ascii=False))

    def stream(self, tid, q):
        t = BY_ID.get(tid)
        if not t:
            return self.send(404, '{"error":"no such track"}')
        start = max(0, int(float(q.get("t", "0") or 0)))
        kbps = q.get("k", "64")
        kbps = kbps if kbps in ("32", "48", "56", "64", "80", "96", "128") else "64"
        cmd = [FFMPEG, "-nostdin", "-v", "error", "-ss", str(start), "-i", t["path"], "-vn", "-sn", "-map_metadata", "-1",
               "-ac", "1", "-ar", "32000", "-b:a", kbps + "k", "-id3v2_version", "0", "-write_xing", "0", "-f", "mp3", "pipe:1"]
        log("play %s from %ds at %sk for %s" % (t["t"], start, kbps, self.client_address[0]))
        p = subprocess.Popen(cmd, stdout=subprocess.PIPE)
        try:
            self.head(200, "audio/mpeg")
            while True:
                b = p.stdout.read(4096)
                if not b:
                    break
                self.wfile.write(b)
        except (BrokenPipeError, ConnectionResetError):
            pass  # the board stopped or skipped
        finally:
            p.kill()
            p.wait()


def main():
    threading.Thread(target=rescan_loop, daemon=True).start()
    threading.Thread(target=announce_loop, daemon=True).start()
    srv = ThreadingHTTPServer(("0.0.0.0", CFG["port"]), H)
    srv.daemon_threads = True
    log("listening on :%d (%s)" % (CFG["port"], FFMPEG))
    srv.serve_forever()


if __name__ == "__main__":
    sys.exit(main())
