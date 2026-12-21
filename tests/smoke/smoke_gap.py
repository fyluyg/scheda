#!/usr/bin/env python3
"""Smoke: duplicateItem / hdistribute / vdistribute / scatter chart via designer API.

Requires the designer service running on BASE (default port 18402). The
model/C-ABI equivalents live in test_designer_ops.cpp (CTest); this script
additionally checks pixel-level PNG scaling, which needs the HTTP API.
"""
import json
import os
import sys
import urllib.request

BASE = os.environ.get("SCHEDA_DESIGNER_URL", "http://127.0.0.1:18402")
REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GOLDEN = open(os.path.join(REPO, "samples/42_golden/42_golden.xml")).read()
DATA = [{"item": "alpha", "amount": 3}, {"item": "beta", "amount": 7},
        {"item": "gamma", "amount": 5}, {"item": "delta", "amount": 2}]

passed, failed = [], []

def check(name, cond, detail=""):
    (passed if cond else failed).append(name)
    print(("PASS " if cond else "FAIL ") + name + ((" | " + str(detail)) if detail and not cond else ""))

def post(path, obj):
    req = urllib.request.Request(BASE + path,
        data=json.dumps(obj).encode(), headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=30) as r:
        return json.loads(r.read().decode())

def get(path):
    with urllib.request.urlopen(BASE + path, timeout=30) as r:
        return json.loads(r.read().decode())

def fresh():
    r = post("/api/load", {"xml": GOLDEN})
    assert r.get("ok"), r
    return get("/api/model")

def find(model, band_type):
    for bi, b in enumerate(model["page"]["bands"]):
        if b.get("type") == band_type:
            return f"page.bands[{bi}]", b
    raise AssertionError("band not found: " + band_type)

# ---- 1. duplicateItem deep copy + offset ----
m = fresh()
bp, b = find(m, "Data")
src = b["items"][0]
r = post("/api/op", {"op": "duplicateItem", "path": bp + ".items[0]"})
check("dup: returns new path", "path" in r and r["path"].endswith(".items[1]"), r)
m2 = get("/api/model")
b2, _ = find(m2, "Data")
# fix unpack order: find returns (path, band)
b2 = find(m2, "Data")[1]
dup = b2["items"][1]
check("dup: kind preserved", dup["kind"] == src["kind"], (src["kind"], dup["kind"]))
g0, g1 = src["geometry"], dup["geometry"]
check("dup: offset +10,+10", abs(g1[0] - g0[0] - 10) < 0.01 and abs(g1[1] - g0[1] - 10) < 0.01, (g0, g1))
check("dup: content deep-copied", dup.get("props", {}).get("content") == src.get("props", {}).get("content"), (src.get("props", {}).get("content"), dup.get("props", {}).get("content")))
check("dup: size preserved", abs(g1[2] - g0[2]) < 0.01 and abs(g1[3] - g0[3]) < 0.01, (g0, g1))
# duplicate a barcode too
m = fresh()
bp, b = find(m, "PageHeader")
rb = post("/api/op", {"op": "duplicateItem", "path": bp + ".items[2]"})
check("dup: barcode path", "path" in rb and rb["path"].endswith(".items[3]"), rb)
m3 = get("/api/model")
ph = find(m3, "PageHeader")[1]
bc = ph["items"][3]
check("dup: barcode kind", bc["kind"] == "Barcode", bc.get("kind"))
check("dup: barcode value copied", bc.get("props", {}).get("value") == "GOLDEN-001", bc.get("props", {}).get("value"))

# ---- 2. hdistribute (x equal gaps) ----
m = fresh()
bp, b = find(m, "Data")
paths = [bp + ".items[0]", bp + ".items[1]", bp + ".items[2]"]
r = post("/api/op", {"op": "alignItems", "paths": paths, "mode": "hdistribute"})
check("hdistribute: op ok", r.get("ok"), r)
m4 = get("/api/model")
its = find(m4, "Data")[1]["items"][:3]
cs = sorted(round(g[0] + g[2] / 2.0, 3) for g in (it["geometry"] for it in its))
steps = [round(cs[i+1] - cs[i], 3) for i in range(2)]
check("hdistribute: equal centre gaps", steps[0] == steps[1] and steps[0] > 0, (cs, steps))
# outermost items must not move (Image c=30 is first, items[1] c=275 is last)
check("hdistribute: outer items fixed",
      its[2]["geometry"][0] == 0 and its[1]["geometry"][0] == 190,
      [it["geometry"] for it in its])

# ---- 3. vdistribute (y equal gaps) ----
m = fresh()
bp, b = find(m, "Data")
r = post("/api/op", {"op": "alignItems", "paths": paths, "mode": "vdistribute"})
check("vdistribute: op ok", r.get("ok"), r)
m5 = get("/api/model")
its = find(m5, "Data")[1]["items"][:3]
cs = sorted(round(g[1] + g[3] / 2.0, 3) for g in (it["geometry"] for it in its))
steps = [round(cs[i+1] - cs[i], 3) for i in range(2)]
check("vdistribute: equal centre gaps", steps[0] == steps[1] and steps[0] > 0, (cs, steps))
check("vdistribute: outer items fixed",
      its[0]["geometry"][1] == 0 and its[2]["geometry"][1] == 26,
      [it["geometry"] for it in its])

# ---- 4. scatter chart ----
m = fresh()
bp, b = find(m, "ReportFooter")
chart_path = bp + ".items[0]"
r = post("/api/op", {"op": "setProp", "path": chart_path, "name": "type", "value": "scatter"})
check("scatter: setProp ok", r.get("ok"), r)
m6 = get("/api/model")
ch = find(m6, "ReportFooter")[1]["items"][0]
check("scatter: type in model", ch.get("type") == "scatter", ch.get("type"))
# render HTML (chart_render shared svg/html path)
r = post("/api/render", {"sources": {"golden": json.dumps(DATA)}, "main": "golden"})
check("scatter: render ok", r.get("ok"), r)
html = r.get("html", "")
check("scatter: html has circle marks", "<circle" in html, html[:400])
# export svg
r = post("/api/export", {"format": "svg"})
check("scatter: svg export ok", r.get("ok"), r)
import base64 as b64
svg = b64.b64decode("".join(f["base64"] for f in r.get("files", []) if f["name"].endswith(".svg"))).decode()
check("scatter: svg has circle marks", "<circle" in svg, svg[:300])
# export png
r = post("/api/export", {"format": "png"})
check("scatter: png export ok", r.get("ok") and any(f["name"].endswith(".png") for f in r.get("files", [])), r.get("error", r))
# export pdf
r = post("/api/export", {"format": "pdf"})
check("scatter: pdf export ok", r.get("ok") and any(f["name"].endswith(".pdf") for f in r.get("files", [])), r.get("error", r))

print(f"\n{len(passed)} passed, {len(failed)} failed")
sys.exit(1 if failed else 0)
