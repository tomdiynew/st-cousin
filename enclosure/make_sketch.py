#!/usr/bin/env python3
"""Enclosure concept for st-cousin -> docs/enclosure.html (embedded in the plan page by plan/build_plan.py).
All drawing units are millimetres (to scale). Change the numbers here, then rebuild the plan."""
import math
import pathlib

HERE = pathlib.Path(__file__).parent
W, D, H = 200, 85, 56          # base: width, depth, height
POD = (72, 128, 64)            # screen pod: x from, x to, height above base
CUP = (140, 196, 100)          # pen holder: x from, x to, top above desk
DESK = 150                     # y of the desk in the front view
TOP = DESK - H                 # y of the base top
ORANGE, CREAM = "#d97757", "#f4e9dc"


def star(cx, cy, r_out, r_in, n=11):
    pts = []
    for i in range(2 * n):
        a = -math.pi / 2 + i * math.pi / n
        r = (r_out + (1.5 if i % 4 == 0 else 0)) if i % 2 == 0 else r_in
        pts.append(f"{cx + r * math.cos(a):.1f},{cy + r * math.sin(a):.1f}")
    return " ".join(pts)


def lab(x, y, tx, ty, text, anchor="start"):
    return (f'<line x1="{x}" y1="{y}" x2="{tx}" y2="{ty}" class="ld"/>'
            f'<text x="{tx + (1 if anchor == "start" else -1)}" y="{ty + 1.3}" class="lb" text-anchor="{anchor}">{text}</text>')


def front():
    s = []
    # LED underglow on the desk
    s.append(f'<ellipse cx="{W/2}" cy="{DESK+2}" rx="{W/2+6}" ry="6" fill="url(#glow)"/>')
    s.append(f'<line x1="-6" y1="{DESK}" x2="{W+8}" y2="{DESK}" class="desk"/>')
    # pen holder (behind the base, sunk into it)
    x0, x1, top = CUP
    s.append(f'<rect x="{x0}" y="{DESK-top}" width="{x1-x0}" height="{top-H+4}" rx="5" class="shell"/>')
    s.append(f'<circle cx="{(x0+x1)/2}" cy="{DESK-top+22}" r="11" fill="{ORANGE}" opacity=".9"/>'
             f'<text x="{(x0+x1)/2}" y="{DESK-top+23.6}" class="tiny" text-anchor="middle" fill="#fff">st</text>')
    for k in range(3):  # pens
        s.append(f'<rect x="{x0+12+k*12}" y="{DESK-top-26+k*6}" width="5" height="30" rx="2" fill="#555b66"/>')
    # base
    s.append(f'<rect x="0" y="{TOP}" width="{W}" height="{H}" rx="8" class="shell"/>')
    # speaker grille
    s.append(f'<rect x="8" y="{TOP+8}" width="112" height="{H-14}" rx="5" fill="#2b2d33"/>')
    holes = []
    for gx in range(12, 118, 4):
        for gy in range(TOP + 12, DESK - 8, 4):
            holes.append(f'<circle cx="{gx}" cy="{gy}" r="1.1"/>')
    s.append(f'<g fill="#555a64">{"".join(holes)}</g>')
    s.append(f'<rect x="70" y="{TOP+3}" width="50" height="50" rx="4" class="hid"/>')
    # control panel: 4 rockers + 3 keys
    s.append(f'<rect x="124" y="{TOP+4}" width="72" height="{H-9}" rx="6" fill="{CREAM}" stroke="#c9beb0" stroke-width=".6"/>')
    for i, t in enumerate(["总", "屏", "灯", "声"]):
        rx = 127 + i * 17.5
        s.append(f'<rect x="{rx}" y="{TOP+8}" width="15" height="21" rx="2" fill="#2b2d33"/>'
                 f'<rect x="{rx+2}" y="{TOP+10}" width="11" height="9" rx="1.5" fill="{"#e0533d" if i == 0 else "#4a4f5a"}"/>'
                 f'<text x="{rx+7.5}" y="{TOP+34}" class="tiny" text-anchor="middle">{t}</text>')
    for i, t in enumerate(["◀", "OK", "▶", "↩"]):
        kx = 133 + i * 18
        s.append(f'<circle cx="{kx}" cy="{TOP+43}" r="5" fill="{"#e0533d" if i == 1 else "#3a3e47"}"/>'
                 f'<text x="{kx}" y="{TOP+44.3}" class="tiny" text-anchor="middle" fill="#fff">{t}</text>')
    # screen pod
    p0, p1, ph = POD
    s.append(f'<rect x="{p0}" y="{TOP-ph}" width="{p1-p0}" height="{ph+6}" rx="7" class="shell"/>')
    s.append(f'<rect x="{p0+5}" y="{TOP-ph+6}" width="{p1-p0-10}" height="{ph-12}" rx="4" fill="#15171c"/>')
    cx = (p0 + p1) / 2
    s.append(f'<rect x="{cx-12.4}" y="{TOP-ph+14}" width="24.8" height="28.9" fill="#2a63d6"/>'
             f'<text x="{cx}" y="{TOP-ph+30}" class="tiny" text-anchor="middle" fill="#fff">20:41</text>')
    s.append(f'<circle cx="{cx}" cy="{TOP-ph+2.6}" r="1" fill="#15171c"/>')  # mic hole
    # mascot (inspired by the Claude spark; personal desk toy)
    mx, my = 34, TOP - 36
    s.append(f'<rect x="{mx-9}" y="{my+16}" width="7" height="{TOP-my-17}" rx="3.5" fill="{ORANGE}"/>'
             f'<rect x="{mx+2}" y="{my+16}" width="7" height="{TOP-my-17}" rx="3.5" fill="{ORANGE}"/>'
             f'<ellipse cx="{mx-7}" cy="{TOP-1.5}" rx="6" ry="2.6" fill="#b85a3d"/><ellipse cx="{mx+7}" cy="{TOP-1.5}" rx="6" ry="2.6" fill="#b85a3d"/>')
    s.append(f'<path d="M{mx-17},{my+2} q-9,-4 -12,-14" stroke="{ORANGE}" stroke-width="4" fill="none" stroke-linecap="round"/>'
             f'<path d="M{mx+17},{my+4} q8,4 10,12" stroke="{ORANGE}" stroke-width="4" fill="none" stroke-linecap="round"/>')
    s.append(f'<polygon points="{star(mx, my, 25, 15)}" fill="{ORANGE}" stroke="{ORANGE}" stroke-width="3" stroke-linejoin="round"/>')
    s.append(f'<circle cx="{mx-5}" cy="{my-4}" r="2" fill="#2b1b14"/><circle cx="{mx+5}" cy="{my-4}" r="2" fill="#2b1b14"/>'
             f'<path d="M{mx-4},{my+1} q4,3.5 8,0" stroke="#2b1b14" stroke-width="1.1" fill="none" stroke-linecap="round"/>')
    s.append(f'<circle cx="{mx}" cy="{my+9}" r="5" fill="{CREAM}" stroke="#b85a3d" stroke-width=".6"/>')
    # labels
    s.append(f'<line x1="{mx-5}" y1="{my+9}" x2="-3" y2="{my+11}" class="ld"/>'
             f'<text x="-4" y="{my+9}" class="lb" text-anchor="end">玩偶肚子</text>'
             f'<text x="-4" y="{my+14}" class="lb" text-anchor="end">= 按键</text>')
    s.append(lab(cx, TOP - ph + 2.6, cx + 22, TOP - ph - 6, "麦克风孔（预留）"))
    s.append(lab(95, TOP + 28, 62, TOP + 64, "喇叭 50×50 在格栅后", "end"))
    s.append(lab(186, TOP + 18, 205, TOP + 2, "4 个船型开关"))
    s.append(lab(180, TOP + 43, 205, TOP + 52, "4 个按键：◀ OK ▶ 返回"))
    s.append(lab(150, DESK + 4, 165, DESK + 9, "灯带：底部一圈，照亮桌面"))
    # dimensions
    s.append(f'<line x1="0" y1="{DESK+12}" x2="{W}" y2="{DESK+12}" class="dim"/><text x="{W/2}" y="{DESK+16.5}" class="lb" text-anchor="middle">200 mm</text>')
    s.append(f'<line x1="-4" y1="{TOP}" x2="-4" y2="{DESK}" class="dim"/><text x="-5.5" y="{TOP+H/2}" class="lb" text-anchor="end">56</text>')
    s.append(f'<line x1="{x1+4}" y1="{DESK-top}" x2="{x1+4}" y2="{TOP}" class="dim"/><text x="{x1+5.5}" y="{DESK-top+22}" class="lb">笔筒高 100</text>')
    return f'<svg viewBox="-30 12 262 162" role="img" aria-label="正视图">{"".join(s)}</svg>'


def top():
    s = [f'<rect x="0" y="0" width="{W}" height="{D}" rx="8" class="shell"/>']
    box = lambda x, y, w, h, t, c="#dfe6f3", st="#7d8fb3": (
        f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="2" fill="{c}" stroke="{st}" stroke-width=".6"/>'
        f'<text x="{x+w/2}" y="{y+h/2+1.3}" class="tiny" text-anchor="middle">{t}</text>')
    s.append(box(8, 6, 28, 55, "ESP32"))
    s.append(f'<rect x="17" y="2" width="10" height="5" fill="#2b2d33"/><text x="22" y="-2" class="tiny" text-anchor="middle">烧录口</text>')
    s.append(box(44, 38, 18, 18, "功放"))
    s.append(box(70, 53, 50, 30, "喇叭", "#e6e1da", "#8f8579"))
    s.append(box(124, 63, 72, 20, "开关 + 按键面板", CREAM, "#c9beb0"))
    s.append(box(140, 4, 56, 56, "笔筒（下沉）", "#ecebe8", "#a9a6a0"))
    s.append(box(90, 1, 14, 8, "USB-C 5V", "#d8d8d8", "#777"))
    s.append(f'<rect x="{POD[0]}" y="26" width="{POD[1]-POD[0]}" height="24" rx="4" class="dash"/>'
             f'<text x="100" y="31" class="tiny" text-anchor="middle">屏幕座（在顶面上，后仰 10°）</text>'
             f'<circle cx="100" cy="38" r="2" class="dash"/><text x="104" y="39.3" class="tiny">麦克风（预留）</text>'
             f'<rect x="95" y="44" width="10" height="4" fill="#9aa3b5"/><text x="107" y="47.3" class="tiny">走线孔</text>')
    s.append(f'<rect x="14" y="62" width="40" height="18" rx="9" class="dash"/><text x="34" y="73" class="tiny" text-anchor="middle">玩偶站位</text>')
    s.append(f'<path d="M1.5,14 V83.5 H198.5 V14" fill="none" stroke="{ORANGE}" stroke-width="1.4" stroke-dasharray="2 1.4"/>')
    s.append(lab(198.5, 30, 206, 22, "灯带槽（底面）"))
    s.append(f'<text x="100" y="96" class="lb" text-anchor="middle">前面 ↓</text>')
    s.append(f'<line x1="-4" y1="0" x2="-4" y2="{D}" class="dim"/><text x="-5.5" y="{D/2}" class="lb" text-anchor="end">85</text>')
    return f'<svg viewBox="-30 -8 262 108" role="img" aria-label="俯视图（顶盖拿掉）">{"".join(s)}</svg>'


CSS = """<style>
.encl svg{width:100%;height:auto;display:block}
.encl .shell{fill:light-dark(#dcd8d1,#3a3d44);stroke:light-dark(#b9b3a9,#565a63);stroke-width:.7}
.encl .hid{fill:none;stroke:#e9b44c;stroke-width:.6;stroke-dasharray:1.5 1}
.encl .dash{fill:none;stroke:light-dark(#5a6274,#9aa3b5);stroke-width:.6;stroke-dasharray:1.5 1}
.encl .desk{stroke:light-dark(#8a7a66,#6b5f50);stroke-width:1}
.encl .ld{stroke:light-dark(#6f7380,#9aa0ad);stroke-width:.35}
.encl .dim{stroke:light-dark(#6f7380,#9aa0ad);stroke-width:.35;marker-start:url(#ar);marker-end:url(#ar)}
.encl .lb{font-size:4px;fill:var(--ink)} .encl .tiny{font-size:3.2px;fill:light-dark(#2b2d33,#e6e6e6)}
.encl .grid3{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,330px),1fr));gap:18px;margin-top:18px}
.encl .grid3 .card{padding:16px 18px} .encl .grid3 h3{margin:0 0 6px} .encl .grid3 p,.encl .grid3 li{font-size:15px}
.encl .grid3 ul{padding-left:18px;margin:6px 0}
</style>"""

DEFS = """<svg width="0" height="0" style="position:absolute"><defs>
<radialGradient id="glow"><stop offset="0" stop-color="#ff9a5c" stop-opacity=".75"/><stop offset="1" stop-color="#ff9a5c" stop-opacity="0"/></radialGradient>
<marker id="ar" viewBox="0 0 6 6" refX="3" refY="3" markerWidth="3" markerHeight="3" orient="auto-start-reverse"><path d="M0,0 L6,3 L0,6 z" fill="#8a8f9b"/></marker>
</defs></svg>"""

TEXT = """
<div class="grid3">
<div class="card"><h3>布局思路</h3>
<p>一个长条底座（200 × 85 × 56 mm），上面从左到右三样东西：</p>
<ul><li><b>左：Claude 玩偶</b>，站在底座顶面上，约 48 × 75 mm，橙色。它的肚子就是大按键：闹钟响时拍它一下就停，平时当快捷键。</li>
<li><b>中：屏幕座</b>，正好在整机中线上，56 × 64 mm，往后仰 10°，看起来更舒服。顶上开一个小孔给麦克风（先预留）。</li>
<li><b>右：笔筒</b>，56 × 56 mm、离桌面 100 mm 高，下半截沉进底座，可以拔出来洗。</li></ul>
<p>底座正面和参考图一样：左边一大块喇叭格栅（喇叭在屏幕正下方），右边一块浅色控制面板，放开关和按键。你写了两次「左边」，我理解为笔筒在右边。</p></div>

<div class="card"><h3>按键：前面板 4 个 + 玩偶 1 个（另有背面复位键）</h3>
<table><tr><th>按键</th><th>引脚</th><th>作用</th></tr>
<tr><td>◀</td><td class="g">GPIO19</td><td>上一个（菜单、日历、待办翻页）</td></tr>
<tr><td>OK（红色）</td><td class="g">GPIO21</td><td>确认：短按打开菜单 / 打开选中的模式，长按是模式自己的功能</td></tr>
<tr><td>▶</td><td class="g">GPIO25</td><td>下一个</td></tr>
<tr><td>↩ 返回</td><td class="g">GPIO15</td><td>菜单里关菜单；模式里回首页（日历今天、待办第 1 页）</td></tr>
<tr><td>玩偶肚子</td><td class="g">GPIO34</td><td>停闹钟 / 贪睡，Claude 模式里看下一个会话。34 是只输入脚，要加 10 kΩ 上拉到 3.3V</td></tr>
<tr><td>复位（背面小孔）</td><td class="g">EN</td><td>拿牙签按，死机时用</td></tr></table>
<p>前面板 4 个键固件已支持（v0.14：第一次按 ◀ ▶ 返回 就自动切到四键用法）。GPIO15 是启动配置脚，只要别在上电那一刻按住就没事。GPIO14 / 32 / 35 留给麦克风，所以按键就这 5 个。</p></div>

<div class="card"><h3>4 个开关怎么接</h3>
<ul><li><b>总电源</b>：USB-C 5V → 开关 → 5V 母线（ESP32 的 5V 脚、功放、灯带）。</li>
<li><b>屏幕</b>：断屏幕的 3.3V（VCC）。同时把屏的 VCC 经 10 kΩ 接到 <b>GPIO36</b>，固件看到断电就不再发数据、把屏幕引脚设成高阻（否则信号线会给屏「倒灌」供电），再打开时重新初始化屏幕。</li>
<li><b>灯带</b>：断灯带的 5V。5V 经 10k/20k 分压接到 <b>GPIO39</b>，断电时固件不发数据；数据线上本来就有 330 Ω，倒灌电流很小。</li>
<li><b>喇叭</b>：串在喇叭的一根线上（功放输出和喇叭之间），最简单最安全。关掉后连底噪也没有了。</li></ul>
<p>注意：开发板自己的 USB 口和外面的 USB-C 不要同时插，或者插板子 USB 时把总开关关掉。平时用 Wi-Fi 更新，用不着插线。</p></div>

<div class="card"><h3>灯带：剪 47 颗，约 33 cm</h3>
<p>你的灯带是 144 颗/米（每颗 6.9 mm）。做底座下面的一圈「桌面氛围光」，前面加两侧呈 U 形，后面不放（贴墙看不到）：</p>
<table><tr><td>前边 192 mm</td><td>27 颗</td></tr><tr><td>左、右两侧各 70 mm</td><td>各 10 颗</td></tr><tr><td><b>合计</b></td><td><b>47 颗 ≈ 33 cm</b></td></tr></table>
<p>灯珠朝下，装在底面一条 10 mm 宽的槽里，光打到桌面上，看不到一颗颗的灯点。47 颗全白最亮约 2.8 A，固件里把总电流封顶 1.2 A（够亮了），配 5V 3A 电源。剩下约 67 cm 留着备用。简化版：只做前边，27 颗 ≈ 19 cm。</p></div>

<div class="card"><h3>麦克风：先预留，做「按住说话」</h3>
<p><b>用法</b>：按住玩偶肚子说话，屏幕上实时出现你说的字，一边说一边变；松手就定稿。闹钟响时按它还是停闹钟。</p>
<p><b>怎么做</b>：ESP32 没有 PSRAM，自己跑不了语音识别，所以按住时把 16 kHz 声音通过 Wi-Fi 实时传给 mini1 上的一个小服务。服务用本地流式识别（sherpa-onnx 中英双语流式模型，免费、离线），每 0.2–0.5 秒把识别到的文字发回板子显示。不花钱，声音不出家门。</p>
<p><b>要先决定</b>：屏幕现在只有英文字体。说英文马上能显示；要显示中文，需要加一套 16 px 中文点阵字库（约 200 KB，常用 6763 字），可以放进一个数据分区。这得用 USB 改一次分区表，或者把说明书挪地方。</p>
<p><b>安装</b>：INMP441 模块（约 14 × 14 mm）贴在屏幕座顶部的 2 mm 小孔后面，中间垫一圈软胶。它离喇叭有 6 cm 以上，而且不在同一个腔体里，回声小。引脚留好：SCK <span class="g">GPIO14</span>、WS <span class="g">GPIO32</span>、SD <span class="g">GPIO35</span>。不装的时候孔用一个小塞子堵上，或者先不开孔，打印时只留出位置。</p></div>

<div class="card"><h3>打印件（7 个）</h3>
<ul><li>底座下壳（带 M3 热熔螺母）+ 顶盖：浅灰（参考图那种灰色带黑点的 PLA）</li>
<li>喇叭格栅面板：深灰，正面朝下打印，孔最整齐</li>
<li>控制面板：奶白，单独打印，卡进底座</li>
<li>屏幕座：前框 + 后盖两件</li>
<li>笔筒：可拔出，底部带定位凸台</li>
<li>Claude 玩偶：橙色，两只脚带螺丝柱，按键线从一条腿里穿下去；眼睛和嘴可以用黑色贴纸或分色打印</li>
<li>按键帽 4 个 + 灯带槽的白色扩散条（可选）</li></ul>
<p>Claude 标志是 Anthropic 的商标：做来自己桌上用没问题，模型就别公开分享或拿去卖。</p></div>
</div>
<p class="sub" style="margin-top:16px">尺寸是按常见模块估的（ESP32 开发板约 55 × 28 mm，MAX98357A 约 18 × 18 mm，1.5" 屏可视区约 25 × 29 mm，船型开关面框约 15 × 21 mm）。用卡尺量完实物后，改 <code>enclosure/make_sketch.py</code> 里的数字，再做 3D 模型。你写的「max9825a」我按 MAX98357A 理解。</p>
"""


def main():
    html = (f"<!--ENCL-CSS-START-->{CSS}<!--ENCL-CSS-END-->\n<!--ENCL-HTML-START-->"
            f'<div class="band encl"><h2>外壳设计（草图，按比例，单位 mm）</h2>{DEFS}'
            f'<div class="two"><div class="card"><h3 style="margin:4px 6px">正视图</h3>{front()}</div>'
            f'<div class="card"><h3 style="margin:4px 6px">俯视图（拿掉顶盖）</h3>{top()}</div></div>{TEXT}</div>'
            "<!--ENCL-HTML-END-->\n")
    out = HERE.parent / "docs" / "enclosure.html"
    out.write_text(html)
    # a standalone preview for checking the drawing
    (HERE / "preview.html").write_text('<!DOCTYPE html><meta charset="utf-8"><style>:root{color-scheme:light;--ink:#16181d}body{font-family:system-ui;margin:20px;width:1200px}.two{display:grid;grid-template-columns:1fr 1fr;gap:20px}.card{border:1px solid #ddd;border-radius:12px;padding:10px}.g{color:#1d5fd0;font-weight:700}</style>' + html)
    print(out)


main()
