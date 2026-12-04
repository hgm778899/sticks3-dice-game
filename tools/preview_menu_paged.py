#!/usr/bin/env python3
# -*- coding: utf-8 -*-
from PIL import Image, ImageDraw, ImageFont
W,H,S=135,240,4
F="/System/Library/Fonts/Hiragino Sans GB.ttc"
f16=ImageFont.truetype(F,15,index=1); f13=ImageFont.truetype(F,12,index=1)
G={"0":[0x3e,0x51,0x49,0x45,0x3e],"1":[0,0x42,0x7f,0x40,0],"2":[0x42,0x61,0x51,0x49,0x46],
"3":[0x21,0x41,0x45,0x4b,0x31],"4":[0x18,0x14,0x12,0x7f,0x10],"5":[0x27,0x45,0x45,0x45,0x39],
"6":[0x3c,0x4a,0x49,0x49,0x30],"7":[0x01,0x71,0x09,0x05,0x03],"8":[0x36,0x49,0x49,0x49,0x36],
"9":[0x06,0x49,0x49,0x29,0x1e],":":[0,0x36,0x36,0,0],"%":[0x23,0x13,0x08,0x64,0x62]}
def px(d,x,y,s,c,sc=1):
    for ch in s:
        g=G.get(ch,[0]*5)
        for col in range(5):
            for row in range(7):
                if g[col]&(1<<row): d.rectangle([x+col*sc,y+row*sc,x+col*sc+sc-1,y+row*sc+sc-1],fill=c)
        x+=6*sc
def topbar(d):
    for y in range(22):
        t=y/21.0; d.line([(0,y),(W,y)],fill=(int(0x29*(1-t)),int(0x45*(1-t)),int(0x45*(1-t))))
    d.line([(0,21),(W,21)],fill="#f8a400")
    px(d,8,7,"09:41","#ffffff",1)
    d.rounded_rectangle([110,5,126,14],radius=3,outline="#7a8698")
    d.rectangle([127,8,128,11],fill="#7a8698"); d.rectangle([112,7,124,12],fill="#0A0F16")
    d.rectangle([112,7,112+int(13*0.88)-1,12],fill="#39e75f")
    px(d,88,7,"88%","#aab6c6",1)
def icon(d,k,x,y,c):
    if k==0:
        d.rounded_rectangle([x,y,x+28,y+28],radius=7,outline=c,width=2)
        for dx,dy in [(6,6),(22,22),(14,14),(22,6),(6,22)]:
            d.ellipse([x+dx-2,y+dy-2,x+dx+2,y+dy+2],fill=c)
    elif k==1:
        d.ellipse([x+3,y+11,x+9,y+17],fill=c)
        d.arc([x+0,y+4,x+17,y+23],300,60,fill=c,width=2)
        d.arc([x-3,y+0,x+23,y+28],300,60,fill=c,width=1)
    elif k==2:
        d.line([(x,y+8),(x+28,y+8)],fill=c,width=2); d.ellipse([x+5,y+5,x+11,y+11],fill=c)
        d.line([(x,y+21),(x+28,y+21)],fill=c,width=2); d.ellipse([x+17,y+18,x+23,y+24],fill=c)
    elif k==3:  # 天气（太阳）
        d.ellipse([x+7,y+7,x+21,y+21],outline=c,width=2)
        for ang in range(0,360,45):
            import math
            a=math.radians(ang)
            d.line([(x+14+int(11*math.cos(a)),y+14+int(11*math.sin(a))),
                    (x+14+int(14*math.cos(a)),y+14+int(14*math.sin(a)))],fill=c,width=2)
    else:       # 遥控（方块+键）
        d.rounded_rectangle([x+4,y+2,x+24,y+26],radius=5,outline=c,width=2)
        d.ellipse([x+11,y+7,x+17,y+13],fill=c)
        d.ellipse([x+9,y+17,x+13,y+21],fill=c); d.ellipse([x+15,y+17,x+19,y+21],fill=c)

def menu(page, sel_global, items):
    im=Image.new("RGB",(W,H),"#000"); d=ImageDraw.Draw(im); topbar(d)
    start=page*4
    for k in range(4):
        idx=start+k
        x=4+(k%2)*66; y=30+(k//2)*88; w,h=61,84
        if idx>=len(items):
            # 空格子：淡框
            d.rounded_rectangle([x,y,x+w,y+h],radius=12,fill="#05070A",outline="#121A24")
            continue
        name,sub,kind=items[idx]; sel=(idx==sel_global)
        if sel:
            d.rounded_rectangle([x,y,x+w,y+h],radius=12,fill="#161E28",outline="#F8A400",width=2)
            d.rounded_rectangle([x+5,y+5,x+w-5,y+9],radius=2,fill="#F8A400")
        else:
            d.rounded_rectangle([x,y,x+w,y+h],radius=12,fill="#070B11",outline="#18212D")
            d.line([(x+8,y+1),(x+w-8,y+1)],fill="#1C2634")
        icon(d,kind,x+16,y+10,"#F8A400" if sel else "#8A96A8")
        tw=d.textlength(name,font=f16); d.text((x+(w-tw)/2,y+48),name,font=f16,fill="#fff" if sel else "#C2CCDA")
        tw=d.textlength(sub,font=f13); d.text((x+(w-tw)/2,y+66),sub,font=f13,fill="#F8A400" if sel else "#4A5568")
    # 分页点
    pages=(len(items)+3)//4
    total=pages*10-4
    x0=(W-total)//2
    for p in range(pages):
        c="#F8A400" if p==page else "#2A3442"
        d.ellipse([x0+p*10,200,x0+p*10+5,205],fill=c)
    d.line([(0,214),(W,214)],fill="#10161F")
    d.text((8,218),"A 进入",font=f13,fill="#C8D2E0")
    tw=d.textlength("B 换项",font=f13); d.text((W-8-tw,218),"B 换项",font=f13,fill="#6A7484")
    return im

items=[("骰子","4 人",0),("收音机","WiFi",1),("工具包","秒表",2),("天气","示例",3),
       ("遥控","示例",4)]
a=menu(0,3,items); b=menu(1,4,items)
pad=18; lh=26
out=Image.new("RGB",(2*(W*S+pad)+pad,H*S+pad*2+lh),"#0d0f14")
dd=ImageDraw.Draw(out)
for i,(n,im) in enumerate([("第 1 页（示例 5 个应用）",a),("第 2 页（自动分页）",b)]):
    x=pad+i*(W*S+pad); out.paste(im.resize((W*S,H*S),Image.NEAREST),(x,pad+lh))
    dd.text((x,pad),n,font=f16,fill="#e8edf5")
out.save("tools/preview_menu_paged.png")
print("saved")
