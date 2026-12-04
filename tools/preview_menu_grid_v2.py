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
        d.rounded_rectangle([x,y,x+26,y+26],radius=7,outline=c,width=2)
        for dx,dy in [(6,6),(20,20),(13,13),(20,6),(6,20)]:
            d.ellipse([x+dx-2,y+dy-2,x+dx+2,y+dy+2],fill=c)
    elif k==1:
        d.rounded_rectangle([x+9,y,x+17,y+15],radius=4,outline=c,width=2)
        d.arc([x+3,y+8,x+23,y+23],0,180,fill=c,width=2)
        d.line([(x+13,y+23),(x+13,y+27)],fill=c,width=2); d.line([(x+8,y+27),(x+18,y+27)],fill=c,width=2)
    elif k==2:
        d.ellipse([x+4,y+11,x+9,y+16],fill=c)
        d.arc([x+1,y+5,x+16,y+22],300,60,fill=c,width=2)
        d.arc([x-2,y+1,x+21,y+26],300,60,fill=c,width=1)
    else:
        d.line([(x,y+7),(x+26,y+7)],fill=c,width=2); d.ellipse([x+5,y+4,x+11,y+10],fill=c)
        d.line([(x,y+20),(x+26,y+20)],fill=c,width=2); d.ellipse([x+15,y+17,x+21,y+23],fill=c)

def menu(pressed=False):
    im=Image.new("RGB",(W,H),"#000000"); d=ImageDraw.Draw(im); topbar(d)
    names=["骰子","语音","收音机","工具"]; subs=["4 人","麦克风","WiFi","秒表"]
    dots=["#39e75f","#40c4ff","#39e75f",None]; sel=2
    for i in range(4):
        x=4+(i%2)*66; y=30+(i//2)*90; w,h=61,86
        is_sel=(i==sel)
        if is_sel:
            if pressed:
                d.rounded_rectangle([x,y,x+w,y+h],radius=12,fill="#F8A400")
                ic="#1A1205"; nc="#1A1205"; sc="#3A2A08"
            else:
                d.rounded_rectangle([x,y,x+w,y+h],radius=12,fill="#161E28",outline="#F8A400",width=2)
                d.rounded_rectangle([x+2,y+2,x+w-2,y+h-2],radius=10,outline="#43300F")
                ic="#F8A400"; nc="#FFFFFF"; sc="#F8A400"
        else:
            d.rounded_rectangle([x,y,x+w,y+h],radius=12,fill="#070B11",outline="#18212D")
            d.line([(x+7,y+1),(x+w-7,y+1)],fill="#1C2634")
            ic="#8A96A8"; nc="#B8C2D0"; sc="#4A5568"
        icon(d,i,x+18,y+11,ic)
        tw=d.textlength(names[i],font=f16); d.text((x+(w-tw)/2,y+47),names[i],font=f16,fill=nc)
        tw=d.textlength(subs[i],font=f13); d.text((x+(w-tw)/2,y+65),subs[i],font=f13,fill=sc)
        if dots[i]:
            col = "#1A1205" if (pressed and is_sel) else "#000000"
            d.ellipse([x+w-12,y+8,x+w-4,y+16],fill=col)
            d.ellipse([x+w-10,y+10,x+w-6,y+14],fill=dots[i] if not (pressed and is_sel) else "#3A2A08")
    # 底部动态提示
    d.line([(0,210),(W,210)],fill="#10161F")
    d.text((8,216),"A 进入",font=f13,fill="#C8D2E0")
    tw=d.textlength("B 换项",font=f13); d.text((W-8-tw,216),"B 换项",font=f13,fill="#6A7484")
    return im

a=menu(False); b=menu(True)
pad=18; lh=26
out=Image.new("RGB",(2*(W*S+pad)+pad,H*S+pad*2+lh),"#0d0f14")
dd=ImageDraw.Draw(out)
for i,(n,im) in enumerate([("A++ 常态",a),("A++ 按下反馈",b)]):
    x=pad+i*(W*S+pad); out.paste(im.resize((W*S,H*S),Image.NEAREST),(x,pad+lh))
    dd.text((x,pad),n,font=f16,fill="#e8edf5")
out.save("tools/preview_menu_grid_v2.png")
print("saved")
