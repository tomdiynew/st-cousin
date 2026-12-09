#!/bin/sh
# Install the desk-buddy hook for Claude Code on this computer (idempotent):
#   copies desk-buddy-hook.py to ~/.claude/hooks/ and adds it to ~/.claude/settings.json for the events below
#   (a backup of settings.json is kept as settings.json.bak-desk-buddy). Uninstall: tools/claude/install.sh --remove
# Finding the board: DESK_BUDDY=<ip> tools/claude/install.sh remembers that address (~/.config/desk-buddy/host);
# without it the hook uses desk-buddy.local and remembers what it resolved to.
set -e
if [ -n "$DESK_BUDDY" ]; then
    mkdir -p "$HOME/.config/desk-buddy" && echo "$DESK_BUDDY" > "$HOME/.config/desk-buddy/host"
    curl -s -m 3 "http://$DESK_BUDDY/api/info" >/dev/null && echo "board found at $DESK_BUDDY" || echo "warning: no board at $DESK_BUDDY"
fi
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$HOME/.claude/hooks"
cp "$here/desk-buddy-hook.py" "$HOME/.claude/hooks/desk-buddy-hook.py"
chmod +x "$HOME/.claude/hooks/desk-buddy-hook.py"
python3 - "$1" <<'PY'
import json, os, shutil, sys
path = os.path.expanduser("~/.claude/settings.json")
cmd = "python3 ~/.claude/hooks/desk-buddy-hook.py"
events = ["SessionStart", "SessionEnd", "UserPromptSubmit", "PreToolUse", "PostToolUse", "PermissionRequest", "Notification", "Stop"]
s = {}
if os.path.exists(path):
    with open(path) as f:
        s = json.load(f)
    shutil.copy(path, path + ".bak-desk-buddy")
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
