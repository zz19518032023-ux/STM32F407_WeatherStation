# -*- coding: utf-8 -*-
"""重新生成"糊成一团"的几个旧字模（雾 / 霾 / 雷 / 阴）。

这三四个字笔画数在 16x16 里本来就超载，原来统一用阈值 80 生成，
2px 笔画互相粘死，远看是一块白色方块。这里单独提高阈值，
让字内的留白透出来 —— 代价是笔画略细，但能认出来更重要。

只按"字符"定位，不动索引顺序，所以其他代码不用改。
"""
from PIL import Image, ImageDraw, ImageFont
import os
import re

# 仓库根目录（本脚本位于 <repo>/mdk/tools/）
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

SS = 4
font = ImageFont.truetype(r"C:/Windows/Fonts/NotoSansSC-VF.ttf", 15 * SS)
font.set_variation_by_name("Bold")

# 字符 -> 阈值
TARGETS = {"雾": 130, "霾": 135, "雷": 128, "阴": 118}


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


src = open(ROOT + "/ui/chinese_font.c", encoding="utf-8").read()

for ch, th in TARGETS.items():
    rows = render(ch, th)
    vals = ["0x%02X, 0x%02X" % (a, b) for a, b in rows]

    new_block = ("    /* %s */\n    {\n        %s,\n        %s\n    }"
                 % (ch, ", ".join(vals[:8]), ", ".join(vals[8:])))

    pat = re.compile(r"    /\*\s*%s\s*\*/\s*\{[^}]*\}" % re.escape(ch))
    m = pat.search(src)
    assert m, ch
    src = src[:m.start()] + new_block + src[m.end():]

    print("/* %s */ 阈值 %d, 像素 %d" % (ch, th,
          sum(bin(a).count("1") + bin(b).count("1") for a, b in rows)))
    for y in range(16):
        print("".join("#" if rows[y][0] & (0x80 >> x) else "." for x in range(8)) + "  "
              + "".join("#" if rows[y][1] & (0x80 >> x) else "." for x in range(8)))

open(ROOT + "/ui/chinese_font.c", "w", encoding="utf-8").write(src)
print("done")
