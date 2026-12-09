#!/usr/bin/env python3
"""Claude Code hook -> desk buddy (ESP32 on the same Wi-Fi). Installed by tools/claude/install.sh.

Reads the hook's JSON on stdin and POSTs session id, event, project (folder name), tool and notification type to
http://$DESK_BUDDY/api/claude (default desk-buddy.local). Never blocks Claude: the request runs in a detached child
with a 2 s timeout, and the hook itself always exits 0 at once.
"""
import json
import os
import sys
import urllib.parse
import urllib.request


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
    if os.fork():  # parent: return to Claude now
        return
    os.setsid()
    host = os.environ.get("DESK_BUDDY", "desk-buddy.local")
    try:
        urllib.request.urlopen("http://%s/api/claude" % host, urllib.parse.urlencode(form).encode(), timeout=2)
    except Exception:
        pass
    os._exit(0)


main()
