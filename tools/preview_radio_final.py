#!/usr/bin/env python3
# -*- coding: utf-8 -*-
from PIL import Image, ImageDraw, ImageFont
W,H,S=135,240,4
F="/System/Library/Fonts/Hiragino Sans GB.ttc"
f16=ImageFont.truetype(F,15,index=1); f13=ImageFont.truetype(F,12,index=1)
G={" ":[0,0,0,0,0],"%":[0x23,0x13,0x08,0x64,0x62],".":[0,0x60,0x60,0,0],"-":[0x08]*5,
"0":[0x3e,0x51,0x49,0x45,0x3e],"1":[0,0x42,0x7f,0x40,0],"2":[0x42,0x61,0x51,0x49,0x46],
"3":[0x21,0x41,0x45,0x4b,0x31],"4":[0x18,0x14,0x12,0x7f,0x10],"5":[0x27,0x45,0x45,0x45,0x39],
"6":[0x3c,0x4a,0x49,0x49,0x30],"7":[0x01,0x71,0x09,0x05,0x03],"8":[0x36,0x49,0x49,0x49,0x36],
"9":[0x06,0x49,0x49,0x29,0x1e],"K":[0x7f,0x08,0x14,0x22,0x41],"M":[0x7f,0x02,0x0c,0x02,0x7f],
"P":[0x7f,0x09,0x09,0x09,0x06]}
def px(d,x,y,s,c,sc=1):
    for ch in s.upper():
        g=G.get(ch,G[" "])
        for col in range(5):
            for row in range(7):
                if g[col]&(1<<row): d.rectangle([x+col*sc,y+row*sc,x+col*sc+sc-1,y+row*sc+sc-1],fill=c)
        x+=6*sc
def pxw(s,sc=1): return len(s)*6*sc-sc
def base(d,overlay=False):
    d.rectangle([0,0,W-1,H-1],fill="#000000")
    for y in range(22):
        t=y/21.0; d.line([(0,y),(W,y)],fill=(int(0x29*(1-t)),int(0x45*(1-t)),int(0x45*(1-t))))
    d.line([(0,21),(W,21)],fill="#f8a400")
    d.text((8,3),"收音机",font=f16,fill="#ffffff")
    for i,h in enumerate([4,7,10,13]):
        d.rectangle([88+i*5,18-h,90+i*5,17],fill="#39e75f")
    d.rounded_rectangle([110,5,126,14],radius=3,outline="#8a96a8")
    d.rectangle([127,8,128,11],fill="#8a96a8")
    d.rectangle([112,7,124,12],fill="#101820")
    d.rectangle([112,7,112+int(13*0.88)-1,12],fill="#39e75f")

def playing():
    im=Image.new("RGB",(W,H),"#000"); d=ImageDraw.Draw(im); base(d)
    d.text((8,32),"Groove Salad",font=f16,fill="#eaf2ff")
    d.ellipse([8,88,16,96],fill="#39e75f")
    d.text((24,84),"播放中",font=f16,fill="#39e75f")
    d.text((108,84),"1/5",font=f16,fill="#556070")
    px(d,8,106,"128K MP3 44.1K","#7a8698")
    d.text((8,122),"SomaFM · Groove Salad",font=f16,fill="#8fd7ff")
    lit=10
    for i in range(15):
        c="#ef2e46" if i>11 else ("#fcb045" if i>8 else "#2cd67d")
        x=9+i*8
        d.rectangle([x,166,x+4,187],fill=c if i<lit else "#131a24")
    # 峰值标记
    d.rectangle([9+11*8,162,9+11*8+4,163],fill="#ef2e46")
    d.line([(8,189),(126,189)],fill="#1c273e")
    d.text((8,200),"音量",font=f16,fill="#7a8698")
    d.rectangle([40,206,126,211],fill="#1a2430"); d.rectangle([40,206,40+int(86*0.6),211],fill="#f8a400")
    d.text((8,218),"A 播放  B 换台",font=f16,fill="#9aa3b2")
    return im

def vol():
    im=playing(); d=ImageDraw.Draw(im)
    d.rounded_rectangle([28,90,108,144],radius=10,fill="#0e141c",outline="#f8a400")
    s="60%"; px(d,(W-pxw(s,3))//2,100,s,"#f8a400",3)
    tw=d.textlength("音量",font=f16); d.text(((W-tw)/2,126),"音量",font=f16,fill="#9aa3b2")
    return im

shots=[("播放中",playing()),("长按A 音量",vol())]
pad,lh=18,26
out=Image.new("RGB",(len(shots)*(W*S+pad)+pad,H*S+pad*2+lh),"#0d0f14")
dd=ImageDraw.Draw(out)
for i,(n,im) in enumerate(shots):
    x=pad+i*(W*S+pad); out.paste(im.resize((W*S,H*S),Image.NEAREST),(x,pad+lh))
    dd.text((x,pad),n,font=f16,fill="#e8edf5")
out.save("tools/preview_radio_final.png")
print("saved",out.size)
