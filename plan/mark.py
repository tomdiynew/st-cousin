#!/usr/bin/env python3
"""Update one task: python3 plan/mark.py ID todo|doing|done|blocked ["note"]  (then build_plan.py)"""
import json, sys, datetime, pathlib
p = pathlib.Path(__file__).with_name("tasks.json")
t = json.loads(p.read_text())
tid, st = sys.argv[1], sys.argv[2]
assert st in ("todo", "doing", "done", "blocked"), st
for x in t:
    if x["id"] == tid:
        x["status"] = st
        if len(sys.argv) > 3:
            x["note"] = sys.argv[3]
        x["updated"] = datetime.date.today().isoformat()
        break
else:
    sys.exit(f"no task {tid}")
p.write_text("[\n" + ",\n".join(json.dumps(x, ensure_ascii=False) for x in t) + "\n]\n")
print(tid, st)
