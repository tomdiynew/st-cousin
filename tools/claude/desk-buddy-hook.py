#!/usr/bin/env python3
"""Claude Code hook -> desk buddy (ESP32 on the same Wi-Fi). Installed by tools/claude/install.sh.

Reads the hook's JSON on stdin and POSTs session id, event, project (folder name), tool and notification type to
the board's /api/claude. Never blocks Claude: the request runs in a detached child (2 s timeout) and the hook
itself exits 0 at once.

Where the board is: $DESK_BUDDY if set, else the address that worked last time (~/.config/desk-buddy/host),
else desk-buddy.local (mDNS; the address it resolves to is then remembered).
"""
import json
import os
import socket
import sys
import urllib.parse
import urllib.request

CACHE = os.path.expanduser("~/.config/desk-buddy/host")


def post(host, data):
    urllib.request.urlopen("http://%s/api/claude" % host, data, timeout=2).read()


def main():
    try:
        d = json.load(sys.stdin)
    except Exception:
        return
    form = {
        "sid": str(d.get("session_id", ""))[:12],
        "ev": d.get("hook_event_name", ""),
        "proj": os.path.basename(d.get("cwd") or os.getcwd())[:40],
        "tool": d.get("tool_name", "") or "",
        "kind": d.get("notification_type", "") or ("permission" if "permission" in d.get("message", "") else ""),
    }
    if not form["sid"] or not form["ev"]:
        return
    if os.fork():  # parent: back to Claude now
        return
    os.setsid()
    data = urllib.parse.urlencode(form).encode()
    if os.environ.get("DESK_BUDDY"):
        hosts = [os.environ["DESK_BUDDY"]]
    else:
        hosts = []
        try:
            hosts.append(open(CACHE).read().strip())
        except OSError:
            pass
        hosts.append("desk-buddy.local")
    for h in hosts:
        if not h:
            continue
        try:
            ip = socket.gethostbyname(h) if h.endswith(".local") else h
            post(ip, data)
            if h.endswith(".local"):
                os.makedirs(os.path.dirname(CACHE), exist_ok=True)
                with open(CACHE, "w") as f:
                    f.write(ip + "\n")
            break
        except Exception:
            continue
    os._exit(0)


main()
