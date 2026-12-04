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
    elif k==3:
        import math
        d.ellipse([x+7,y+7,x+21,y+21],outline=c,width=2)
        for ang in range(0,360,45):
            a=math.radians(ang)
            d.line([(x+14+int(11*math.cos(a)),y+14+int(11*math.sin(a))),
                    (x+14+int(14*math.cos(a)),y+14+int(14*math.sin(a)))],fill=c,width=2)
    else:
        d.rounded_rectangle([x+4,y+2,x+24,y+26],radius=5,outline=c,width=2)
        d.ellipse([x+11,y+7,x+17,y+13],fill=c)
        d.ellipse([x+9,y+17,x+13,y+21],fill=c); d.ellipse([x+15,y+17,x+19,y+21],fill=c)

def rows_menu(items, sel):
    im=Image.new("RGB",(W,H),"#000"); d=ImageDraw.Draw(im); topbar(d)
    for i,(k,name) in enumerate(items):
        y=30+i*62; x=4; w=127; h=56; s=(i==sel)
        if s:
            d.rounded_rectangle([x,y,x+w,y+h],radius=12,outline="#F8A400",width=2)
            d.rounded_rectangle([x+5,y+5,x+w-5,y+9],radius=2,fill="#F8A400")
        else:
            d.rounded_rectangle([x,y,x+w,y+h],radius=12,outline="#18212D")
        icon(d,k,x+14,y+14,"#F8A400" if s else "#8A96A8")
        d.text((x+56,y+18),name,font=f16,fill="#fff" if s else "#C2CCDA")
    d.line([(0,214),(W,214)],fill="#10161F")
    d.text((8,218),"A 进入",font=f13,fill="#C8D2E0")
    tw=d.textlength("B 换项",font=f13); d.text((W-8-tw,218),"B 换项",font=f13,fill="#6A7484")
    return im

def grid_menu(items, sel, page):
    im=Image.new("RGB",(W,H),"#000"); d=ImageDraw.Draw(im); topbar(d)
    for k in range(4):
        idx=page*4+k
        if idx>=len(items): continue
        x=4+(k%2)*66; y=30+(k//2)*88; w,h=61,84; s=(idx==sel)
        if s:
            d.rounded_rectangle([x,y,x+w,y+h],radius=12,outline="#F8A400",width=2)
            d.rounded_rectangle([x+5,y+5,x+w-5,y+9],radius=2,fill="#F8A400")
        else:
            d.rounded_rectangle([x,y,x+w,y+h],radius=12,outline="#18212D")
        icon(d,items[idx][0],x+16,y+12,"#F8A400" if s else "#8A96A8")
        tw=d.textlength(items[idx][1],font=f16)
        d.text((x+(w-tw)/2,y+52),items[idx][1],font=f16,fill="#fff" if s else "#C2CCDA")
    pages=(len(items)+3)//4
    for p in range(pages):
        total=pages*10-4; x0=(W-total)//2
        d.ellipse([x0+p*10,200,x0+p*10+4,204],fill="#F8A400" if p==page else "#2A3442")
    d.line([(0,214),(W,214)],fill="#10161F")
    d.text((8,218),"A 进入",font=f13,fill="#C8D2E0")
    tw=d.textlength("B 换项",font=f13); d.text((W-8-tw,218),"B 换项",font=f13,fill="#6A7484")
    return im

a=rows_menu([(0,"骰子喝酒"),(1,"收音机"),(2,"工具包")],1)
b=grid_menu([(0,"骰子"),(1,"收音机"),(2,"工具"),(3,"天气"),(4,"遥控"),(3,"记账")],5,1)
pad=18; lh=26
out=Image.new("RGB",(2*(W*S+pad)+pad,H*S+pad*2+lh),"#0d0f14")
dd=ImageDraw.Draw(out)
for i,(n,im) in enumerate([("当前 3 项（无副标题）",a),("以后 6 项：自动分页",b)]):
    x=pad+i*(W*S+pad); out.paste(im.resize((W*S,H*S),Image.NEAREST),(x,pad+lh))
    dd.text((x,pad),n,font=f16,fill="#e8edf5")
out.save("tools/preview_menu_final.png")
print("saved")
