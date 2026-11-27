# -*- coding: utf-8 -*-
"""生成新增 12 个汉字点阵，风格与已有 27 字一致（Noto Sans SC Bold 15px）。
复杂字（置）单独提高阈值，避免 16x16 下笔画粘连成实心块。"""
from PIL import Image, ImageDraw, ImageFont
import os

# 仓库根目录（本脚本位于 <repo>/mdk/tools/）
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# (字符, 阈值)
NEW = [
    ("钟", 80), ("环", 80), ("境", 80), ("设", 80),
    ("置", 170), ("室", 80), ("内", 80), ("外", 80),
    ("翻", 80), ("页", 80), ("长", 80), ("按", 80),
]
SS = 4
font = ImageFont.truetype(r"C:/Windows/Fonts/NotoSansSC-VF.ttf", 15 * SS)
font.set_variation_by_name("Bold")


def render(ch, th):
    canvas = 32 * SS
    img = Image.new("L", (canvas, canvas), 0)
    d = ImageDraw.Draw(img)
    d.text((canvas // 2, canvas // 2 - SS), ch, font=font, fill=255, anchor="mm")
    img = img.resize((32, 32), Image.LANCZOS)
    rows = []
    for y in range(8, 24):
        b0 = b1 = 0
        for x in range(8, 24):
            if img.getpixel((x, y)) >= th:
                if x - 8 < 8:
                    b0 |= 0x80 >> (x - 8)
                else:
                    b1 |= 0x80 >> (x - 16)
        rows.append((b0, b1))
    return rows


blocks = []
for ch, th in NEW:
    rows = render(ch, th)
    vals = ["0x%02X, 0x%02X" % (a, b) for a, b in rows]
    print("/* %s */ 像素数 %d" % (ch, sum(bin(a).count("1") + bin(b).count("1") for a, b in rows)))
    for i in range(0, 16, 2):
        print("    " + ", ".join(vals[i * 2:i * 2 + 8]))
    blocks.append("    /* %s */\n    {\n        %s,\n        %s\n    }"
                  % (ch, ", ".join(vals[:8]), ", ".join(vals[8:])))

open(os.path.join(ROOT, "mdk", "new_glyphs.txt"), "w", encoding="utf-8").write(",\n".join(blocks))
print("OK written")
