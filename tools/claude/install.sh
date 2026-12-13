#!/bin/sh
# Two ways to run it:
#   from the board (no GitHub needed; the board serves this file and the hook):
#     curl -s http://<board>/m/claude-install.sh | ST_COUSIN=<board> sh
#     curl -s http://<board>/m/claude-install.sh | sh -s -- --remove
#   from a checkout: ST_COUSIN=<board> tools/claude/install.sh [--remove]
# Install the st-cousin hook for Claude Code on this computer (idempotent):
#   copies st-cousin-hook.py to ~/.claude/hooks/ and adds it to ~/.claude/settings.json for the events below
#   (a backup of settings.json is kept as settings.json.bak-st-cousin). Uninstall: tools/claude/install.sh --remove
# Finding the board: ST_COUSIN=<ip> tools/claude/install.sh remembers that address (~/.config/st-cousin/host);
# without it the hook uses st-cousin.local and remembers what it resolved to.
set -e
if [ -n "$ST_COUSIN" ]; then
    mkdir -p "$HOME/.config/st-cousin" && echo "$ST_COUSIN" > "$HOME/.config/st-cousin/host"
    curl -s -m 3 "http://$ST_COUSIN/api/info" >/dev/null && echo "board found at $ST_COUSIN" || echo "warning: no board at $ST_COUSIN"
fi
command -v python3 >/dev/null || { echo "python3 is needed (macOS: xcode-select --install)"; exit 1; }
mkdir -p "$HOME/.claude/hooks"
here=$(cd "$(dirname "$0")" 2>/dev/null && pwd)
if [ "$1" = "--remove" ]; then
    :
elif [ -f "$here/st-cousin-hook.py" ]; then
    cp "$here/st-cousin-hook.py" "$HOME/.claude/hooks/st-cousin-hook.py"
else  # piped from the board: fetch the hook from it too
    board="${ST_COUSIN:-st-cousin.local}"
    tmp="$HOME/.claude/hooks/st-cousin-hook.py.tmp"
    curl -sf -m 10 "http://$board/m/st-cousin-hook.py" -o "$tmp" || { rm -f "$tmp"; echo "could not get the hook from $board"; exit 1; }
    mv "$tmp" "$HOME/.claude/hooks/st-cousin-hook.py"
fi
[ -f "$HOME/.claude/hooks/st-cousin-hook.py" ] && chmod +x "$HOME/.claude/hooks/st-cousin-hook.py"
python3 - "$1" <<'PY'
import json, os, shutil, sys
path = os.path.expanduser("~/.claude/settings.json")
cmd = "python3 ~/.claude/hooks/st-cousin-hook.py"
events = ["SessionStart", "SessionEnd", "UserPromptSubmit", "PreToolUse", "PostToolUse", "PermissionRequest", "Notification", "Stop"]
s = {}
if os.path.exists(path):
    with open(path) as f:
        s = json.load(f)
    shutil.copy(path, path + ".bak-st-cousin")
hooks = s.setdefault("hooks", {})
for ev in events:
    groups = hooks.setdefault(ev, [])
    for g in groups:  # drop ours (re-added below unless removing)
        g["hooks"] = [h for h in g.get("hooks", []) if h.get("command") != cmd]
    groups[:] = [g for g in groups if g.get("hooks")]
    if sys.argv[1] != "--remove":
        entry = {"hooks": [{"type": "command", "command": cmd, "timeout": 5}]}
        if ev in ("PreToolUse", "PostToolUse"):
            entry["matcher"] = "*"
        groups.append(entry)
    if not groups:
        del hooks[ev]
if not hooks:
    del s["hooks"]
with open(path, "w") as f:
    json.dump(s, f, indent=2, ensure_ascii=False)
    f.write("\n")
print(("removed from " if sys.argv[1] == "--remove" else "installed in ") + path)
PY
