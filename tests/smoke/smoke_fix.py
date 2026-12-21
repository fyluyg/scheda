#!/usr/bin/env python3
"""Smoke: CodeReview fix verifications.
1) seed: SubDetail-band $D{} collection + per-source numeric columns
2) handle_load: restored sources registered in engine -> export uses them
3) PNG: multi-series max_v is per-value (matches PDF), not per-category sum

Requires the designer service running on BASE (default port 18402) with
its output directory set to OUT_DIR.
"""
import json
import os
import struct
import sys
import urllib.request
import zlib

BASE = os.environ.get("SCHEDA_DESIGNER_URL", "http://127.0.0.1:18402")
OUT_DIR = os.environ.get("SCHEDA_DESIGNER_OUT", "/tmp/dload4/out")
REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GOLDEN = open(os.path.join(REPO, "samples/42_golden/42_golden.xml")).read()
CHART = open(os.path.join(REPO, "samples/22_chart/22_chart.xml")).read()

SUBDETAIL_XML = """<?xml version="1.0" encoding="UTF-8"?>
<Report name="SubDetailSeed">
  <Page width="595" height="842">
    <Data geometry="0,0,515,30" datasource="main">
      <Text geometry="0,0,200,30" content="$D{total}"/>
    </Data>
    <ReportFooter geometry="0,0,515,20">
      <Text geometry="0,0,200,20" content="$S{sum(total)}"/>
    </ReportFooter>
    <SubDetailBand datasource="d1">
      <SubDetailHeader geometry="0,0,515,20">
        <Text geometry="0,0,200,20" content="$D{col_a} $D{total}"/>
      </SubDetailHeader>
    </SubDetailBand>
  </Page>
</Report>"""

passed, failed = [], []


def check(name, cond, detail=""):
    (passed if cond else failed).append(name)
    print(("PASS " if cond else "FAIL ") + name +
          ((" | " + str(detail)) if detail and not cond else ""))


def post(path, obj):
    req = urllib.request.Request(BASE + path, data=json.dumps(obj).encode(),
                                 headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=60) as r:
        return json.loads(r.read().decode())


def get(path):
    with urllib.request.urlopen(BASE + path, timeout=60) as r:
        return json.loads(r.read().decode())


# ---- 1. SubDetail band $D{} collection + per-source numeric ----
r = post("/api/load", {"xml": SUBDETAIL_XML})
check("subdetail: load ok", r.get("ok"), r)
d = get("/api/data")
srcs = d.get("sources", {})
check("subdetail: d1 seeded (no nested Data band)", "d1" in srcs, srcs)
main_rows = json.loads(srcs.get("main", "[]"))
d1_rows = json.loads(srcs.get("d1", "[]"))
check("subdetail: main rows seeded", len(main_rows) == 3, main_rows)
check("subdetail: main.total numeric (aggregate)",
      isinstance(main_rows[0].get("total"), (int, float)) and
      isinstance(main_rows[1].get("total"), (int, float)),
      main_rows)
check("subdetail: d1.col_a string", d1_rows and isinstance(d1_rows[0].get("col_a"), str), d1_rows)
check("subdetail: d1.total string (per-source numeric)",
      d1_rows and isinstance(d1_rows[0].get("total"), str),
      d1_rows)

# ---- 2. restored sources registered -> export uses them, not demo ----
post("/api/load", {"xml": GOLDEN})
custom = [{"item": "CUSTOM-X", "amount": 1}]
sr = post("/api/save", {"sources": {"golden": json.dumps(custom)}, "main": "golden"})
check("restore: save ok", sr.get("ok"), sr)
r2 = post("/api/load", {"xml": GOLDEN})
check("restore: reload ok", r2.get("ok"), r2)
d2 = get("/api/data")
rows2 = json.loads(d2.get("sources", {}).get("golden", "[]"))
check("restore: panel shows saved rows (seed skipped)",
      rows2 and rows2[0].get("item") == "CUSTOM-X", rows2)
ex = post("/api/export", {"format": "svg"})
check("restore: export ok", ex.get("ok"), ex)
svg_text = ""
try:
    svg_text = open(os.path.join(OUT_DIR, "export_svg_1.svg")).read()
except OSError:
    pass
check("restore: exported SVG contains saved row", "CUSTOM-X" in svg_text,
      "missing CUSTOM-X")
check("restore: exported SVG has no demo row", "item-1" not in svg_text,
      "demo row leaked")

# ---- 3. PNG multi-series scaling (per-value max, not per-category sum) ----
# Food: North=10 South=10 (sum 20); Travel: North=12 South=0 (sum 12).
# Old max_v=20 -> Travel North bar top at ~60% height.
# New max_v=12 -> Travel North bar is full height (top at plot_y).
post("/api/load", {"xml": CHART})
chart_data = [{"category": "Food", "item": "Lunch", "region": "North", "amount": 10},
              {"category": "Food", "item": "Groceries", "region": "South", "amount": 10},
              {"category": "Travel", "item": "Metro", "region": "North", "amount": 12},
              {"category": "Travel", "item": "Taxi", "region": "South", "amount": 0}]
rr = post("/api/render", {"data": json.dumps(chart_data)})
check("png: render ok", rr.get("ok"), rr)
p = post("/api/export", {"format": "png"})
check("png: export ok", p.get("ok"), p)


def png_pixels(path):
    data = open(path, "rb").read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos, w, h, idat = 8, 0, 0, b""
    while pos < len(data):
        ln = struct.unpack(">I", data[pos:pos + 4])[0]
        typ = data[pos + 4:pos + 8]
        if typ == b"IHDR":
            w, h, bd, ct = struct.unpack(">IIBB", data[pos + 8:pos + 18])
        elif typ == b"IDAT":
            idat += data[pos + 8:pos + 8 + ln]
        pos += 12 + ln
    bpp = 3 if ct == 2 else 4
    raw = zlib.decompress(idat)
    stride = w * bpp
    out, prev = bytearray(), bytearray(stride)
    p = 0
    for _ in range(h):
        f = raw[p]
        p += 1
        line = bytearray(raw[p:p + stride])
        p += stride
        if f == 1:
            for i in range(bpp, stride):
                line[i] = (line[i] + line[i - bpp]) & 255
        elif f == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 255
        elif f == 3:
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                line[i] = (line[i] + (a + prev[i]) // 2) & 255
        elif f == 4:
            for i in range(stride):
                a = line[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 255
        out += line
        prev = line
    return w, h, bpp, out


W, H, BPP, PX = png_pixels(os.path.join(OUT_DIR, "export_png_1.png"))
SCALE = 96.0 / 72.0
# Chart "By region" box: (40, 40+155, 165, 145)pt. title_h=14pt, legend 2x12pt.
top_pt, bot_pt = 195.0, 340.0
plot_y_pt = 195.0 + 14.0
slot = (165.0 - 34.0) / 2.0  # left axis width 34, 2 categories
blue = (52, 152, 219)


def px(x, y):
    o = (y * W + x) * BPP
    return PX[o], PX[o + 1], PX[o + 2]


# Travel (2nd category) North (series 0) bar: right half of the plot.
top_px, bot_px = int(top_pt * SCALE), int(bot_pt * SCALE)
x0, x1 = int((40 + 34 + slot) * SCALE), int((40 + 165) * SCALE)
best = None
for y in range(top_px, bot_px):
    for x in range(x0, x1):
        if px(x, y) == blue:
            best = y
            break
    if best is not None:
        break
check("png: blue bar pixels found", best is not None, "none in Travel slot")
if best is not None:
    plot_y_px = plot_y_pt * SCALE
    check("png: Travel North bar is full height (per-value max)",
          best <= plot_y_px + 3.0 * SCALE,
          "top=%dpx plot_y=%dpx (old sum scaling puts it ~%d)" %
          (best, int(plot_y_px), int(plot_y_px + (1 - 12 / 20.0) * 126)))

print("\n%d passed, %d failed" % (len(passed), len(failed)))
sys.exit(1 if failed else 0)
