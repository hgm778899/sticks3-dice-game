#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""v4.1 UI 预览：主菜单 / 语音待机 / 语音录音
按 StickS3_DiceGame.ino 里的坐标、颜色、5x7 点阵还原，输出 4x PNG。
"""
from PIL import Image, ImageDraw, ImageFont

W, H = 135, 240
S = 4  # 放大倍数

C = {
    "bg": "#03060e", "panel": "#0b111d", "panel2": "#121b2d", "panel3": "#1c273e",
    "text": "#eef2ff", "muted": "#8796ad", "line": "#24324e", "green": "#2cd67d",
    "cyan": "#40c4ff", "amber": "#fcb045", "red": "#ef2e46", "red_soft": "#961b31",
    "red_dark": "#420d1b",
}

GLYPHS = {
    " ": [0, 0, 0, 0, 0], "!": [0, 0, 0x5f, 0, 0], ".": [0, 0x60, 0x60, 0, 0],
    ":": [0, 0x36, 0x36, 0, 0], "%": [0x23, 0x13, 0x08, 0x64, 0x62], "-": [0x08] * 5,
    "0": [0x3e, 0x51, 0x49, 0x45, 0x3e], "1": [0, 0x42, 0x7f, 0x40, 0], "2": [0x42, 0x61, 0x51, 0x49, 0x46],
    "3": [0x21, 0x41, 0x45, 0x4b, 0x31], "4": [0x18, 0x14, 0x12, 0x7f, 0x10], "5": [0x27, 0x45, 0x45, 0x45, 0x39],
    "6": [0x3c, 0x4a, 0x49, 0x49, 0x30], "7": [0x01, 0x71, 0x09, 0x05, 0x03], "8": [0x36, 0x49, 0x49, 0x49, 0x36],
    "9": [0x06, 0x49, 0x49, 0x29, 0x1e],
    "A": [0x7e, 0x11, 0x11, 0x11, 0x7e], "B": [0x7f, 0x49, 0x49, 0x49, 0x36], "C": [0x3e, 0x41, 0x41, 0x41, 0x22],
    "D": [0x7f, 0x41, 0x41, 0x22, 0x1c], "E": [0x7f, 0x49, 0x49, 0x49, 0x41], "F": [0x7f, 0x09, 0x09, 0x09, 0x01],
    "G": [0x3e, 0x41, 0x49, 0x49, 0x7a], "H": [0x7f, 0x08, 0x08, 0x08, 0x7f], "I": [0, 0x41, 0x7f, 0x41, 0],
    "J": [0x20, 0x40, 0x41, 0x3f, 0x01], "K": [0x7f, 0x08, 0x14, 0x22, 0x41], "L": [0x7f, 0x40, 0x40, 0x40, 0x40],
    "M": [0x7f, 0x02, 0x0c, 0x02, 0x7f], "N": [0x7f, 0x04, 0x08, 0x10, 0x7f], "O": [0x3e, 0x41, 0x41, 0x41, 0x3e],
    "P": [0x7f, 0x09, 0x09, 0x09, 0x06], "Q": [0x3e, 0x41, 0x51, 0x21, 0x5e], "R": [0x7f, 0x09, 0x19, 0x29, 0x46],
    "S": [0x46, 0x49, 0x49, 0x49, 0x31], "T": [0x01, 0x01, 0x7f, 0x01, 0x01], "U": [0x3f, 0x40, 0x40, 0x40, 0x3f],
    "V": [0x1f, 0x20, 0x40, 0x20, 0x1f], "W": [0x3f, 0x40, 0x38, 0x40, 0x3f], "X": [0x63, 0x14, 0x08, 0x14, 0x63],
    "Y": [0x07, 0x08, 0x70, 0x08, 0x07], "Z": [0x61, 0x51, 0x49, 0x45, 0x43],
}


def px_text(d, x, y, s, color, scale):
    for ch in s.upper():
        g = GLYPHS.get(ch, GLYPHS[" "])
        for col in range(5):
            for row in range(7):
                if g[col] & (1 << row):
                    d.rectangle([x + col * scale, y + row * scale,
                                 x + col * scale + scale - 1, y + row * scale + scale - 1], fill=color)
        x += 6 * scale


def px_w(s, scale):
    return len(s) * 6 * scale - scale


def px_center(d, y, s, color, scale):
    px_text(d, (W - px_w(s, scale)) // 2, y, s, color, scale)


def ring(d, x, y, outer, inner, color):
    d.ellipse([x - outer, y - outer, x + outer, y + outer], fill=color)
    d.ellipse([x - inner, y - inner, x + inner, y + inner], fill=C["bg"])


def mic_dot(d, x, y, size, active):
    ring(d, x, y, size, size - 8, C["red"] if active else C["red_dark"])
    ring(d, x, y, size - 15, size - 22, C["red_soft"] if active else C["red"])
    d.ellipse([x - (size - 27), y - (size - 27), x + (size - 27), y + (size - 27)], fill=C["red"])


def mic_base(d, rec=False, battery=100):
    d.rectangle([0, 0, W - 1, H - 1], fill=C["bg"])
    d.rectangle([0, 0, W - 1, 30], fill=C["panel"])
    d.rectangle([0, 31, W - 1, 31], fill=C["line"])
    if rec:
        d.rectangle([0, 32, W - 1, 34], fill=C["red_dark"])
    px_text(d, 8, 8, "MIC", C["text"], 2)
    for i, (bx, bh) in enumerate([(56, 4), (62, 8), (68, 12)]):
        d.rectangle([bx, 18 - bh + 4, bx + 2, 21], fill=C["green"])
    px_text(d, 91, 8, "%d%%" % battery, C["green"], 2)


def mic_level(d, y, active):
    px_text(d, 12, y, "LEVEL", C["muted"], 1)
    for i in range(12):
        h = 6 + i * 2
        col = C["panel3"]
        if i < active:
            col = C["red"] if i > 9 else (C["amber"] if i > 7 else C["green"])
        d.rectangle([13 + i * 9, y + 34 - h, 13 + i * 9 + 5, y + 33], fill=col)


def mic_buffer(d, y, pct):
    px_text(d, 12, y, "BUF", C["muted"], 1)
    d.rectangle([43, y + 3, 43 + 71, y + 7], fill=C["panel3"])
    w = int(72 * pct)
    if w > 0:
        d.rectangle([43, y + 3, 43 + w - 1, y + 7], fill=C["cyan"])


def screen_home():
    im = Image.new("RGB", (W, H), C["bg"])
    d = ImageDraw.Draw(im)
    mic_base(d, False, 100)
    mic_dot(d, 67, 82, 48, False)
    px_center(d, 139, "TAP", C["text"], 3)
    px_center(d, 168, "START", C["red"], 2)
    px_center(d, 219, "HOLD A TALK", C["muted"], 1)
    return im


def screen_rec():
    im = Image.new("RGB", (W, H), C["bg"])
    d = ImageDraw.Draw(im)
    mic_base(d, True, 99)
    mic_dot(d, 67, 78, 43, True)
    px_center(d, 123, "00:12", C["text"], 4)
    mic_level(d, 164, 9)
    mic_buffer(d, 207, 0.30)
    px_center(d, 223, "STOP", C["muted"], 2)
    return im


def screen_menu():
    im = Image.new("RGB", (W, H), "#000000")
    d = ImageDraw.Draw(im)
    # 顶栏渐变（近似 0x2945 -> 0x0000）
    for y in range(22):
        t = y / 21.0
        c = (int(0x29 * (1 - t)), int(0x45 * (1 - t)), int(0x45 * (1 - t)))
        d.line([(0, y), (W, y)], fill=c)
    d.line([(0, 21), (W, 21)], fill="#f8a400")

    f24 = ImageFont.truetype("/System/Library/Fonts/Hiragino Sans GB.ttc", 23, index=1)
    f16 = ImageFont.truetype("/System/Library/Fonts/Hiragino Sans GB.ttc", 15, index=1)
    px_text(d, 8, 7, "09:41", "#ffffff", 1)
    # 电量百分比 + 电池
    px_text(d, 104 - px_w("88%", 1), 7, "88%", "#c8d2e0", 1)
    d.rounded_rectangle([107, 5, 125, 14], radius=3, outline="#8a96a8")
    d.rectangle([126, 8, 127, 11], fill="#8a96a8")
    d.rectangle([109, 7, 123, 12], fill="#101820")
    fillw = int(15 * 88 / 100)
    d.rectangle([109, 7, 109 + fillw - 1, 12], fill="#39e75f")

    names = ["骰子喝酒", "语音输入", "收音机", "工具包"]
    for i, name in enumerate(names):
        y = 32 + i * 46
        sel = (i == 2)
        if sel:
            d.rectangle([6, y, W - 7, y + 41], fill="#1c1c1c")
            d.rectangle([6, y, 8, y + 41], fill="#f8a400")
        ic = "#f8a400" if sel else "#9c9c9c"
        tc = "#ffffff" if sel else "#c8c8c8"
        # icon
        if i == 0:
            d.rounded_rectangle([18, y + 15, 35, y + 32], radius=4, outline=ic)
            d.ellipse([22, y + 19, 25, y + 22], fill=ic)
            d.ellipse([28, y + 25, 31, y + 28], fill=ic)
        elif i == 1:
            d.rounded_rectangle([23, y + 15, 29, y + 26], radius=3, outline=ic)
            d.arc([18, y + 20, 34, y + 36], 0, 180, fill=ic)
            d.line([(26, y + 32), (26, y + 34)], fill=ic)
            d.line([(22, y + 34), (30, y + 34)], fill=ic)
        elif i == 2:
            d.ellipse([21, y + 17, 26, y + 22], fill=ic)
            d.arc([16, y + 12, 31, y + 27], 300, 60, fill=ic)
            d.arc([13, y + 9, 34, y + 30], 300, 60, fill="#9c9c9c")
        else:
            d.line([(18, y + 19), (35, y + 19)], fill=ic)
            d.ellipse([22, y + 17, 25, y + 20], fill=ic)
            d.line([(18, y + 28), (35, y + 28)], fill=ic)
            d.ellipse([28, y + 26, 31, y + 29], fill=ic)
        d.text((46, y + 10), name, font=f16, fill=tc)
        if sel:
            d.text((118, y + 10), ">", font=f16, fill="#f8a400")
        d.line([(0, y + 43), (W, y + 43)], fill="#202020")

    hint = "B换项  A进入"
    tw = d.textlength(hint, font=f16)
    d.text(((W - tw) / 2, 218), hint, font=f16, fill="#404040")
    return im


def screen_radio():
    im = Image.new("RGB", (W, H), "#04060a")
    d = ImageDraw.Draw(im)
    for y in range(22):
        t = y / 21.0
        d.line([(0, y), (W, y)], fill=(int(0x29*(1-t)), int(0x45*(1-t)), int(0x45*(1-t))))
    d.line([(0, 21), (W, 21)], fill="#f8a400")
    f16 = ImageFont.truetype("/System/Library/Fonts/Hiragino Sans GB.ttc", 15, index=1)
    d.text((8, 3), "网络收音机", font=f16, fill="#ffffff")
    d.ellipse([118, 6, 126, 14], fill="#39e75f")

    d.text((8, 30), "Groove Salad", font=f16, fill="#eaf2ff")
    d.text((8, 62), "播放中", font=f16, fill="#39e75f")
    d.text((104, 62), "1/5", font=f16, fill="#556070")
    px_text(d, 8, 86, "128k MP3", "#7a8698", 1)
    d.text((8, 104), "SomaFM - Groove Salad", font=f16, fill="#8fd7ff")

    d.text((8, 180), "音量", font=f16, fill="#7a8698")
    d.rectangle([40, 186, 126, 192], fill="#1a2430")
    d.rectangle([40, 186, 40 + int(86*0.6), 192], fill="#ff6600")
    d.text((8, 204), "A 播放/暂停", font=f16, fill="#9aa3b2")
    d.text((8, 222), "B 换台", font=f16, fill="#9aa3b2")
    return im


def main():
    shots = [("主菜单", screen_menu()), ("语音待机", screen_home()), ("语音录音", screen_rec()), ("网络收音机", screen_radio())]
    pad, label_h = 18, 26
    out = Image.new("RGB", (len(shots) * (W * S + pad) + pad, H * S + pad * 2 + label_h), "#0d0f14")
    d = ImageDraw.Draw(out)
    f = ImageFont.truetype("/System/Library/Fonts/Hiragino Sans GB.ttc", 15, index=1)
    for i, (name, im) in enumerate(shots):
        x = pad + i * (W * S + pad)
        big = im.resize((W * S, H * S), Image.NEAREST)
        out.paste(big, (x, pad + label_h))
        d.text((x, pad), name, font=f, fill="#e8edf5")
    out.save("tools/preview_v41.png")
    print("saved tools/preview_v41.png", out.size)


if __name__ == "__main__":
    main()
