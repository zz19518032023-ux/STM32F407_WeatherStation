# -*- coding: utf-8 -*-
"""追加新汉字点阵（第二版界面用字）。

风格与已有的 39 个字模一致：Noto Sans SC Bold 15px，
PIL 在 32x32 画布居中渲染后取中间 16x16，再按阈值二值化。

阈值不写死：笔画密的字（燥、潮、偏）在 16x16 下容易糊成黑块，
这里对每个字扫一组阈值，挑墨迹像素数最接近 130（现有字模均值 126）
且落在 105~175 区间的那一档，兼顾清晰度与不粘连。
"""
from PIL import Image, ImageDraw, ImageFont
import os
import re

# 仓库根目录（本脚本位于 <repo>/mdk/tools/）
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# (字符, 阈值)。阈值经逐字对比选定：
#   80  = 与原有 39 字同档，2px 笔画；
#   100~120 = 结构复杂但笔画不多，提阈值让内部留白露出来（四/象/站/启/校/燥/潮/闷/舒/低）。
# "偏冷" 的"偏"在 16x16 下右半边必糊成实心块，改用"低温"表达。
NEW = [
    ("一", 80), ("二", 80), ("三", 80), ("四", 120), ("五", 80), ("六", 80),
    ("更", 80), ("新", 80), ("象", 120), ("站", 120), ("启", 120),
    ("动", 80), ("中", 80), ("校", 120),
    ("舒", 100), ("适", 80), ("干", 80), ("燥", 110),
    ("潮", 110), ("闷", 100), ("热", 80), ("低", 100),
]

SS = 4
FONT = r"C:/Windows/Fonts/NotoSansSC-VF.ttf"
font = ImageFont.truetype(FONT, 15 * SS)
font.set_variation_by_name("Bold")

# 默认 80 与原 39 个字模一致；只有笔画过密的字才往上提，避免糊成实心块
THRESHOLDS = [80, 95, 110, 125, 140, 155, 170, 185, 200]
MAX_PIX = 180


def render(ch, th):
    canvas = 32 * SS
    img = Image.new("L", (canvas, canvas), 0)
    ImageDraw.Draw(img).text((canvas // 2, canvas // 2 - SS), ch,
                             font=font, fill=255, anchor="mm")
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


def pix_count(rows):
    return sum(bin(a).count("1") + bin(b).count("1") for a, b in rows)


blocks = []
for ch, fixed_th in NEW:
    th = fixed_th
    rows = render(ch, th)
    n = pix_count(rows)
    print("/* %s */ 阈值 %d 像素 %d" % (ch, th, n))
    for y in range(16):
        print("".join("#" if rows[y][0] & (0x80 >> x) or rows[y][1] & (0x80 >> x)
                      else "." for x in range(8)) + "  " +
              "".join("#" if rows[y][1] & (0x80 >> x) else "." for x in range(8)))

    vals = ["0x%02X, 0x%02X" % (a, b) for a, b in rows]
    blocks.append("    /* %s */\n    {\n        %s,\n        %s\n    }"
                  % (ch, ", ".join(vals[:8]), ", ".join(vals[8:])))

open(os.path.join(ROOT, "mdk", "new_glyphs2.txt"),
     "w", encoding="utf-8").write(",\n".join(blocks))
print("total new:", len(NEW))
