from PIL import Image, ImageDraw, ImageFont
import glob, os
INK=(40,40,44); PAPER=(236,234,226)
# Macht aus den Bildschirmen (out/*.pbm) die Bilder fuer Anleitung und README. Aufruf ueber bauen.sh
SRC='out/'
def epaper(pbm, scale=3):
    im=Image.open(pbm).convert('L').resize((200*scale,200*scale),Image.NEAREST)
    rgb=Image.new('RGB',im.size,PAPER); ink=Image.new('RGB',im.size,INK)
    rgb.paste(ink,mask=im.point(lambda v:255 if v<128 else 0)); return rgb
def framed(pbm, scale=3, pad=18):
    s=epaper(pbm,scale); W=s.width+2*pad; H=s.height+2*pad
    f=Image.new('RGBA',(W,H),(0,0,0,0)); d=ImageDraw.Draw(f)
    d.rounded_rectangle([0,0,W-1,H-1],radius=28,fill=(250,250,250),outline=(70,70,75),width=5)
    f.paste(s,(pad,pad)); return f
for p in glob.glob(SRC+'*.pbm'):          # <sprache>-<bild>.pbm oder readme-<bild>.pbm
    l,n=os.path.basename(p)[:-4].split('-',1)
    if l=='readme': framed(p,2,12).save('../bilder/'+n+'.png')
    else:
        os.makedirs('img/'+l,exist_ok=True); framed(p).save('img/'+l+'/'+n+'.png')
f=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',34)
def geraet(l):
    scr=epaper(SRC+l+'-idle.pbm',3).resize((500,500),Image.LANCZOS)
    W,H=900,820; im=Image.new('RGBA',(W,H),(0,0,0,0)); d=ImageDraw.Draw(im)
    bx0,by0,bx1,by1=150,60,750,760
    for y,col in ((250,(76,175,80)),(420,(229,57,53))):
        d.rounded_rectangle([bx1-10,y,bx1+34,y+90],radius=14,fill=col,outline=(50,50,50),width=4)
    d.rounded_rectangle([bx0,by0,bx1,by1],radius=70,fill=(245,245,245),outline=(60,60,65),width=8)
    d.rounded_rectangle([bx0+50,by0+50,bx1-50,by0+50+scr.height],radius=16,fill=PAPER)
    im.paste(scr,(bx0+(600-scr.width)//2, by0+50))
    for i in range(7):
        d.ellipse([bx0+215+i*26,by1-65,bx0+229+i*26,by1-51],fill=(90,90,95))
    d.line([bx1+40,295,820,250],fill=(76,175,80),width=5); d.text((790,200),"1",font=f,fill=(76,175,80))
    d.line([bx1+40,465,820,470],fill=(229,57,53),width=5); d.text((790,480),"2",font=f,fill=(229,57,53))
    im.save('img/'+l+'/geraet.png')
for l in ('de','en','es','fr','it'): geraet(l)
print('ok')
