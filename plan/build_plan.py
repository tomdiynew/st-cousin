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



HW = [("ESP32-WROOM-32 开发板", "有", "a4:cf:12:81:71:04，st-cousin v0.12"),
      ("1.5\" 240×280 屏（GC9306）", "有", "还没接线；画面都来自模拟器"),
      ("MAX98357A I2S 功放", "有", "已接，会响"),
      ("喇叭 5×5×3 cm", "有", "正面朝前装在格栅后"),
      ("WS2812B 灯带 144 颗/米，1 m", "有", "外壳用 47 颗 ≈ 33 cm"),
      ("船型开关", "有", "4 个：总电源 / 屏 / 灯带 / 喇叭"),
      ("6×6 轻触按键", "有", "4 个：◀ OK ▶ + 玩偶肚子"),
      ("INMP441 I2S 麦克风", "不装", "2026-12-12 决定不要"),
      ("USB-C 电源座 + 5V 3A 电源", "待买", "外壳背面；另 1000 µF、330 Ω、10k/20k 电阻")]
hw = "".join(f"<tr><td>{e(a)}</td><td><span class='hw {'ok' if b == '有' else ('way' if b in ('在路上', '待定') else 'buy')}'>{e(b)}</span></td>"
             f"<td>{e(c)}</td></tr>" for a, b, c in HW)

W = (HERE.parent / "docs" / "wiring.html").read_text()
EN = (HERE.parent / "docs" / "enclosure.html").read_text()
encl_css = EN.split("<!--ENCL-CSS-START-->")[1].split("<!--ENCL-CSS-END-->")[0]
encl_html = EN.split("<!--ENCL-HTML-START-->")[1].split("<!--ENCL-HTML-END-->")[0]
def part(name):
    return W.split(f"<!--WIRING-{name}-START-->")[1].split(f"<!--WIRING-{name}-END-->")[0]
wiring_css, wiring_html, wiring_js = part("CSS"), part("HTML"), part("JS")
now = datetime.datetime.now().strftime("%Y-%m-%d %H:%M")
cur = (f"进行中：{e(doing[0]['title'])}" if doing else (f"下一步：{e(nxt['title'])}" if nxt else "全部完成"))

page = f"""<!DOCTYPE html>
<html lang="zh-CN"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>st-cousin 计划</title>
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
.hw{{font-size:13px;font-weight:700;padding:1px 8px;border-radius:999px;white-space:nowrap}} .hw.ok{{background:var(--ok);color:#fff}} .hw.buy{{background:var(--acc);color:#fff}} .hw.way{{background:var(--blue);color:#fff}}
footer{{color:var(--mute);font-size:13px}}
@media(max-width:820px){{.top,.two{{grid-template-columns:minmax(0,1fr)}}}}
@media(max-width:600px){{ol{{padding-left:0}}.ph header{{grid-template-columns:auto minmax(0,1fr) auto}}.bar{{display:none}}.t{{grid-template-columns:56px minmax(0,1fr)}}.dt{{grid-column:2;grid-row:auto}}
table{{font-size:13px}}.stack thead{{display:none}}.stack tr{{display:grid;padding-block:10px}}.stack td{{display:flow-root;border:0;padding:3px 0;padding-inline-start:8em;text-align:start}}.stack td::before{{content:attr(data-l);float:inline-start;width:7.5em;margin-inline-start:-8em;white-space:normal}}.stack td:empty{{display:none}}}}
</style><script>new MutationObserver(()=>{{for(const c of document.querySelectorAll('.stack td:not([data-l])')){{let i=0,p=c;while(p=p.previousElementSibling)i+=p.colSpan;c.dataset.l=c.closest('table').rows[0].cells[i]?.textContent||''}}}}).observe(document,{{childList:true,subtree:true}})</script>{wiring_css}{encl_css}</head><body>
<div class="band top">
 <div>
  <h1>st-cousin：一块 ESP32，四个模式，一个外壳</h1>
  <p class="sub">经典 ESP32 + 1.5" 240×280 屏 + MAX98357A 功放 + 5 cm 喇叭。四个模式：圣诞跳舞 · Claude 状态表情 · 日历天气 · 待办，闹钟随时响（诺基亚铃声）。设置和说明书在手机网页 st-cousin.local。下一步：外壳（左 Claude 玩偶、中屏幕、右笔筒）。</p>
  <div class="big">{pct}%<small>{done} / {total} 项完成</small></div>
  <div class="prog"><i style="width:{pct}%"></i></div>
  <p class="now">{cur}</p>
 </div>
 <div class="card" style="padding:14px 16px"><h2 style="font-size:18px;margin:0 0 6px">硬件</h2><table class="stack"><thead><tr><th>零件</th><th>状态</th><th>说明</th></tr></thead><tbody>{hw}</tbody></table></div>
</div>
<div class="band"><h2>运行效果（Mac 模拟器，真实固件代码）</h2><div class="two"><div class="card" style="padding:0;overflow:hidden;background:#000"><img src="art/sim-demo.gif" alt="模拟器录像" style="display:block;width:100%;image-rendering:pixelated"></div><div><p class="sub" style="margin:0">固件原样编译到 Mac 上，只把 ESP-IDF 换成替身（tools/sim），画面和板子上一模一样（v0.13，2026-12-09 录）。录像顺序：</p><ol style="padding-left:20px;margin:8px 0;color:var(--mute);font-size:15px"><li>菜单：模式是一排卡片，短按往左滑到下一个，最后一个之后绕回第一个</li><li>圣诞：圣诞老人弹吉他跳舞（板子上同时放歌）</li><li>Claude：工作中 → 需要你（橙框，右上角 +1 = 还有一个会话）→ 完成</li><li>日历：今天 → 月历 → 5 天天气 → 待办，长按换画面</li><li>待办清单（两页时长按翻页）</li><li>闹钟：任何模式都会响，诺基亚铃声</li></ol><p class="sub">屏幕还没接线，所以画面都来自模拟器。固件通过 Wi-Fi 更新（tools/push.sh），不用插 USB。</p></div></div></div>
{encl_html}
<div class="band"><h2>进度</h2>{''.join(phase_block(p) for p in phases)}</div>
{wiring_html}
<footer class="band">repo tomdiynew/st-cousin · 更新 {now} · {e(commit)}</footer>
{wiring_js}
</body></html>
"""
(HERE / "plan.html").write_text(page)
print("plan.html", done, "/", total)
