# -*- coding: utf-8 -*-
"""字形索引校验：把代码里的 { FONT_XX, FONT_YY } 还原成汉字，肉眼过一遍。

背景：点阵字库里同一个读音往往有多个候选（时钟的"钟"是 27，中间的"中"是 51），
写代码时按读音手选索引极容易串（开机画面"连接中"就曾经显示成"连接钟"）。
这个脚本不依赖硬件，直接把 ui/chinese_font.h 的宏、chinese_font.c 的顺序、
以及各页面里的索引数组三者对上，把还原结果和代码注释并排打出来。

用法：
    python mdk/tools/check_glyphs.py            # 只列出来看
    python mdk/tools/check_glyphs.py --check    # 注释和还原结果不一致时返回非零

约定：注释写成 /* 连接中 */ 这种 2~6 个汉字的，会被当作"期望值"参与比对。
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FONT_H = os.path.join(ROOT, "ui/chinese_font.h")
FONT_C = os.path.join(ROOT, "ui/chinese_font.c")

SKIP_DIRS = {"mdk", "firmware", "Objects", "Listings", "preview"}


def load_index():
    """FONT_XXX -> 序号"""
    src = open(FONT_H, encoding="utf-8").read()
    table = {}
    for m in re.finditer(r"#define\s+(FONT_\w+)\s+(\d+)", src):
        table[m.group(1)] = int(m.group(2))
    return table


def load_chars():
    """序号 -> 汉字（顺序即 chinese_font.c 里的 /* 字 */ 注释顺序）"""
    src = open(FONT_C, encoding="utf-8").read()
    return [m.group(1) for m in re.finditer(r"/\*\s*(\S+?)\s*\*/\s*\{", src)]


def iter_sources():
    for base, dirs, files in os.walk(ROOT):
        dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
        for name in files:
            if name.endswith(".c"):
                yield os.path.join(base, name)


ARRAY = re.compile(r"(\w+)\s*\[\s*\]\s*=\s*\{([^}]*)\}\s*;([^\n]*)", re.S)


def main():
    idx = load_index()
    chars = load_chars()
    strict = "--check" in sys.argv

    bad = 0
    for path in iter_sources():
        src = open(path, encoding="utf-8", errors="ignore").read()
        for m in ARRAY.finditer(src):
            name, body, tail = m.group(1), m.group(2), m.group(3)
            names = re.findall(r"FONT_\w+", body)
            if not names:
                continue

            out = []
            unknown = []
            for n in names:
                i = idx.get(n)
                if i is None or i >= len(chars):
                    unknown.append(n)
                    out.append("?")
                else:
                    out.append(chars[i])

            text = "".join(out)
            line = src[:m.start()].count("\n") + 1
            rel = os.path.relpath(path, ROOT).replace("\\", "/")

            cmt = re.search(r"/\*\s*([^*]{1,40}?)\s*\*/", tail)
            expect = cmt.group(1).replace(" ", "") if cmt else ""

            flag = ""
            if unknown:
                flag = "  <== 索引越界: " + ",".join(unknown)
                bad += 1
            elif expect and len(expect) <= 8 and all(c in chars for c in expect):
                if expect != text:
                    flag = "  <== 与注释不符（期望 %s）" % expect
                    bad += 1

            if flag:
                print("%s:%d  %-18s -> %s%s" % (rel, line, name, text, flag))

    # 顺带把标题/状态这类会直接上屏的组合都打出来，人工复读一遍
    print("\n===== 逐个还原（人工复读）=====")
    for path in iter_sources():
        if "/ui/" not in path.replace("\\", "/"):
            continue
        src = open(path, encoding="utf-8", errors="ignore").read()
        for m in ARRAY.finditer(src):
            names = re.findall(r"FONT_\w+", m.group(2))
            if not names:
                continue
            text = "".join(chars[idx[n]] if n in idx and idx[n] < len(chars) else "?"
                           for n in names)
            line = src[:m.start()].count("\n") + 1
            rel = os.path.relpath(path, ROOT).replace("\\", "/")
            print("%s:%d  %-16s %s" % (rel, line, m.group(1), text))

    if strict and bad:
        print("\n有 %d 处需要检查" % bad)
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())
