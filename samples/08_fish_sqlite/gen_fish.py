#!/usr/bin/env python3
#********************************************************************
# Copyright (C) 2026   scheda authors
# SPDX-License-Identifier: MIT
#
# gen_fish.py — fish.db packer for sample 08_fish_sqlite.
#
# The 10 source images live in raw/ (256x256, 8-bit RGB, non-interlaced
# PNG — the constraints the engine's PDF backend accepts, see
# README.md). This script packs them into fish.db as
# BLOB images plus name / description text. No network, no third-party
# dependencies (stdlib only); the raw images are generated once with
# the ImageGen tool and committed, so rebuilding fish.db is fully
# offline and deterministic.
#
# The engine's SQLite data source emits BLOB columns as base64 text
# (src/data/sqlite.cpp), so the template wraps the value in a
# data-URI prefix — no sibling JSON file is needed.
#
# Run from this directory:  python3 gen_fish.py
# Regenerates fish.db from raw/*.png.
#********************************************************************

import os
import sqlite3
import struct

# (raw filename, Chinese name, description). Order defines id.
FISH = [
    ("01_clownfish.png", "小丑鱼",
     "珊瑚礁里的明星，橙白条纹惹人爱"),
    ("02_lionfish.png", "狮子鱼",
     "华丽棘刺有毒，海洋里的刺玫瑰"),
    ("03_pufferfish.png", "河豚",
     "受惊时鼓成球，憨态可掬"),
    ("04_tuna.png", "金枪鱼",
     "海洋长跑健将，时速可达 70 公里"),
    ("05_butterflyfish.png", "蝴蝶鱼",
     "珊瑚间穿行的蝴蝶，体侧有眼斑"),
    ("06_angelfish.png", "神仙鱼",
     "高挑背鳍，热带鱼缸的常客"),
    ("07_koi.png", "锦鲤",
     "池塘里的吉祥物，寓意好运"),
    ("08_shark.png", "鲨鱼",
     "海洋顶级掠食者，嗅觉敏锐"),
    ("09_sunfish.png", "翻车鱼",
     "侧躺晒太阳的大海憨憨"),
    ("10_eel.png", "电鳗",
     "会放电的淡水鱼，电压可达 600 伏"),
]


def png_is_rgb8(blob):
    """IHDR sanity check: 8-bit RGB, non-interlaced (PDF backend limit)."""
    return (blob[:8] == b"\x89PNG\r\n\x1a\n" and len(blob) >= 29
            and struct.unpack(">IIBBBB", blob[16:28])[2:5] == (8, 2, 0))


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    os.chdir(here)
    raw_dir = os.path.join(here, "raw")

    rows = []
    for i, (fname, name, desc) in enumerate(FISH, start=1):
        with open(os.path.join(raw_dir, fname), "rb") as f:
            blob = f.read()
        if not png_is_rgb8(blob):
            raise SystemExit("%s: not an 8-bit RGB non-interlaced PNG" % fname)
        rows.append((i, name, desc, sqlite3.Binary(blob)))
        print("packed %s (%d bytes)" % (fname, len(blob)))

    db_path = os.path.join(here, "fish.db")
    if os.path.exists(db_path):
        os.remove(db_path)
    conn = sqlite3.connect(db_path)
    conn.execute("CREATE TABLE fish ("
                 "id INTEGER PRIMARY KEY, name TEXT, desc TEXT, image BLOB)")
    conn.executemany("INSERT INTO fish VALUES (?, ?, ?, ?)", rows)
    conn.commit()
    conn.close()
    print("wrote fish.db (%d rows)" % len(rows))


if __name__ == "__main__":
    main()
