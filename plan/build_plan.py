#!/usr/bin/env python3
"""Render plan/plan.html from plan/tasks.json (python3 plan/build_plan.py)."""
import datetime
import html
import json
import pathlib
import subprocess

HERE = pathlib.Path(__file__).parent
tasks = json.loads((HERE / "tasks.json").read_text())
try:
    commit = subprocess.run(["git", "-C", str(HERE), "rev-parse", "--short", "HEAD"], capture_output=True,
                            text=True).stdout.strip()
except Exception:
    commit = ""

e = html.escape
LABEL = {"todo": "待做", "doing": "进行中", "done": "完成", "blocked": "受阻"}
phases = []
for t in tasks:
    if t["phase"] not in phases:
        phases.append(t["phase"])

done = sum(t["status"] == "done" for t in tasks)
total = len(tasks)
doing = [t for t in tasks if t["status"] == "doing"]
nxt = next((t for t in tasks if t["status"] in ("doing", "todo")), None)
pct = round(done * 100 / total)


def phase_block(ph):
    ts = [t for t in tasks if t["phase"] == ph]
    d = sum(t["status"] == "done" for t in ts)
    rows = "".join(
        f'<li class="t {t["status"]}"><span class="chip">{LABEL[t["status"]]}</span>'
        f'<span class="tt">{e(t["title"])}</span>'
        + (f'<span class="nt">{e(t["note"])}</span>' if t["note"] else "")
        + (f'<span class="dt">{e(t["updated"])}</span>' if t["updated"] else "")
        + "</li>" for t in ts)
    num, name = ph.split(" ", 1)
    return (f'<section class="ph"><header><span class="pn">{e(num)}</span><h3>{e(name)}</h3>'
            f'<span class="pc">{d}/{len(ts)}</span><span class="bar"><i style="width:{round(d*100/len(ts))}%"></i></span>'
            f'</header><ol>{rows}</ol></section>')


PINS = [
    ("屏幕 SCL", "GPIO18", "VSPI 时钟"), ("屏幕 SDA", "GPIO23", "VSPI 数据"), ("屏幕 CS", "GPIO5", "片选"),
    ("屏幕 DC", "GPIO16", ""), ("屏幕 RES", "GPIO17", ""), ("背光开关", "GPIO4", "N-MOSFET 栅极，高 = 亮"),
    ("按键（唯一）", "GPIO0", "板载 BOOT 键"), ("MAX98357A BCLK", "GPIO26", "首选功放"),
    ("MAX98357A LRC", "GPIO27", ""), ("MAX98357A DIN", "GPIO33", ""), ("功放关断 SD", "GPIO13", "可选"),
    ("HAA8002D 输入", "GPIO25", "备选：内置 DAC → 1 µF → IN"), ("状态灯", "GPIO2", "板载 LED"),
    ("麦克风 SCK / WS / SD", "14 / 32 / 35", "INMP441，可选，3.3V 供电"),
]
pins = "".join(f"<tr><td>{e(a)}</td><td class='g'>{e(b)}</td><td>{e(c)}</td></tr>" for a, b, c in PINS)

HW = [("ESP32-WROOM-32 开发板", "有", "a4:cf:12:81:71:04，原固件已备份"),
      ("1.5\" 240×280 屏（GC9306）", "有", "和 C3 眼睛板同款"),
      ("HAA8002D 功放 + 4 Ω 3 W 喇叭", "有", "备选音频方案"),
      ("MAX98357A I2S 功放", "待买", "Amazon.es 紫色模块（已选）"),
      ("INMP441 I2S 麦克风", "待买", "Amazon.es 3 个装（已选），可选的语音输入")]
hw = "".join(f"<tr><td>{e(a)}</td><td><span class='hw {'ok' if b == '有' else 'buy'}'>{e(b)}</span></td>"
             f"<td>{e(c)}</td></tr>" for a, b, c in HW)

now = datetime.datetime.now().strftime("%Y-%m-%d %H:%M")
cur = (f"进行中：{e(doing[0]['title'])}" if doing else (f"下一步：{e(nxt['title'])}" if nxt else "全部完成"))

page = f"""<!DOCTYPE html>
<html lang="zh-CN"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>桌面小伙伴计划</title>
<link rel="preconnect" href="https://fonts.googleapis.com"><link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Noto+Sans+SC:wght@400;700;900&display=swap">
<style>
/* VOICE: a maker's build sheet, calm and exact
   IDEA: the wiring card that comes in a kit box: board in the middle, parts wired to it, checklist below
   PICTURE: SVG wiring diagram of ESP32, screen, amp and the one button, wires in signal colours
   COLOUR and TYPE: white / deep ink, Claude-critter orange #CE6246 accent, signal blue support; Noto Sans SC
   LAYOUT: header + progress, big wiring card, phases as checklists, pins and parts tables */
:root{{color-scheme:light dark;--bg:light-dark(#fbfaf8,#111318);--ink:light-dark(#16181d,#eceae6);--mute:light-dark(#62656d,#a4a7ae);
--line:light-dark(#e4e1dc,#2a2d35);--card:light-dark(#ffffff,#181b21);--acc:#ce6246;--blue:light-dark(#1d5fd0,#6ea2ff);--ok:light-dark(#1f7a4d,#5fd39a)}}
:root[data-theme=light]{{color-scheme:light}}:root[data-theme=dark]{{color-scheme:dark}}
*{{box-sizing:border-box;min-width:0}}
body{{margin:0;background:var(--bg);color:var(--ink);font:16px/1.6 "Noto Sans SC",system-ui,sans-serif;overflow-x:clip}}
.band{{padding:clamp(24px,4vw,56px) max(5vw,16px);max-width:1240px;margin:0 auto}}
h1{{font-size:clamp(30px,5vw,46px);line-height:1.08;margin:0 0 6px;font-weight:900;text-wrap:balance}}
h2{{font-size:22px;margin:0 0 14px}} h3{{font-size:18px;margin:0}}
.sub{{color:var(--mute);margin:0 0 20px;max-width:70ch}}
.top{{display:grid;grid-template-columns:minmax(0,1fr) minmax(0,1.35fr);gap:clamp(18px,3vw,40px);align-items:center}}
.big{{font-size:clamp(48px,8vw,84px);font-weight:900;line-height:1;color:var(--acc)}}
.big small{{font-size:.32em;color:var(--mute);font-weight:700;margin-left:8px}}
.prog{{height:12px;border-radius:6px;background:var(--line);overflow:hidden;margin:14px 0 10px}}
.prog i{{display:block;height:100%;background:var(--acc)}}
.now{{font-weight:700}}
.card{{background:var(--card);border:1px solid var(--line);border-radius:16px;padding:10px}}
.fig{{position:relative;aspect-ratio:16/10}}.fig svg{{position:absolute;inset:0;width:100%;height:100%}}
.ph{{border-top:1px solid var(--line);padding:18px 0}}
.ph header{{display:grid;grid-template-columns:auto minmax(0,1fr) auto 120px;gap:12px;align-items:center}}
.pn{{width:34px;height:34px;border-radius:50%;display:grid;place-items:center;background:var(--ink);color:var(--bg);font-weight:900}}
.pc{{color:var(--mute);font-variant-numeric:tabular-nums}}
.bar{{height:8px;border-radius:4px;background:var(--line);overflow:hidden}}.bar i{{display:block;height:100%;background:var(--acc)}}
ol{{list-style:none;margin:10px 0 0;padding:0 0 0 46px}}
.t{{display:grid;grid-template-columns:64px minmax(0,1fr) auto;gap:4px 12px;padding:7px 0;align-items:baseline}}
.chip{{font-size:13px;font-weight:700;border-radius:999px;padding:1px 0;text-align:center;border:1px solid var(--line);color:var(--mute)}}
.done .chip{{background:var(--ok);border-color:var(--ok);color:#fff}} .done .tt{{color:var(--mute)}}
.doing .chip{{background:var(--acc);border-color:var(--acc);color:#fff}} .doing .tt{{font-weight:700}}
.blocked .chip{{border-color:var(--acc);color:var(--acc)}}
.nt{{grid-column:2;font-size:14px;color:var(--mute);overflow-wrap:anywhere}} .dt{{grid-column:3;grid-row:1;font-size:13px;color:var(--mute);white-space:nowrap}}
.two{{display:grid;grid-template-columns:minmax(0,1fr) minmax(0,1fr);gap:clamp(18px,3vw,40px)}}
table{{width:100%;border-collapse:collapse;font-size:15px}} td,th{{padding:7px 8px;border-bottom:1px solid var(--line);text-align:left;vertical-align:top}}
th{{font-size:13px;color:var(--mute);font-weight:700}} .g{{font-weight:700;color:var(--blue);white-space:nowrap}}
.hw{{font-size:13px;font-weight:700;padding:1px 8px;border-radius:999px;white-space:nowrap}} .hw.ok{{background:var(--ok);color:#fff}} .hw.buy{{background:var(--acc);color:#fff}}
footer{{color:var(--mute);font-size:13px}}
@media(max-width:820px){{.top,.two{{grid-template-columns:minmax(0,1fr)}}}}
@media(max-width:600px){{ol{{padding-left:0}}.ph header{{grid-template-columns:auto minmax(0,1fr) auto}}.bar{{display:none}}.t{{grid-template-columns:56px minmax(0,1fr)}}.dt{{grid-column:2;grid-row:auto}}
table{{font-size:13px}}.stack thead{{display:none}}.stack tr{{display:grid;padding-block:10px}}.stack td{{display:flow-root;border:0;padding:3px 0;padding-inline-start:8em;text-align:start}}.stack td::before{{content:attr(data-l);float:inline-start;width:7.5em;margin-inline-start:-8em;white-space:normal}}.stack td:empty{{display:none}}}}
</style><script>new MutationObserver(()=>{{for(const c of document.querySelectorAll('.stack td:not([data-l])')){{let i=0,p=c;while(p=p.previousElementSibling)i+=p.colSpan;c.dataset.l=c.closest('table').rows[0].cells[i]?.textContent||''}}}}).observe(document,{{childList:true,subtree:true}})</script></head><body>
<div class="band top">
 <div>
  <h1>桌面小伙伴：一块 ESP32，一个按键，四个模式</h1>
  <p class="sub">经典 ESP32 + 240×280 屏 + 功放。短按 BOOT 切换：圣诞跳舞 · 蓝牙音箱 · Claude 状态表情 · 日历天气（里斯本）。</p>
  <div class="big">{pct}%<small>{done} / {total} 项完成</small></div>
  <div class="prog"><i style="width:{pct}%"></i></div>
  <p class="now">{cur}</p>
 </div>
 <div class="card fig" aria-label="接线图"><svg viewBox="0 0 640 400" role="img">
  <defs><filter id="sh" x="-10%" y="-10%" width="120%" height="130%"><feDropShadow dx="0" dy="3" stdDeviation="4" flood-opacity=".18"/></filter></defs>
  <g fill="none" stroke-width="3" stroke-linecap="round">
   <path d="M196 140 C 240 140 240 150 262 150" stroke="#1d5fd0"/><path d="M196 160 C 240 160 240 166 262 166" stroke="#1d5fd0"/>
   <path d="M196 180 C 240 180 240 182 262 182" stroke="#1d5fd0"/><path d="M196 200 C 240 200 240 198 262 198" stroke="#1d5fd0"/>
   <path d="M196 220 C 240 220 240 214 262 214" stroke="#1d5fd0"/><path d="M196 240 C 240 240 240 230 262 230" stroke="#e0a020"/>
   <path d="M378 160 C 420 160 420 150 452 150" stroke="#ce6246"/><path d="M378 176 C 420 176 420 170 452 170" stroke="#ce6246"/>
   <path d="M378 192 C 420 192 420 190 452 190" stroke="#ce6246"/><path d="M320 300 L 320 336" stroke="#6b6f78"/>
  </g>
  <g filter="url(#sh)">
   <rect x="262" y="70" width="116" height="230" rx="10" fill="#1c2633"/>
   <rect x="284" y="86" width="72" height="52" rx="4" fill="#c9ccd2"/><rect x="292" y="94" width="56" height="36" rx="2" fill="#9aa0a8"/>
   <rect x="300" y="262" width="40" height="24" rx="4" fill="#d6d8dc"/>
   <rect x="52" y="104" width="144" height="168" rx="14" fill="#0f1115"/><rect x="62" y="116" width="124" height="144" rx="6" fill="#18305c"/>
   <rect x="452" y="128" width="130" height="86" rx="8" fill="#5a2a8a"/>
   <circle cx="540" cy="292" r="44" fill="#2a2d33"/><circle cx="540" cy="292" r="28" fill="#43474f"/><circle cx="540" cy="292" r="10" fill="#6b6f78"/>
   <rect x="296" y="336" width="48" height="28" rx="6" fill="#ce6246"/>
  </g>
  <path d="M520 214 L 530 250" stroke="#ce6246" stroke-width="3" fill="none"/>
  <g fill="#ce6246"><rect x="104" y="170" width="40" height="14"/><rect x="96" y="176" width="56" height="6"/><rect x="108" y="184" width="4" height="6"/><rect x="116" y="184" width="4" height="6"/><rect x="128" y="184" width="4" height="6"/><rect x="136" y="184" width="4" height="6"/></g>
  <g fill="#0f1115"><rect x="112" y="173" width="3" height="6"/><rect x="133" y="173" width="3" height="6"/></g>
  <g font-family="Noto Sans SC,sans-serif" font-size="15" font-weight="700" fill="currentColor">
   <text x="124" y="296" text-anchor="middle" fill="var(--ink)">屏幕 GC9306</text>
   <text x="320" y="60" text-anchor="middle" fill="var(--ink)">ESP32-WROOM-32</text>
   <text x="517" y="118" text-anchor="middle" fill="var(--ink)">MAX98357A</text>
   <text x="540" y="356" text-anchor="middle" fill="var(--ink)">4 Ω 3 W</text>
   <text x="320" y="388" text-anchor="middle" fill="var(--ink)">BOOT 键 GPIO0</text>
  </g>
  <g font-family="Noto Sans SC,sans-serif" font-size="12" fill="var(--mute)">
   <text x="226" y="132" text-anchor="middle">18 23 5 16 17 4</text><text x="415" y="140" text-anchor="middle">26 27 33</text>
  </g>
 </svg></div>
</div>
<div class="band"><h2>进度</h2>{''.join(phase_block(p) for p in phases)}</div>
<div class="band two">
 <div><h2>引脚</h2><p class="sub"><a href="https://claude.ai/artifact/DURoaWR3Yxnio8vNFYh7Kp">看直观的接线图（开发板俯视图）→</a></p><table class="stack"><thead><tr><th>用途</th><th>ESP32</th><th>说明</th></tr></thead><tbody>{pins}</tbody></table></div>
 <div><h2>硬件</h2><table class="stack"><thead><tr><th>零件</th><th>状态</th><th>说明</th></tr></thead><tbody>{hw}</tbody></table>
 <p class="sub" style="margin-top:16px">切换模式会重启约 1.5 秒：没有 PSRAM，经典蓝牙、BLE、Wi-Fi 每次只开一个。歌曲放在单独的 flash 分区，换歌不用重新编译。</p></div>
</div>
<footer class="band">repo tomdiynew/esp32-desk-buddy · 更新 {now} · {e(commit)}</footer>
</body></html>
"""
(HERE / "plan.html").write_text(page)
print("plan.html", done, "/", total)
