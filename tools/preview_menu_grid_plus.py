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
    d.rounded_rectangle([110,5,126,14],radius=3,outline="#8a96a8")
    d.rectangle([127,8,128,11],fill="#8a96a8"); d.rectangle([112,7,124,12],fill="#101820")
    d.rectangle([112,7,112+int(13*0.88)-1,12],fill="#39e75f")
    px(d,88,7,"88%","#c8d2e0",1)
def icon(d,k,x,y,c):
    if k==0:
        d.rounded_rectangle([x,y,x+26,y+26],radius=6,outline=c,width=2)
        for dx,dy in [(7,7),(19,19),(13,13)]: d.ellipse([x+dx-2,y+dy-2,x+dx+2,y+dy+2],fill=c)
    elif k==1:
        d.rounded_rectangle([x+9,y,x+17,y+16],radius=4,outline=c,width=2)
        d.arc([x+3,y+8,x+23,y+24],0,180,fill=c,width=2)
        d.line([(x+13,y+24),(x+13,y+27)],fill=c,width=2); d.line([(x+8,y+27),(x+18,y+27)],fill=c,width=2)
    elif k==2:
        d.ellipse([x+3,y+10,x+9,y+16],fill=c)
        d.arc([x+1,y+4,x+17,y+22],300,60,fill=c,width=2)
        d.arc([x-2,y+0,x+22,y+26],300,60,fill="#6a7484",width=2)
    else:
        d.line([(x,y+7),(x+26,y+7)],fill=c,width=2); d.ellipse([x+5,y+4,x+11,y+10],fill=c)
        d.line([(x,y+20),(x+26,y+20)],fill=c,width=2); d.ellipse([x+15,y+17,x+21,y+23],fill=c)

im=Image.new("RGB",(W,H),"#000000"); d=ImageDraw.Draw(im); topbar(d)
names=["骰子","语音","收音机","工具"]; subs=["4 人","麦克风","WiFi","秒表"]
dots=["#39e75f","#40c4ff","#39e75f",None]; sel=2
for i in range(4):
    x=4+(i%2)*66; y=30+(i//2)*90; w,h=61,86
    if i==sel:
        d.rounded_rectangle([x,y,x+w,y+h],radius=12,fill="#151C26",outline="#f8a400",width=2)
        d.rounded_rectangle([x+2,y+2,x+w-2,y+h-2],radius=10,outline="#4a3210")
    else:
        d.rounded_rectangle([x,y,x+w,y+h],radius=12,fill="#0A0F16",outline="#1E2836")
    ic="#f8a400" if i==sel else "#9aa3b2"
    icon(d,i,x+18,y+11,ic)
    tw=d.textlength(names[i],font=f16); d.text((x+(w-tw)/2,y+47),names[i],font=f16,fill="#ffffff" if i==sel else "#c8c8c8")
    tw=d.textlength(subs[i],font=f13); d.text((x+(w-tw)/2,y+65),subs[i],font=f13,fill="#f8a400" if i==sel else "#556070")
    if dots[i]:
        d.ellipse([x+w-11,y+9,x+w-5,y+15],fill=dots[i])
d.text((8,220),"B 换项    A 进入","#6a7484")
# 字体颜色补丁：上面 d.text 参数顺序错了，重画底部
d.rectangle([0,214,W,240],fill="#000000")
d.text((8,216),"B 换项    A 进入",font=f13,fill="#6a7484")
im.save("tools/preview_menu_grid_plus.png")
big=im.resize((W*S,H*S),Image.NEAREST); big.save("tools/preview_menu_grid_plus_big.png")
print("saved")
