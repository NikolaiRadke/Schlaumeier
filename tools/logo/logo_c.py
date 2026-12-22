# Logo (Doktorhut) fuer das Display (logo.c/.h) und GitHub (PNGs).
# Aufruf im Ordner tools/logo: python3 logo_c.py  (braucht Pillow)
import math, sys
from PIL import Image, ImageDraw, ImageFont
import os
FONT=os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../doku/quelle/fonts/Nunito.ttf')
BX0,BY0,BX1,BY1 = 47,8,155,120   # Umriss des Logos im 200er-Raster

def draw(d, S, ox=0, oy=0, ink=0, bg=255):
    T=lambda x,y: ((x-BX0)*S+ox, (y-BY0)*S+oy)
    P=lambda *a: [c for i in range(0,len(a),2) for c in T(a[i],a[i+1])]
    L=lambda w: max(1,int(round(w*S)))
    def stroke(pts, w, col=ink):
        # dicke Linie mit runden Enden und Ecken
        r=w*S/2
        for (x0,y0),(x1,y1) in zip(pts,pts[1:]):
            n=max(1,int(math.hypot(x1-x0,y1-y0)*S/max(1,r/10)))
            for k in range(n+1):
                x,y=T(x0+(x1-x0)*k/n, y0+(y1-y0)*k/n)
                d.ellipse((x-r,y-r,x+r,y+r), fill=col)
    cx,cy=100,74
    # Kopf
    d.rounded_rectangle(P(56,40,144,118), radius=14*S, outline=ink, width=L(3.2))
    # Augen mit Glanzpunkt
    for sx in (-1,1):
        x=cx+sx*20; r=6.5
        d.ellipse(P(x-r,cy-2-r,x+r,cy-2+r), fill=ink)
        d.ellipse(P(x+1,cy-2-4,x+4,cy-2-1), fill=bg)
    # schiefes Grinsen: Bogen, rechts kleiner Haken nach oben
    ex,ey,rx,ry=cx+1,cy+16,15,9
    arc=[(ex+rx*math.cos(math.radians(a)), ey+ry*math.sin(math.radians(a))) for a in range(150,14,-4)]
    hx,hy=arc[-1]
    stroke(arc+[(hx+4.5,hy-4)], 3.0)
    # Doktorhut
    d.polygon(P(100,10,150,26,100,42,50,26), fill=ink)
    d.rectangle(P(74,30,126,44), fill=ink)
    d.ellipse(P(97,23.5,103,28.5), fill=bg)          # Knopf oben
    stroke([(148,26.5),(149,49)], 2.2)                # Kordel an der rechten Ecke
    d.ellipse(P(145,48,153,57), fill=ink)             # Quaste

def logo(S, size=None, ink=0, bg=255, mode='L'):
    W,H=(BX1-BX0)*S,(BY1-BY0)*S
    im=Image.new('L',(W,H),bg); draw(ImageDraw.Draw(im),S,ink=ink,bg=bg)
    return im

# 1) Display-Bitmap, 1 Bit
SC=0.93
w,h=round((BX1-BX0)*SC), round((BY1-BY0)*SC)
big=logo(8)
bm=big.resize((w,h),Image.LANCZOS).point(lambda v: 0 if v<140 else 255).convert('1')
bm.save('logo_display.png')
rowb=(w+7)//8
data=[]
for y in range(h):
    for bx in range(rowb):
        b=0
        for k in range(8):
            x=bx*8+k
            if x<w and bm.getpixel((x,y))==0: b|=0x80>>k
        data.append(b)
with open('logo.c','w') as f:
    f.write('// Logo (Doktorhut), 1 Bit, Zeilen MSB zuerst, 1 = schwarz. Erzeugt mit tools/logo/logo_c.py\n#include "logo.h"\n\n')
    f.write(f'const uint8_t logo_bits[{len(data)}] = {{\n')
    for i in range(0,len(data),16): f.write('    '+', '.join(f'0x{v:02X}' for v in data[i:i+16])+',\n')
    f.write('};\n')
with open('logo.h','w') as f:
    f.write(f'#pragma once\n#include <stdint.h>\n\n#define LOGO_W {w}\n#define LOGO_H {h}\nextern const uint8_t logo_bits[{len(data)}];\n')
print('display logo', w, h, len(data))

# 2) GitHub: grosses Logo, weiss und transparent, mit Schriftzug
def hires(px):
    S=40; im=logo(S)
    W,H=im.size; side=max(W,H); pad=int(side*0.08)
    can=Image.new('L',(side+2*pad,side+2*pad),255); can.paste(im,((side+2*pad-W)//2,(side+2*pad-H)//2))
    return can.resize((px,px),Image.LANCZOS)
g=hires(1024)
g.convert('RGB').save('schlaumeier-logo.png')
alpha=g.point(lambda v:255-v)
t=Image.new('RGBA',g.size,(0,0,0,0)); t.putalpha(alpha); t.save('schlaumeier-logo-transparent.png')
# hell auf dunkel (fuer dunkle Seiten)
w2=Image.new('RGBA',g.size,(255,255,255,0)); w2.putalpha(alpha); w2.save('schlaumeier-logo-hell.png')
# Logo mit Schriftzug
ft=ImageFont.truetype(FONT,190); ft.set_variation_by_axes([850])
lg=hires(760)
txt="Schlaumeier"; dd=ImageDraw.Draw(lg); bb=dd.textbbox((0,0),txt,font=ft)
tw=bb[2]-bb[0]
can=Image.new('L',(max(lg.width,tw)+160, lg.height+bb[3]-bb[1]+120),255)
can.paste(lg,((can.width-lg.width)//2,0))
ImageDraw.Draw(can).text(((can.width-tw)//2-bb[0], lg.height-30-bb[1]), txt, font=ft, fill=0)
can.convert('RGB').save('schlaumeier-logo-name.png')
print('ok')
