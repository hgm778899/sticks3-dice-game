#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""网络收音机 UI 方案预览：V1 信息流 / V2 复古刻度盘
输出 tools/preview_radio_options.png（4x）
"""
from PIL import Image, ImageDraw, ImageFont

W, H, S = 135, 240, 4
F = "/System/Library/Fonts/Hiragino Sans GB.ttc"
f24 = ImageFont.truetype(F, 23, index=1)
f16 = ImageFont.truetype(F, 15, index=1)
f13 = ImageFont.truetype(F, 12, index=1)

G = {
    " ": [0,0,0,0,0], "%": [0x23,0x13,0x08,0x64,0x62], ":": [0,0x36,0x36,0,0],
    "0": [0x3e,0x51,0x49,0x45,0x3e], "1": [0,0x42,0x7f,0x40,0], "2": [0x42,0x61,0x51,0x49,0x46],
    "3": [0x21,0x41,0x45,0x4b,0x31], "4": [0x18,0x14,0x12,0x7f,0x10], "5": [0x27,0x45,0x45,0x45,0x39],
    "6": [0x3c,0x4a,0x49,0x49,0x30], "7": [0x01,0x71,0x09,0x05,0x03], "8": [0x36,0x49,0x49,0x49,0x36],
    "9": [0x06,0x49,0x49,0x29,0x1e],
    "A": [0x7e,0x11,0x11,0x11,0x7e], "B": [0x7f,0x49,0x49,0x49,0x36], "C": [0x3e,0x41,0x41,0x41,0x22],
    "D": [0x7f,0x41,0x41,0x22,0x1c], "E": [0x7f,0x49,0x49,0x49,0x41], "F": [0x7f,0x09,0x09,0x09,0x01],
    "G": [0x3e,0x41,0x49,0x49,0x7a], "H": [0x7f,0x08,0x08,0x08,0x7f], "I": [0,0x41,0x7f,0x41,0],
    "J": [0x20,0x40,0x41,0x3f,0x01], "K": [0x7f,0x08,0x14,0x22,0x41], "L": [0x7f,0x40,0x40,0x40,0x40],
    "M": [0x7f,0x02,0x0c,0x02,0x7f], "N": [0x7f,0x04,0x08,0x10,0x7f], "O": [0x3e,0x41,0x41,0x41,0x3e],
    "P": [0x7f,0x09,0x09,0x09,0x06], "Q": [0x3e,0x41,0x51,0x21,0x5e], "R": [0x7f,0x09,0x19,0x29,0x46],
    "S": [0x46,0x49,0x49,0x49,0x31], "T": [0x01,0x01,0x7f,0x01,0x01], "U": [0x3f,0x40,0x40,0x40,0x3f],
    "V": [0x1f,0x20,0x40,0x20,0x1f], "W": [0x3f,0x40,0x38,0x40,0x3f], "X": [0x63,0x14,0x08,0x14,0x63],
    "Y": [0x07,0x08,0x70,0x08,0x07], "Z": [0x61,0x51,0x49,0x45,0x43], ".": [0,0x60,0x60,0,0],
    "-": [0x08]*5,
}


def px(d, x, y, s, color, scale=1):
    for ch in s.upper():
        g = G.get(ch, G[" "])
        for col in range(5):
            for row in range(7):
                if g[col] & (1 << row):
                    d.rectangle([x+col*scale, y+row*scale, x+col*scale+scale-1, y+row*scale+scale-1], fill=color)
        x += 6*scale


def px_w(s, scale=1):
    return len(s)*6*scale - scale


def topbar(d, title, rssi=4, bat=88):
    for y in range(22):
        t = y/21.0
        d.line([(0, y), (W, y)], fill=(int(0x29*(1-t)), int(0x45*(1-t)), int(0x45*(1-t))))
    d.line([(0, 21), (W, 21)], fill="#f8a400")
    d.text((8, 3), title, font=f16, fill="#ffffff")
    # RSSI
    for i, h in enumerate([4, 7, 10, 13]):
        on = i < rssi
        d.rectangle([92+i*5, 19-h, 94+i*5, 17], fill="#39e75f" if on else "#1f2a36")
    # battery
    d.rounded_rectangle([112, 5, 126, 13], radius=2, outline="#8a96a8")
    d.rectangle([127, 7, 128, 11], fill="#8a96a8")
    d.rectangle([114, 7, 114+int(10*bat/100), 11], fill="#39e75f")


def screen_v1():
    im = Image.new("RGB", (W, H), "#04060a")
    d = ImageDraw.Draw(im)
    topbar(d, "收音机", 4, 88)

    # 电台名（16px，避免长名溢出）
    d.text((8, 34), "Groove Salad", font=f16, fill="#eaf2ff")

    # 状态
    d.ellipse([10, 88, 18, 96], fill="#39e75f")
    d.text((24, 82), "播放中", font=f16, fill="#39e75f")
    d.text((104, 82), "1/5", font=f16, fill="#556070")

    # 码率
    px(d, 10, 106, "128K MP3 44.1K", "#7a8698", 1)

    # ICY 标题（超长时滚动/截断）
    d.text((10, 120), "SomaFM · Groove Salad", font=f13, fill="#8fd7ff")

    # VU 电平
    levels = [30,55,80,65,90,70,45,60,85,95,70,50,35,25,18,12]
    for i, lv in enumerate(levels):
        h = int(30 * lv / 100)
        col = "#ef2e46" if lv > 88 else ("#fcb045" if lv > 65 else "#2cd67d")
        x = 9 + i*8
        d.rectangle([x, 188-h, x+5, 187], fill=col)
        # peak
        d.rectangle([x, 188-h-4, x+5, 188-h-2], fill=col)
    d.line([(8, 190), (127, 190)], fill="#1c273e")

    # 音量
    d.text((8, 198), "音量", font=f13, fill="#7a8698")
    d.rectangle([40, 203, 126, 208], fill="#1a2430")
    d.rectangle([40, 203, 40+int(86*0.6), 208], fill="#f8a400")
    px(d, 104, 198, "60%", "#c8d2e0", 1)

    # 操作
    d.text((8, 218), "A 播放  B 换台", font=f13, fill="#9aa3b2")
    return im


def screen_v2():
    im = Image.new("RGB", (W, H), "#04060a")
    d = ImageDraw.Draw(im)
    topbar(d, "收音机", 4, 88)

    import math
    cx, cy, R = 67, 92, 48
    # 刻度盘
    d.arc([cx-R, cy-R, cx+R, cy+R], 200, 340, fill="#24324e", width=2)
    for i in range(11):
        a = math.radians(200 + i*14)
        x1 = cx + (R-4)*math.cos(a); y1 = cy + (R-4)*math.sin(a)
        x2 = cx + (R-10)*math.cos(a); y2 = cy + (R-10)*math.sin(a)
        d.line([(x1, y1), (x2, y2)], fill="#8a96a8" if i % 5 == 0 else "#3a4a60", width=1)
    # 指针（第 2 个台）
    a = math.radians(200 + (2/4)*56)
    d.line([(cx, cy+18), (cx + (R-12)*math.cos(a), cy + (R-12)*math.sin(a))], fill="#f8a400", width=2)
    d.ellipse([cx-4, cy+14, cx+4, cy+22], fill="#f8a400")
    # 频道号（指针指向第 2 台）
    px(d, cx-29, cy+28, "02/05", "#eaf2ff", 2)
    d.text((cx-16, cy+52), "频道", font=f13, fill="#556070")

    # 台名
    d.text((8, 158), "Groove Salad", font=f16, fill="#eaf2ff")
    px(d, 8, 180, "128K MP3", "#7a8698", 1)

    # 模拟电平表
    d.rectangle([8, 196, 126, 206], outline="#24324e")
    for i in range(20):
        x = 10 + i*6
        d.line([(x, 198), (x, 204)], fill="#2cd67d" if i < 12 else "#1c273e")
    d.line([(10+11*6, 196), (10+11*6, 206)], fill="#ef2e46", width=2)

    # 音量
    d.text((8, 212), "音量", font=f13, fill="#7a8698")
    d.rectangle([40, 217, 126, 222], fill="#1a2430")
    d.rectangle([40, 217, 40+int(86*0.6), 222], fill="#f8a400")
    d.text((8, 228), "A 播放  B 换台", font=f13, fill="#9aa3b2")
    return im


def main():
    shots = [("V1 信息流 + 实时电平", screen_v1()), ("V2 复古刻度盘", screen_v2())]
    pad, lh = 18, 26
    out = Image.new("RGB", (len(shots)*(W*S+pad)+pad, H*S+pad*2+lh), "#0d0f14")
    dd = ImageDraw.Draw(out)
    for i, (name, im) in enumerate(shots):
        x = pad + i*(W*S+pad)
        out.paste(im.resize((W*S, H*S), Image.NEAREST), (x, pad+lh))
        dd.text((x, pad), name, font=f16, fill="#e8edf5")
    out.save("tools/preview_radio_options.png")
    print("saved tools/preview_radio_options.png", out.size)


if __name__ == "__main__":
    main()
