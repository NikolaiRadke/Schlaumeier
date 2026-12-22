# Banner fuer das README: Logo-Figur und Schriftzug, als SVG mit Pfaden (keine Schrift noetig).
# Aufruf im Ordner tools/logo: python3 banner.py LilitaOne-Regular.ttf ../../logo/banner.svg
# Braucht fonttools und die Schrift "Lilita One" (SIL OFL, github.com/google/fonts).
import math, sys
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen

FONT, OUT = sys.argv[1], sys.argv[2]
BLACK, WHITE, TEAL, TEAL_D, YELLOW, PALE = '#0b0f10', '#ffffff', '#2bb5a0', '#1f8a7d', '#ffc83d', '#dff4f0'
W, H = 1540, 350

font = TTFont(FONT); gs = font.getGlyphSet(); cmap = font.getBestCmap(); upm = font['head'].unitsPerEm

def lettering(text, x, base, size, skew=0.16, rise=-0.105, track=-2):
    """Ein Pfad pro Buchstabe: kursiv, ansteigend, leicht verschieden gross."""
    s = size / upm; out = []; x0 = x
    for i, ch in enumerate(text):
        g = gs[cmap[ord(ch)]]; k = s
        y = base + rise * (x - x0)
        a = math.atan(rise)
        c, d = math.cos(a), math.sin(a)
        # Reihenfolge: skalieren+spiegeln, scheren, drehen, verschieben
        m = (k*c, k*d, k*(skew*c + d), k*(skew*d - c), x, y)
        pen = SVGPathPen(gs, ntos=lambda v: f'{v:.1f}'.rstrip('0').rstrip('.')); g.draw(TransformPen(pen, m))
        out.append(pen.getCommands()); x += g.width * k * c + track
    return out, x

letters, xend = lettering('Schlaumeier', 408, 285, 211)
n = len('Schlau')
o = []
o.append(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" role="img" aria-label="Schlaumeier">')
o.append('<defs>' + ''.join(f'<clipPath id="c{i}"><path d="{p}"/></clipPath>' for i, p in enumerate(letters)) + '</defs>')
# Schwung hinter der Schrift
o.append(f'<path d="M392 338 C 640 258, 1080 218, 1490 262 C 1100 254, 700 294, 392 338 Z" fill="{TEAL_D}" stroke="{TEAL_D}" stroke-width="6" stroke-linejoin="round"/>')
allp = ' '.join(letters)
o.append(f'<path d="{allp}" fill="{WHITE}" stroke="{WHITE}" stroke-width="54" stroke-linejoin="round"/>')
o.append(f'<path d="{allp}" fill="{BLACK}" stroke="{BLACK}" stroke-width="40" stroke-linejoin="round"/>')
for i, p in enumerate(letters):
    fill, shade, light = (WHITE, '#d9e0e2', WHITE) if i < n else (TEAL, TEAL_D, '#5fd3c1')
    o.append(f'<g clip-path="url(#c{i})"><path d="{p}" fill="{shade}"/>'
             f'<path d="{p}" fill="{light}" transform="translate(-3 -4)"/>'
             f'<path d="{p}" fill="{fill}" transform="translate(-1 0)" clip-path="url(#c{i})" opacity=".85"/></g>')
# Figur: das Logo, bunt
S = 2.5; ox, oy = 172 - 100*S, 36 - 10*S
X = lambda v: f'{v*S+ox:.1f}'; Y = lambda v: f'{v*S+oy:.1f}'
o.append(f'<circle cx="172" cy="180" r="140" fill="{PALE}"/>')
o.append(f'<g fill="{WHITE}" stroke="{WHITE}" stroke-width="22" stroke-linejoin="round"><rect x="{X(56)}" y="{Y(40)}" width="{88*S:.1f}" height="{78*S:.1f}" rx="{14*S:.1f}"/>'
         f'<path d="M{X(100)} {Y(10)} L{X(150)} {Y(26)} L{X(100)} {Y(42)} L{X(50)} {Y(26)} Z"/><path d="M{X(149)} {Y(29)} V{Y(54)}"/></g>')
o.append(f'<rect x="{X(56)}" y="{Y(40)}" width="{88*S:.1f}" height="{78*S:.1f}" rx="{14*S:.1f}" fill="{WHITE}" stroke="{BLACK}" stroke-width="{3.4*S:.1f}"/>')
for sx in (-1, 1):
    x = 100 + sx*20
    o.append(f'<circle cx="{X(x)}" cy="{Y(72)}" r="{6.5*S:.1f}" fill="{BLACK}"/><circle cx="{X(x+2.5)}" cy="{Y(69.5)}" r="{1.8*S:.1f}" fill="{WHITE}"/>')
    o.append(f'<ellipse cx="{X(100+sx*31)}" cy="{Y(86)}" rx="{5.5*S:.1f}" ry="{4*S:.1f}" fill="#f7a8b4"/>')
o.append(f'<path d="M{X(87)} {Y(95)} C {X(92)} {Y(101)}, {X(109)} {Y(101)}, {X(115)} {Y(93)} L {X(119.5)} {Y(89)}" fill="none" stroke="{BLACK}" stroke-width="{3.2*S:.1f}" stroke-linecap="round" stroke-linejoin="round"/>')
o.append(f'<path d="M{X(74)} {Y(28)} H{X(126)} V{Y(44)} H{X(74)} Z" fill="{TEAL_D}" stroke="{BLACK}" stroke-width="{2.4*S:.1f}" stroke-linejoin="round"/>')
o.append(f'<path d="M{X(100)} {Y(10)} L{X(150)} {Y(26)} L{X(100)} {Y(42)} L{X(50)} {Y(26)} Z" fill="{TEAL}" stroke="{BLACK}" stroke-width="{2.4*S:.1f}" stroke-linejoin="round"/>')
o.append(f'<path d="M{X(100)} {Y(26)} L{X(147.5)} {Y(29)} L{X(149)} {Y(49)}" fill="none" stroke="{BLACK}" stroke-width="{3.6*S:.1f}" stroke-linecap="round" stroke-linejoin="round"/>')
o.append(f'<path d="M{X(100)} {Y(26)} L{X(147.5)} {Y(29)} L{X(149)} {Y(49)}" fill="none" stroke="{YELLOW}" stroke-width="{1.7*S:.1f}" stroke-linecap="round" stroke-linejoin="round"/>')
o.append(f'<ellipse cx="{X(100)}" cy="{Y(26)}" rx="{3.2*S:.1f}" ry="{2.6*S:.1f}" fill="{YELLOW}" stroke="{BLACK}" stroke-width="{1.2*S:.1f}"/>')
o.append(f'<ellipse cx="{X(149)}" cy="{Y(53)}" rx="{4.2*S:.1f}" ry="{5.2*S:.1f}" fill="{YELLOW}" stroke="{BLACK}" stroke-width="{1.6*S:.1f}"/>')
# Kleine Symbole rechts: Sprechblase, Schallwellen
o.append(f'<g transform="translate(6 0)" fill="none" stroke="{TEAL_D}" stroke-width="7" stroke-linecap="round"><path d="M318 160 q14 22 0 44"/><path d="M335 146 q24 36 0 72"/></g>')
o.append(f'<path transform="translate(6 -10)" d="M322 26 h44 a14 14 0 0 1 14 14 v24 a14 14 0 0 1 -14 14 h-24 l-16 15 v-15 h-4 a14 14 0 0 1 -14 -14 v-24 a14 14 0 0 1 14 -14 z" fill="{TEAL_D}"/>'
         f'<g transform="translate(6 -10)"><path d="M335 44 q1 -9 10 -9 q10 0 10 8 q0 6 -7 9 q-3 2 -3 5" fill="none" stroke="{WHITE}" stroke-width="5" stroke-linecap="round"/><circle cx="345" cy="68" r="3.4" fill="{WHITE}"/></g>')
o.append('</svg>')
open(OUT, 'w').write('\n'.join(o) + '\n'); print('Schrift endet bei', round(xend))
