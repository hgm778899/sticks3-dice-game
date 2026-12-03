#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""字体/排版回归测试 (host 端, 烧录前跑)

校验:
  1. .ino 里所有字符串的字符都在字库中
  2. 每个字形的墨迹不超过其步进宽度（防止相邻文字重叠 = 文字错乱类 bug）
  3. 卡牌文本在 16px/200px 宽度内能 2 行放下
  4. 所有判决文案在 24px(≤196) 或回退 16px(≤232) 下放得下
  5. 生成排版预览图 tools/layout_preview.png 供人眼检查
"""
import re, os, sys
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
HDR = os.path.join(ROOT, "cn_font.h")
INO = os.path.join(ROOT, "StickS3_DiceGame.ino")

text = open(HDR, encoding="utf-8").read()

def parse_arr(name):
    m = re.search(r"%s\s*\[[^\]]*\]\s*=\s*\{(.*?)\};" % re.escape(name), text, re.S)
    if not m:
        raise SystemExit("array not found: " + name)
    return [int(x, 0) for x in re.findall(r"0x[0-9A-Fa-f]+|\d+", m.group(1))]

codes = parse_arr("CN_CODES")
N = len(codes)
w16 = parse_arr("CNW16")
w24 = parse_arr("CNW24")
b16 = parse_arr("CN16_BITS")
b24 = parse_arr("CN24_BITS")
assert len(w16) == N and len(w24) == N
assert len(b16) == N * 32 and len(b24) == N * 72

codemap = {cp: i for i, cp in enumerate(codes)}

def glyph(idx, big):
    h, bpr = (24, 3) if big else (16, 2)
    data = b24 if big else b16
    off = idx * h * bpr
    rows = []
    for y in range(h):
        row = []
        for x in range(h):
            row.append(1 if data[off + y * bpr + (x >> 3)] & (0x80 >> (x & 7)) else 0)
        rows.append(row)
    return rows

def width(s, big):
    tot = 0
    for ch in s:
        idx = codemap.get(ord(ch))
        tot += (w24 if big else w16)[idx] if idx is not None else (12 if big else 8)
    return tot

fails = []

# ── 1. 字形墨迹不得超出步进宽度 ────────────────
bleed = 0
for i, cp in enumerate(codes):
    for big in (False, True):
        w = (w24 if big else w16)[i]
        if w == 0:
            continue   # 24px 缺字（用户文本只在 16px 显示）
        rows = glyph(i, big)
        for y, row in enumerate(rows):
            for x in range(w, len(row)):
                if row[x]:
                    bleed += 1
                    if bleed <= 5:
                        fails.append("BLEED U+%04X (%s) ink at x=%d >= w=%d" %
                                     (cp, chr(cp), x, w))
if not bleed:
    print("✅ glyph bleed: none")

# ── 2. .ino 字符串字符覆盖 & 关键文案宽度 ──────
ino = open(INO, encoding="utf-8").read()
ino_nc = re.sub(r"/\*.*?\*/", "", ino, flags=re.S)
ino_nc = re.sub(r"//[^\n]*", "", ino_nc)
lits = []
def unescape(s):
    return (s.replace("\\n", "\n").replace("\\t", "\t")
             .replace('\\"', '"').replace("\\\\", "\\"))
for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', ino_nc):
    lits.append(unescape(m.group(1)))

missing = set()
for s in lits:
    for ch in s:
        if ch not in ("\n", "\t") and ord(ch) not in codemap:
            missing.add(ch)
if missing:
    fails.append("MISSING glyphs: " + " ".join("%s(U+%04X)" % (c, ord(c)) for c in sorted(missing)))
else:
    print("✅ coverage: all %d string-literal chars present" % len(lits))

# 界面文案会用到 24px: 所有 .ino 字符必须有 24px 字形
no24 = set()
for s in lits:
    for ch in s:
        i = codemap.get(ord(ch))
        if i is not None and w24[i] == 0 and ch != " ":
            no24.add(ch)
if no24:
    fails.append("NO 24px GLYPH: " + " ".join(no24))
else:
    print("✅ 24px coverage: all UI literal chars have 24px glyphs")

def wrap_lines(s, maxW, big=False):
    lines, cur = 1, 0
    for ch in s:
        idx = codemap.get(ord(ch))
        cw = (w24 if big else w16)[idx] if idx is not None else (12 if big else 8)
        if cur + cw > maxW and cur > 0:
            lines += 1
            cur = 0
        cur += cw
    return lines

# 卡牌：16px, maxW=200, 最多 2 行
def get_cards(name):
    m = re.search(r"%s\s*\[[^\]]*\]\s*=\s*\{(.*?)\};" % name, ino, re.S)
    return re.findall(r'"([^"]*)"', m.group(1))

for arr in ("CARDS_TRUTH", "CARDS_DARE"):
    for s in get_cards(arr):
        n = wrap_lines(s, 200)
        if n > 2:
            fails.append("%s too long (%d lines): %s" % (arr, n, s))
print("✅ cards: wrapped <= 2 lines @16px/200")

# 用户题库 cards.txt 同样约束 + 字符必须在字库中
CARDS_TXT = os.path.join(ROOT, "cards.txt")
if os.path.exists(CARDS_TXT):
    bad = 0
    for raw in open(CARDS_TXT, encoding="utf-8"):
        s = raw.strip()
        if not s or s.startswith("#") or not (s.startswith("T:") or s.startswith("D:")):
            continue
        body = s[2:]
        if wrap_lines(body, 200) > 2:
            fails.append("cards.txt too long: %s" % body)
            bad += 1
        miss = [c for c in body if ord(c) not in codemap]
        if miss:
            fails.append("cards.txt missing glyph(s) %s in: %s" % (miss, body))
            bad += 1
    print("✅ cards.txt: %s" % ("OK" if bad == 0 else "has issues"))

# 判决/行文案模板 × 玩家 1..8
checks = []
for p in range(1, 9):
    checks += [
        ("轮到 玩家%d" % p, 232),
        ("玩家%d 累计%d口" % (p, 999), 232),
        ("玩家%d 完成它" % p, 232),
        ("玩家%d 对 玩家%d" % (p, p % 8 + 1), 232),
        ("玩家%d 赢！玩家%d 喝1口" % (p, p % 8 + 1), 232),
        ("喝2口啤酒", 232), ("豹王！全场干杯", 232), ("幸运！免喝一轮", 232),
        ("对子！喝%d口啤酒" % p, 232),
        ("A翻页 长按清零", 232), ("摇一摇 或 按A", 232),
    ]
for s, lim in checks:
    ok = width(s, True) <= 196 or width(s, False) <= lim
    if not ok:
        fails.append("TOO WIDE: '%s' big=%d small=%d" % (s, width(s, True), width(s, False)))
print("✅ verdicts: fit 24px(<=196) or 16px(<=232)")

# ── 3. 排版预览图 ─────────────────────────────
SCALE = 2
samples = [
    ("玩家3 累计12口 A1B2 100%", False, (255, 255, 255)),
    ("轮到 玩家5", False, (0, 220, 255)),
    ("喝2口啤酒", True, (255, 255, 255)),
    ("6-6 豹王！全场干杯", True, (255, 200, 60)),
    ("对子！喝3口啤酒", True, (255, 200, 60)),
    ("玩家8 赢！玩家3 喝1口", True, (0, 255, 120)),
    ("A翻页 长按清零", False, (200, 200, 200)),
    ("学三声猫叫，直到大家满意", False, (255, 255, 255)),
    ("你最近一次喝醉是什么时候？", False, (255, 255, 255)),
    ("设置 玩家人数 4人", False, (255, 255, 255)),
]
pad, line_h = 12, 40
# 自动宽度：最长样本 * 2 缩放
max_w = 0
for s, big, _ in samples:
    max_w = max(max_w, width(s, big) * SCALE)
W = pad * 2 + max_w
H = pad * 2 + line_h * len(samples)
img = Image.new("RGB", (W, H), (8, 8, 12))
px = img.load()
for li, (s, big, color) in enumerate(samples):
    x = pad
    y = pad + li * line_h
    for ch in s:
        idx = codemap.get(ord(ch))
        if idx is None:
            x += 12 if big else 8
            continue
        w = (w24 if big else w16)[idx]
        rows = glyph(idx, big)
        for gy, row in enumerate(rows):
            for gx in range(w):
                if row[gx]:
                    for dy in range(SCALE):
                        for dx in range(SCALE):
                            px[x + gx * SCALE + dx, y + gy * SCALE + dy] = color
        x += w * SCALE

img.save(os.path.join(HERE, "layout_preview.png"))
print("🖼  layout preview -> tools/layout_preview.png")

# ── 结果 ─────────────────────────────────────
if fails:
    print("\n❌ FAILED:")
    for f in fails:
        print("  -", f)
    sys.exit(1)
print("\n✅ FONT/TYPESET REGRESSION PASSED (%d glyphs)" % N)
