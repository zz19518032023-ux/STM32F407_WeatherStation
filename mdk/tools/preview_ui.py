# -*- coding: utf-8 -*-
"""把屏幕上的画面在 PC 上按像素还原出来，用来核对排版。

思路：不启动硬件，而是把 Keil 工程里真正用的三套点阵
（8x16 ASCII、16x16 汉字、15x28 大号数字）解析出来，
再用和 C 代码一致的坐标/颜色重画一遍。这样改完布局可以先看一眼，
不用每次都烧板子、拍照、再改。

输出：mdk/preview/*.png（放大 4 倍，方便看细节）
"""
from PIL import Image, ImageDraw
import re
import os

W, H, Z = 128, 160, 4

# ---------------- 色板（与 ui/ui_theme.h 一致） ----------------
BLACK = (0, 0, 0)
BG = (8, 12, 24)              # 0x0863  比纯黑多一点层次
PANEL = (24, 36, 65)          # 0x1928
PANEL_HI = (41, 60, 90)       # 0x29EB
LINE = (57, 80, 115)          # 0x3A8E
TEXT = (255, 255, 255)
DIM = (197, 210, 230)         # 0xC69C
MUTED = (131, 145, 172)       # 0x8495
CYAN = (0, 208, 234)          # 0x069D
AMBER = (255, 176, 32)        # 0xFD84
GREEN = (34, 224, 122)        # 0x270F
BLUE = (108, 140, 255)        # 0x6C9F
RED = (255, 82, 82)           # 0xFA8A
CLOUD = (198, 198, 198)
SUN = (255, 204, 0)

# 仓库根目录（本脚本位于 <repo>/mdk/tools/）
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# ---------------- 解析点阵 ----------------
def load_ascii():
    src = open(os.path.join(ROOT, "ui/font.c"), encoding="utf-8", errors="ignore").read()
    i = src.find("ascii_8x16")
    body = src[src.find("{", i):]
    glyphs = []
    for m in re.finditer(r"\{([^{}]*)\}", body):
        nums = re.findall(r"0x([0-9A-Fa-f]{2})", m.group(1))
        if len(nums) == 16:
            glyphs.append([int(n, 16) for n in nums])
    return glyphs[:95]


def load_chinese():
    src = open(os.path.join(ROOT, "ui/chinese_font.c"), encoding="utf-8").read()
    out = []
    for m in re.finditer(r"/\*\s*(\S+?)\s*\*/\s*\{([^}]*)\}", src, re.S):
        nums = re.findall(r"0x([0-9A-Fa-f]{2})", m.group(2))
        if len(nums) == 32:
            out.append([int(n, 16) for n in nums])
    return out


def load_bignum():
    src = open(os.path.join(ROOT, "ui/bignum.c"), encoding="utf-8").read()
    body = src[src.find("s_bignum"):]
    glyphs = []
    for m in re.finditer(r"\{\s*((?:0x[0-9A-Fa-f]{2},\s*){55}0x[0-9A-Fa-f]{2})\s*\}", body):
        glyphs.append([int(n, 16) for n in re.findall(r"0x([0-9A-Fa-f]{2})", m.group(1))])
    return glyphs


ASCII = load_ascii()
CN = load_chinese()
BIG = load_bignum()

CH = "天气温度湿时间日期星晴多云下雨网络已连接未阴雪有雾霾雷钟环境设置室内外翻页长按" \
     "一二三四五六更新象站启动中校舒适干燥潮闷热低"
IDX = {c: i for i, c in enumerate(CH)}


def g(ch):
    return IDX[ch]


# ---------------- 画布 ----------------
class Canvas:
    def __init__(self):
        self.img = Image.new("RGB", (W, H), BG)
        self.d = ImageDraw.Draw(self.img)

    def px(self, x, y, c):
        if 0 <= x < W and 0 <= y < H:
            self.img.putpixel((int(x), int(y)), c)

    def hline(self, x1, x2, y, c):
        if y < 0 or y >= H:
            return
        x1, x2 = (x1, x2) if x1 <= x2 else (x2, x1)
        x1 = max(0, x1)
        x2 = min(W - 1, x2)
        for x in range(int(x1), int(x2) + 1):
            self.px(x, y, c)

    def rect(self, x0, y0, x1, y1, c):
        self.d.rectangle([x0, y0, x1, y1], fill=c)

    def line(self, x1, y1, x2, y2, c):
        # 与 C 里的 Bresenham 等价
        x1, y1, x2, y2 = int(x1), int(y1), int(x2), int(y2)
        dx, dy = abs(x2 - x1), abs(y2 - y1)
        sx = 1 if x1 < x2 else -1
        sy = 1 if y1 < y2 else -1
        err = dx - dy
        while True:
            self.px(x1, y1, c)
            if x1 == x2 and y1 == y2:
                break
            e2 = 2 * err
            if e2 > -dy:
                err -= dy
                x1 += sx
            if e2 < dx:
                err += dx
                y1 += sy

    def circle(self, cx, cy, r, c, filled):
        a, b, d = 0, r, 1 - r
        while a <= b:
            if filled:
                self.hline(cx - a, cx + a, cy - b, c)
                self.hline(cx - a, cx + a, cy + b, c)
                self.hline(cx - b, cx + b, cy - a, c)
                self.hline(cx - b, cx + b, cy + a, c)
            else:
                for xx, yy in ((a, b), (-a, b), (a, -b), (-a, -b),
                               (b, a), (-b, a), (b, -a), (-b, -a)):
                    self.px(cx + xx, cy + yy, c)
            a += 1
            if d < 0:
                d += 2 * a + 1
            else:
                b -= 1
                d += 2 * (a - b) + 1

    def char8(self, x, y, ch, fg, bg):
        o = ord(ch)
        if o < 32 or o > 126 or x > W - 8 or y > H - 16:
            return
        rows = ASCII[o - 32]
        for yy in range(16):
            for xx in range(8):
                on = rows[yy] & (0x80 >> xx)
                self.px(x + xx, y + yy, fg if on else bg)

    def text(self, x, y, s, fg, bg):
        for i, ch in enumerate(s):
            self.char8(x + i * 8, y, ch, fg, bg)

    def text_center(self, y, s, fg, bg):
        self.text((W - len(s) * 8) // 2, y, s, fg, bg)

    def cn(self, x, y, chars, fg, bg):
        for i, ch in enumerate(chars):
            rows = CN[IDX[ch]]
            for yy in range(16):
                b0, b1 = rows[yy * 2], rows[yy * 2 + 1]
                for xx in range(8):
                    on = b0 & (0x80 >> xx)
                    self.px(x + i * 16 + xx, y + yy, fg if on else bg)
                    on = b1 & (0x80 >> xx)
                    self.px(x + i * 16 + 8 + xx, y + yy, fg if on else bg)

    def cn_center(self, y, chars, fg, bg):
        self.cn((W - len(chars) * 16) // 2, y, chars, fg, bg)

    def bignum(self, x, y, s, fg, bg):
        for i, ch in enumerate(s):
            bx = x + i * 15
            if ch.isdigit():
                rows = BIG[int(ch)]
                for yy in range(28):
                    hi, lo = rows[yy * 2], rows[yy * 2 + 1]
                    for xx in range(8):
                        self.px(bx + xx, y + yy, fg if hi & (0x80 >> xx) else bg)
                    for xx in range(7):
                        self.px(bx + 8 + xx, y + yy, fg if lo & (0x80 >> xx) else bg)
            else:
                self.rect(bx, y, bx + 14, y + 27, bg)
                if ch == ":":
                    self.rect(bx + 5, y + 8, bx + 8, y + 11, fg)
                    self.rect(bx + 5, y + 17, bx + 8, y + 20, fg)
                elif ch == ".":
                    self.rect(bx + 6, y + 21, bx + 9, y + 24, fg)
                elif ch == "-":
                    self.rect(bx + 4, y + 14, bx + 10, y + 16, fg)


def header(cv, title, index, accent):
    cv.rect(0, 3, 2, 14, accent)
    cv.cn(7, 1, title, TEXT, BG)
    x = W - 3 - (4 * 4 + 3 * 5)
    for i in range(4):
        cv.rect(x, 7, x + 3, 10, accent if i == index else LINE)
        x += 9
    cv.line(0, 17, 127, 17, LINE)


def footer(cv):
    cv.line(0, 141, 127, 141, LINE)
    cv.cn(20, 144, "长按", DIM, BG)
    cv.text(56, 144, "K3", CYAN, BG)
    cv.cn(76, 144, "设置", DIM, BG)


# ---------------- 各页面 ----------------
def page_clock():
    cv = Canvas()
    header(cv, "时钟", 0, CYAN)

    cv.bignum(4, 20, "23", TEXT, BG)
    cv.bignum(34, 20, ":", TEXT, BG)
    cv.bignum(49, 20, "00", TEXT, BG)
    cv.bignum(79, 20, ":", TEXT, BG)
    cv.bignum(94, 20, "19", CYAN, BG)

    cv.text_center(52, "2026-11-26", TEXT, BG)
    cv.cn_center(70, "星期四", AMBER, BG)

    cv.line(0, 88, 127, 88, LINE)

    cv.rect(2, 92, 125, 136, PANEL)
    cv.rect(2, 92, 3, 136, CYAN)
    cv.cn(8, 96, "室内", DIM, PANEL)
    cv.text(46, 96, "23.7C", AMBER, PANEL)
    cv.text(98, 96, "28%", CYAN, PANEL)
    cv.cn(8, 116, "室外", DIM, PANEL)
    cv.text(46, 116, "3C", CYAN, PANEL)
    cv.cn(72, 116, "雾霾", TEXT, PANEL)

    footer(cv)
    return cv


def icon(cv, x, y, cat):
    cx, cy = x + 22, y + 22

    def cloud(ccx, ccy, color):
        cv.circle(ccx - 8, ccy + 2, 6, color, 1)
        cv.circle(ccx, ccy - 2, 8, color, 1)
        cv.circle(ccx + 9, ccy + 3, 5, color, 1)
        cv.rect(ccx - 13, ccy + 2, ccx + 13, ccy + 7, color)

    if cat == "sunny":
        cv.circle(cx, cy, 9, SUN, 1)
        for a, b, c, d in ((12, 0, 18, 0), (-12, 0, -18, 0), (0, 12, 0, 18), (0, -12, 0, -18),
                           (9, 9, 14, 14), (-9, 9, -14, 14), (9, -9, 14, -14), (-9, -9, -14, -14)):
            cv.line(cx + a, cy + b, cx + c, cy + d, SUN)
    elif cat == "cloudy":
        cv.circle(x + 14, y + 15, 8, SUN, 1)
        for a, b, c, d in ((12, 0, 18, 0), (-12, 0, -18, 0), (0, 12, 0, 18), (0, -12, 0, -18),
                           (9, 9, 14, 14), (-9, 9, -14, 14), (9, -9, 14, -14), (-9, -9, -14, -14)):
            cv.line(x + 14 + a, y + 15 + b, x + 14 + c, y + 15 + d, SUN)
        cloud(x + 21, y + 24, CLOUD)
    elif cat == "haze":
        cv.circle(cx, y + 16, 9, (196, 196, 192), 1)
        cv.rect(x + 3, y + 22, x + 40, y + 23, (156, 156, 156))
        cv.rect(x + 7, y + 28, x + 36, y + 29, (123, 123, 123))
        cv.rect(x + 3, y + 34, x + 40, y + 35, (156, 156, 156))
    elif cat == "rainy":
        cloud(x + 22, y + 16, CLOUD)
        for i in range(3):
            dx = cx - 9 + i * 9
            cv.line(dx, y + 28, dx - 2, y + 34, CYAN)
            cv.line(dx + 1, y + 28, dx - 1, y + 34, CYAN)
    elif cat == "fog":
        cv.rect(x + 5, y + 14, x + 38, y + 16, CLOUD)
        cv.rect(x + 10, y + 21, x + 34, y + 23, (123, 123, 123))
        cv.rect(x + 5, y + 28, x + 38, y + 30, CLOUD)
        cv.rect(x + 12, y + 35, x + 30, y + 37, (123, 123, 123))


def page_weather():
    cv = Canvas()
    header(cv, "天气", 1, AMBER)

    icon(cv, 6, 20, "haze")
    cv.cn(56, 24, "室外", DIM, BG)
    cv.cn(92, 24, "雾霾", AMBER, BG)
    cv.bignum(56, 40, "3", TEXT, BG)
    cv.char8(56 + 15 + 2, 52, "C", DIM, BG)

    cv.line(0, 74, 127, 74, LINE)

    def row(y, label, value, color):
        cv.cn(2, y, label, DIM, BG)
        cv.char8(68, y, ":", MUTED, BG)
        cv.text(78, y, value, color, BG)

    row(78, "室外湿度", "40%", CYAN)
    row(98, "室内温度", "23.7C", AMBER)
    row(118, "更新时间", "12:30", DIM)

    footer(cv)
    return cv


def page_env():
    cv = Canvas()
    header(cv, "环境", 2, GREEN)

    cv.cn(4, 18, "室内", DIM, BG)
    cv.cn(76, 18, "已连接", GREEN, BG)

    cv.bignum(6, 34, "23.7", TEXT, BG)
    cv.char8(6 + 4 * 15 + 2, 46, "C", DIM, BG)

    cv.line(0, 66, 127, 66, LINE)

    cv.cn(4, 70, "湿度", DIM, BG)
    cv.char8(36, 70, ":", MUTED, BG)
    cv.text(44, 70, "28%", CYAN, BG)

    # 湿度条
    cv.rect(4, 90, 123, 99, LINE)
    cv.rect(5, 91, 122, 98, PANEL)
    fillw = int(117 * 280 / 1000)
    if fillw:
        cv.rect(5, 91, 5 + fillw, 98, CYAN)

    cv.cn(4, 104, "舒适度", DIM, BG)
    cv.char8(54, 104, ":", MUTED, BG)
    cv.cn(62, 104, "舒适", GREEN, BG)

    cv.cn(4, 124, "室外", DIM, BG)
    cv.char8(36, 124, ":", MUTED, BG)
    cv.text(44, 124, "3C", CYAN, BG)
    # 向下箭头
    cv.rect(72, 129, 72, 129, CYAN)
    cv.rect(71, 130, 73, 130, CYAN)
    cv.rect(70, 131, 74, 131, CYAN)
    cv.rect(71, 132, 73, 134, CYAN)

    footer(cv)
    return cv


def page_net():
    cv = Canvas()
    header(cv, "网络", 3, BLUE)

    def row(y, dotc, label, value, color):
        cv.rect(6, y + 7, 8, y + 9, dotc)
        cv.text(14, y, label, DIM, BG)
        cv.text(56, y, value, color, BG)

    cv.rect(6, 27, 8, 29, GREEN)
    cv.text(14, 20, "WiFi", DIM, BG)
    cv.cn(56, 20, "已连接", GREEN, BG)

    cv.text(6, 39, "192.168.1.100", CYAN, BG)

    row(58, GREEN, "NTP", "OK", GREEN)
    row(77, GREEN, "API", "OK", GREEN)
    row(96, GREEN, "CNT", "12 / 0", TEXT)
    row(115, BLUE, "UP", "0:12:35", TEXT)

    footer(cv)
    return cv


def page_settings():
    cv = Canvas()
    cv.rect(0, 3, 2, 14, CYAN)
    cv.cn(7, 1, "设置", TEXT, BG)
    cv.text(104, 1, "SET", CYAN, BG)
    cv.line(0, 17, 127, 17, LINE)

    items = [("HOUR", "23"), ("MIN", "00"), ("YEAR", "2026"),
             ("MONTH", "11"), ("DAY", "26"), ("EXIT", "OK")]

    for i, (lab, val) in enumerate(items):
        y = 21 + i * 19
        if i == 0:
            cv.rect(2, y, 125, y + 18, PANEL_HI)
            cv.rect(0, y, 1, y + 18, CYAN)
            fg, vg = TEXT, AMBER
        else:
            bg = PANEL if i % 2 else BG
            cv.rect(2, y, 125, y + 18, bg)
            fg, vg = DIM, TEXT
        bg = PANEL_HI if i == 0 else (PANEL if i % 2 else BG)
        cv.text(10, y + 1, lab, fg, bg)
        cv.text(78, y + 1, val, vg, bg)

    cv.line(0, 141, 127, 141, LINE)
    cv.text(4, 144, "K1/K2", DIM, BG)
    cv.text(48, 144, "SEL", MUTED, BG)
    cv.text(80, 144, "K3", CYAN, BG)
    cv.text(100, 144, "OK", MUTED, BG)
    return cv


def page_splash(step=0, status="启动中"):
    cv = Canvas()
    icon(cv, 42, 22, "cloudy")
    cv.cn(24, 76, "环境气象站", TEXT, BG)
    cv.rect(54, 98, 73, 99, CYAN)
    cv.cn_center(112, status, CYAN if step == 0 else AMBER, BG)
    cv.text_center(136, "STM32F407 v1.0", MUTED, BG)
    return cv


def main():
    out = os.path.join(ROOT, "mdk/preview")
    os.makedirs(out, exist_ok=True)

    pages = {
        "0_splash": page_splash(),
        "1_clock": page_clock(),
        "2_weather": page_weather(),
        "3_env": page_env(),
        "4_net": page_net(),
        "5_settings": page_settings(),
    }

    for name, cv in pages.items():
        img = cv.img.resize((W * Z, H * Z), Image.NEAREST)
        # 加一圈边框，方便看清屏幕边界
        frame = Image.new("RGB", (W * Z + 2, H * Z + 2), (60, 60, 60))
        frame.paste(img, (1, 1))
        frame.save(os.path.join(out, name + ".png"))
        print("saved", name)


if __name__ == "__main__":
    main()
