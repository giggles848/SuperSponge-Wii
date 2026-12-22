#!/usr/bin/env python3
"""Draws the fan-project notice and the quit prompt for the Wii build.

Lettering and the notice background come from your own copy of the game data,
so no game art is stored in this repository. Needs Pillow and NumPy.

    python3 make_screens.py <path to out/USA> <output folder>
"""
import os, re, struct, sys
import numpy as np
from PIL import Image

if len(sys.argv) != 3:
    sys.exit(__doc__)
R, OUT = os.path.join(sys.argv[1], ''), sys.argv[2]
HERE = os.path.dirname(os.path.abspath(__file__))
os.makedirs(OUT, exist_ok=True)

def dec(d):
    o=bytearray(); i=0; f=0
    while True:
        f>>=1
        if not f&0xff00: f=d[i]|0xff00; i+=1
        if not f&1: o.append(d[i]); i+=1; continue
        c=d[i]; i+=1
        if c>=0x60: off=0x100-c; n=2
        else:
            n=c>>4; off=((c&15)<<8)|d[i]; i+=1
            if off==0: break
            if n!=5: n+=3
            else: n=8+d[i]; i+=1
        for _ in range(n): o.append(o[-off])
    return bytes(o)
def img(p):
    raw=dec(open(p,'rb').read())
    a=np.frombuffer(raw[:512*256*2].ljust(512*256*2,b'\0'),'<u2').reshape(256,512)
    c=lambda s:(((a>>s)&31).astype(np.uint16)*255//31).astype(np.uint8)
    return Image.fromarray(np.dstack([c(0),c(5),c(10)])),len(raw)

d=open(R+'data/sprites/sprites.spr','rb').read()
n=struct.unpack_from('<H',d,0)[0]
hdr=[struct.unpack_from('<HHbbBBBBBB',d,16+i*12) for i in range(n)]
vram=d[16+n*12:]
ids={int(m[1]):int(m[2]) for m in re.finditer(r'#define\s+FRM__(\d+)\s+(\d+)',open(R+'include/Sprites.h').read())}
def glyph(c):
    tp,cl,xo,yo,w,h,u,v,rot,cy=hdr[ids[ord(c)]]
    cx=(cl&63)*16; cyy=cl>>6
    pal=[struct.unpack_from('<H',vram,cyy*512+(cx-768)*2+i*2)[0] for i in range(16)]
    g=Image.new('RGBA',(w,h))
    for j in range(h):
        for i in range(w):
            tu,tv=(u+i,v+j) if not rot else (u+j,v+w-1-i)
            b=vram[tv*512+((tp&15)-12)*128+tu//2]; t=(b>>4) if tu&1 else b&15
            p=pal[t]
            if p: g.putpixel((i,j),tuple(((p>>s)&31)*255//31 for s in (0,5,10))+(255,))
    return g,xo,yo,w
I=os.path.join(HERE,'icons')+os.sep
# name, file, frame macro, width, height, x nudge
T=[('2','Wii_2','FRM__BUTX',17,11,0),('1','Wii_1','FRM__BUTS',17,11,0),('A','Wii_A','FRM__BUTT',17,11,0),
   ('B','Wii_B','FRM__BUTC',17,11,0),('U','Wii_Dpad_Up','FRM__BUTU',13,9,2),('D','Wii_Dpad_Down','FRM__BUTD',13,9,2),
   ('L','Wii_Dpad_Left','FRM__BUTL',15,11,0),('R','Wii_Dpad_Right','FRM__BUTR',15,11,0)]
def small(f,w,h):
    im=Image.open(I+f+'.png').convert('RGBA'); im=im.crop(im.getbbox())
    return im.convert('RGBa').resize((w,h),Image.LANCZOS).convert('RGBA')
ims=[small(f,w,h) for _,f,_,w,h,_ in T]
op=[p[:3] for im in ims for p in im.getdata() if p[3]>=128]
src=Image.new('RGB',(len(op),1)); src.putdata(op)
q=src.quantize(15,method=Image.MEDIANCUT,kmeans=4)
pal=q.getpalette()[:45]; cols=[tuple(pal[i*3:i*3+3]) for i in range(len(pal)//3)]
def near(c): return min(range(len(cols)),key=lambda i:sum((a-b)**2 for a,b in zip(c,cols[i])))+1
idx=[[near(p[:3]) if p[3]>=128 else 0 for p in im.getdata()] for im in ims]
p15=[0]+[0x8000|((b>>3)<<10)|((g>>3)<<5)|(r>>3) for r,g,b in cols]
p15+=[0]*(16-len(p15))
def icon_rgba(k):
    w,h=T[k][3],T[k][4]; im=Image.new('RGBA',(w,h))
    im.putdata([tuple(((p15[i]>>s)&31)*255//31 for s in (0,5,10))+(255,) if i else (0,0,0,0) for i in idx[k]]); return im
ICON={'{':0,'}':1,'~':2,'|':3}
def width(s,sc): return sum(((4 if c==' ' else 17 if c in ICON else hdr[ids[ord(c)]][4])*sc)>>8 for c in s)
def text(im,s,cx,top,sc=256,tint=1.0):
    """top = y of the capital letters' top edge"""
    x=cx-width(s,sc)//2; base=top-((hdr[ids[ord('H')]][3]*sc)>>8)
    box=None
    for c in s:
        if c==' ': x+=(4*sc)>>8; continue
        if c in ICON:
            g=icon_rgba(ICON[c]); py=top+1
            im.paste(g,(x,py),g); bb=(x,py,x+17,py+11)
            box=bb if box is None else (min(box[0],bb[0]),min(box[1],bb[1]),max(box[2],bb[2]),max(box[3],bb[3]))
            x+=17; continue
        g,xo,yo,w=glyph(c)
        if sc!=256: g=g.resize(((g.width*sc)>>8,(g.height*sc)>>8),Image.NEAREST)
        if tint!=1.0:
            r,gg,b,a=g.split(); g=Image.merge('RGBA',[ch.point(lambda v:int(v*tint)) for ch in (r,gg,b)]+[a])
        px,py=x+((xo*sc)>>8),base+((yo*sc)>>8)
        im.paste(g,(px,py),g)
        bb=(px,py,px+g.width,py+g.height)
        box=bb if box is None else (min(box[0],bb[0]),min(box[1],bb[1]),max(box[2],bb[2]),max(box[3],bb[3]))
        x+=(w*sc)>>8
    return box
def rect(im,box,col,a=255):
    l=Image.new('RGBA',(box[2]-box[0],box[3]-box[1]),col+(a,)); im.alpha_composite(l,(box[0],box[1]))
def panel(im,box):
    l,t,r,b=box
    rect(im,(l-4,t-4,r+4,b+4),(96,40,0))
    rect(im,(l-2,t-2,r+2,b+2),(255,196,32))
    rect(im,box,(40,22,8),232)
A=os.path.join(R,'data','')
# disclaimer
def wrap(t,maxw):
    def greedy(m):
        out=[];cur=''
        for w in t.split():
            n=(cur+' '+w).strip()
            if cur and width(n,256)>m: out.append(cur); cur=w
            else: cur=n
        return out+[cur]
    n=len(greedy(maxw)); m=maxw
    while m>60 and len(greedy(m-2))==n: m-=2
    return greedy(m)
def layout(blocks,draw=None):
    y=0; items=[]
    for t,sc,gap in blocks:
        y+=gap
        for ln in ([t] if sc!=256 else wrap(t,396)):
            items.append((ln,y,sc)); y+=(15*sc)>>8
    return items
B=[("Unofficial Fan Project",370,0),
 ("This is a free, fan-made port for the Nintendo Wii.",256,9),
 ("It is not affiliated with or endorsed by Nickelodeon, THQ, Climax or Nintendo.",256,8),
 ("SpongeBob SquarePants and its characters belong to their respective owners.",256,8),
 ("Press { to continue",256,13)]
P=(32,20,480,236)
items=layout(B)
tmp=Image.new('RGBA',(512,512))
bx=[text(tmp,l,256,100+y,sc) for l,y,sc in items]
top=min(b[1] for b in bx); bot=max(b[3] for b in bx)
shift=(P[1]+P[3]-(bot-top))//2-top
im=img(A+'loadingscreens/pineapple.gfx')[0].convert('RGBA'); panel(im,P)
for l,y,sc in items:
    text(im,l,256,100+y+shift,sc)
open(os.path.join(OUT,'notice.img'),'wb').write(im.tobytes())
# quit popup
for choice,fn in ((0,'quit_no'),(1,'quit_yes')):
    im=Image.new('RGBA',(512,256))
    P=(80,55,432,200); panel(im,P)
    text(im,"Return to the Wii Menu?",256,70,320)
    text(im,"Progress since your last save",256,99)
    text(im,"will be lost.",256,115)
    for label,bx,sel in (("No",(160,137,240,159),choice==0),("Yes",(272,137,352,159),choice==1)):
        if sel:
            rect(im,(bx[0]-2,bx[1]-2,bx[2]+2,bx[3]+2),(255,255,255)); rect(im,bx,(232,112,16))
        else: rect(im,bx,(88,56,32))
        text(im,label,(bx[0]+bx[2])//2,bx[1]+5,256,1.0 if sel else .7)
    text(im,"{ Choose    } Go back",256,173,256,.8)
    open(os.path.join(OUT,fn+'.img'),'wb').write(im.tobytes())
