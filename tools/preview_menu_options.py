#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""主菜单 UI 方案：A 2×2 宫格 / B 列表 + 副标题"""
from PIL import Image, ImageDraw, ImageFont

W, H, S = 135, 240, 4
F = "/System/Library/Fonts/Hiragino Sans GB.ttc"
f16 = ImageFont.truetype(F, 15, index=1)
f13 = ImageFont.truetype(F, 12, index=1)
f24 = ImageFont.truetype(F, 22, index=1)

G = {"0": [0x3e,0x51,0x49,0x45,0x3e], "1": [0,0x42,0x7f,0x40,0], "2": [0x42,0x61,0x51,0x49,0x46],
     "3": [0x21,0x41,0x45,0x4b,0x31], "4": [0x18,0x14,0x12,0x7f,0x10], "5": [0x27,0x45,0x45,0x45,0x39],
     "6": [0x3c,0x4a,0x49,0x49,0x30], "7": [0x01,0x71,0x09,0x05,0x03], "8": [0x36,0x49,0x49,0x49,0x36],
     "9": [0x06,0x49,0x49,0x29,0x1e], ":": [0,0x36,0x36,0,0], "%": [0x23,0x13,0x08,0x64,0x62]}


def px(d, x, y, s, c, sc=1):
    for ch in s:
        g = G.get(ch, [0]*5)
        for col in range(5):
            for row in range(7):
                if g[col] & (1 << row):
                    d.rectangle([x+col*sc, y+row*sc, x+col*sc+sc-1, y+row*sc+sc-1], fill=c)
        x += 6*sc


def topbar(d):
    for y in range(22):
        t = y/21.0
        d.line([(0, y), (W, y)], fill=(int(0x29*(1-t)), int(0x45*(1-t)), int(0x45*(1-t))))
    d.line([(0, 21), (W, 21)], fill="#f8a400")
    px(d, 8, 7, "09:41", "#ffffff", 1)
    # battery
    d.rounded_rectangle([110, 5, 126, 14], radius=3, outline="#8a96a8")
    d.rectangle([127, 8, 128, 11], fill="#8a96a8")
    d.rectangle([112, 7, 124, 12], fill="#101820")
    d.rectangle([112, 7, 112+int(13*0.88)-1, 12], fill="#39e75f")
    px(d, 88, 7, "88%", "#c8d2e0", 1)


def icon(d, kind, x, y, c):
    if kind == 0:      # 骰子
        d.rounded_rectangle([x, y, x+26, y+26], radius=6, outline=c, width=2)
        for (dx, dy) in [(7,7), (19,19), (13,13)]:
            d.ellipse([x+dx-2, y+dy-2, x+dx+2, y+dy+2], fill=c)
    elif kind == 1:    # 麦克风
        d.rounded_rectangle([x+9, y, x+17, y+16], radius=4, outline=c, width=2)
        d.arc([x+3, y+8, x+23, y+24], 0, 180, fill=c, width=2)
        d.line([(x+13, y+24), (x+13, y+27)], fill=c, width=2)
        d.line([(x+8, y+27), (x+18, y+27)], fill=c, width=2)
    elif kind == 2:    # 收音机（声波）
        d.ellipse([x+3, y+10, x+9, y+16], fill=c)
        d.arc([x+1, y+4, x+17, y+22], 300, 60, fill=c, width=2)
        d.arc([x-2, y+0, x+22, y+26], 300, 60, fill="#6a7484", width=2)
    else:              # 工具
        d.line([(x, y+7), (x+26, y+7)], fill=c, width=2)
        d.ellipse([x+5, y+4, x+11, y+10], fill=c)
        d.line([(x, y+20), (x+26, y+20)], fill=c, width=2)
        d.ellipse([x+15, y+17, x+21, y+23], fill=c)


def grid_menu():
    im = Image.new("RGB", (W, H), "#000000")
    d = ImageDraw.Draw(im)
    topbar(d)
    names = ["骰子", "语音", "收音机", "工具"]
    subs = ["4 人", "麦克风", "WiFi", "秒表"]
    sel = 2
    for i in range(4):
        cx = 4 + (i % 2) * 67
        cy = 30 + (i // 2) * 88
        w, h = 60, 82
        if i == sel:
            d.rounded_rectangle([cx, cy, cx+w, cy+h], radius=10, fill="#121A24", outline="#f8a400", width=2)
        else:
            d.rounded_rectangle([cx, cy, cx+w, cy+h], radius=10, fill="#0B111D", outline="#243244")
        ic = "#f8a400" if i == sel else "#c8d2e0"
        icon(d, i, cx+17, cy+12, ic)
        tw = d.textlength(names[i], font=f16)
        d.text((cx+(w-tw)/2, cy+48), names[i], font=f16, fill="#ffffff" if i == sel else "#c8c8c8")
        tw = d.textlength(subs[i], font=f13)
        d.text((cx+(w-tw)/2, cy+66), subs[i], font=f13, fill="#7a8698" if i == sel else "#556070")
    d.text((8, 220), "B 换项    A 进入", font=f13, fill="#6a7484")
    return im


def list_menu():
    im = Image.new("RGB", (W, H), "#000000")
    d = ImageDraw.Draw(im)
    topbar(d)
    items = [
        ("骰子喝酒", "4 人 · 摇一摇"),
        ("语音输入", "USB 麦克风"),
        ("收音机", "WiFi · 128K"),
        ("工具包", "秒表 / 水平仪"),
    ]
    sel = 2
    for i, (name, sub) in enumerate(items):
        y = 32 + i * 47
        if i == sel:
            d.rounded_rectangle([4, y, 130, y+43], radius=8, fill="#121A24", outline="#2A3648")
            d.rectangle([4, y+6, 7, y+37], fill="#f8a400")
        ic = "#f8a400" if i == sel else "#9aa3b2"
        icon(d, i, 14, y+10, ic)
        d.text((48, y+6), name, font=f16, fill="#ffffff" if i == sel else "#c8c8c8")
        d.text((48, y+25), sub, font=f13, fill="#7a8698")
        if i == sel:
            d.text((116, y+12), ">", font=f16, fill="#f8a400")
    d.text((8, 220), "B 换项    A 进入", font=f13, fill="#6a7484")
    return im


def main():
    shots = [("A 2×2 宫格", grid_menu()), ("B 列表 + 副标题", list_menu())]
    pad, lh = 18, 26
    out = Image.new("RGB", (len(shots)*(W*S+pad)+pad, H*S+pad*2+lh), "#0d0f14")
    dd = ImageDraw.Draw(out)
    for i, (name, im) in enumerate(shots):
        x = pad + i*(W*S+pad)
        out.paste(im.resize((W*S, H*S), Image.NEAREST), (x, pad+lh))
        dd.text((x, pad), name, font=f16, fill="#e8edf5")
    out.save("tools/preview_menu_options.png")
    print("saved", out.size)


if __name__ == "__main__":
    main()
