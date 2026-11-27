# -*- coding: utf-8 -*-
"""生成大号数字点阵（15x28），用于时钟 / 温度主视觉。

为什么不用 8x16 点阵整体放大 2 倍：
    放大后每个像素变成 2x2 方块，笔画粗细不均匀、边缘全是台阶，
    24px 以上的字号里非常明显。这里直接渲染 Bahnschrift（DIN 风格）
    的真实字形，笔画 4px 均匀，视觉上更接近成品仪表。

输出：mdk/bignum_data.txt，内容即 ui/bignum.c 里的 s_bignum[10][56]
      每行 15 像素 = 2 字节（高位在前），共 28 行 = 56 字节/字。
"""
from PIL import Image, ImageDraw, ImageFont
import os

# 仓库根目录（本脚本位于 <repo>/mdk/tools/）
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

W, H = 15, 28          # 单个数字的点阵尺寸
SS = 8                 # 超采样倍数
TARGET_H = 24          # 墨迹高度（留上下留白）
THRESHOLD = 110
CHARS = "0123456789"

FONT = r"C:/Windows/Fonts/bahnschrift.ttf"
if not os.path.exists(FONT):
    FONT = r"C:/Windows/Fonts/arialbd.ttf"


def load(size):
    f = ImageFont.truetype(FONT, size)
    try:
        f.set_variation_by_name("Bold")
    except Exception:
        pass
    return f


# 标定字号：让 '0' 的墨迹高度达到 TARGET_H
size = 24
for _ in range(40):
    f = load(size * SS)
    bb = f.getbbox("0")
    if (bb[3] - bb[1]) / SS >= TARGET_H:
        break
    size += 1

print("font = %s  size = %d" % (os.path.basename(FONT), size))


def render(ch):
    canvas = Image.new("L", (W * SS, H * SS), 0)
    ImageDraw.Draw(canvas).text((W * SS // 2, H * SS // 2), ch,
                                font=f, fill=255, anchor="mm")
    canvas = canvas.resize((W, H), Image.LANCZOS)

    on = [[canvas.getpixel((x, y)) >= THRESHOLD for x in range(W)] for y in range(H)]

    # 垂直居中：按墨迹上下边界整体平移，保证 0-9 基线一致
    rows_on = [y for y in range(H) if any(on[y])]
    if rows_on:
        top, bot = rows_on[0], rows_on[-1]
        shift = (H - (bot - top + 1)) // 2 - top
        if shift:
            moved = [[False] * W for _ in range(H)]
            for y in range(H):
                ny = y + shift
                if 0 <= ny < H:
                    moved[ny] = on[y]
            on = moved

    # 水平居中
    cols_on = [x for x in range(W) if any(on[y][x] for y in range(H))]
    if cols_on:
        l, r = cols_on[0], cols_on[-1]
        sx = (W - (r - l + 1)) // 2 - l
        if sx:
            moved = [[False] * W for _ in range(H)]
            for y in range(H):
                for x in range(W):
                    nx = x + sx
                    if 0 <= nx < W:
                        moved[y][nx] = on[y][x]
            on = moved

    return on


def to_bytes(on):
    vals = []
    for y in range(H):
        hi = lo = 0
        for x in range(W):
            if on[y][x]:
                if x < 8:
                    hi |= 0x80 >> x
                else:
                    lo |= 0x80 >> (x - 8)
        vals.append((hi, lo))
    return vals


blocks = []
for ch in CHARS:
    on = render(ch)
    vals = to_bytes(on)
    print("/* %s */" % ch)
    for y in range(H):
        print("".join("#" if on[y][x] else "." for x in range(W)))
    lines = ["0x%02X, 0x%02X" % (a, b) for a, b in vals]
    blocks.append("    /* '%s' */\n    {\n        %s\n    }"
                  % (ch, ",\n        ".join(", ".join(lines[i:i + 4])
                                            for i in range(0, H, 4))))

out = ("/* 自动生成，勿手改：mdk/tools/gen_bignum.py\n"
       " * Bahnschrift Bold / %dx%d / 每行 2 字节\n */\n"
       "static const uint8_t s_bignum[10][%d] =\n{\n%s\n};\n"
       % (W, H, H * 2, ",\n".join(blocks)))

open(os.path.join(ROOT, "mdk", "bignum_data.txt"),
     "w", encoding="utf-8").write(out)
print("bytes/glyph = %d, total = %d" % (H * 2, H * 2 * 10))
