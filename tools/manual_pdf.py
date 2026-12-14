#!/usr/bin/env python3
"""Make printable PDFs of the user manual: build/st-cousin-manual-<lang>.pdf (A4, headless Chrome).

    python3 tools/manual_pdf.py [IP]    IP fills {your IP} (default: the IP in .board_ip or "st-cousin.local")
The two board photos are taken from docs/photos/ at full size (the board only holds small copies).
"""
import os, re, subprocess, sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
CHROME = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
CSS = """
@page{size:A4;margin:14mm 14mm 16mm}
body{font:10.5pt/1.45 -apple-system,"Helvetica Neue","PingFang SC",sans-serif;color:#1d2330}
h2{font-size:15pt;margin:0 0 6pt;padding-bottom:3pt;border-bottom:2px solid #15bbf0}
h3{font-size:11.5pt;margin:10pt 0 4pt}
.card{margin:0 0 12pt}
.card:first-child h2{font-size:20pt}
p,li{margin:3pt 0}
table{border-collapse:collapse;width:100%;margin:6pt 0;font-size:9.5pt;break-inside:avoid}
th,td{border:1px solid #c8ced8;padding:3pt 5pt;text-align:left;vertical-align:top}
th{background:#eef2f6}
code{font:9pt Menlo,monospace;background:#f1f3f6;padding:0 2pt;border-radius:2pt;word-break:break-all}
figure{margin:6pt 0;text-align:center;break-inside:avoid}
figure img{border:1px solid #d5dae2;border-radius:4pt}
figure.shot{display:inline-block;width:31%;vertical-align:top;margin:3pt 0.8%}
figure.shot img{width:100%}
figure.page{float:right;width:46mm;margin:0 0 6pt 8pt}
figure.page img{width:46mm;max-height:150mm;object-fit:cover;object-position:top}
.card{clear:both}
h2,h3{clear:none;break-after:avoid}
figure.photo img{width:150mm}
figcaption{font-size:8.5pt;color:#555;margin-top:2pt;text-align:left}
"""
TITLE = {"en": "st-cousin · user manual", "zh": "st-cousin 使用说明书"}


def main():
    ip = sys.argv[1] if len(sys.argv) > 1 else "st-cousin.local"
    out_dir = os.path.join(ROOT, "build")
    os.makedirs(out_dir, exist_ok=True)
    for lang in ("en", "zh"):
        body = open(os.path.join(ROOT, "manual", f"manual-{lang}.html"), encoding="utf-8").read()
        body = body.replace("{your IP}", ip)
        body = body.replace('<figure class="page"><img src="/m/photo_front.webp"',
                            f'<figure class="photo"><img src="file://{ROOT}/docs/photos/front.jpg"')
        body = body.replace('<figure class="page"><img src="/m/photo_keys.webp"',
                            f'<figure class="photo"><img src="file://{ROOT}/docs/photos/top-keys.jpg"')
        body = re.sub(r'src="/m/', f'src="file://{ROOT}/manual/img/', body)
        body = body.replace(' loading="lazy"', "")
        html = (f'<!DOCTYPE html><html lang="{lang}"><head><meta charset="utf-8"><title>{TITLE[lang]}</title>'
                f"<style>{CSS}</style></head><body>{body}</body></html>")
        src = os.path.join(out_dir, f"manual-print-{lang}.html")
        open(src, "w", encoding="utf-8").write(html)
        pdf = os.path.join(out_dir, f"st-cousin-manual-{lang}.pdf")
        subprocess.run([CHROME, "--headless", "--disable-gpu", "--allow-file-access-from-files",
                        "--no-pdf-header-footer", f"--print-to-pdf={pdf}", "file://" + src],
                       check=True, capture_output=True)
        print(pdf)


if __name__ == "__main__":
    main()
