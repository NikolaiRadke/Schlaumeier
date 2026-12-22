#!/usr/bin/env python3
"""Erzeugt main/fonts.c aus TTF-Schriften (Latin-1, 1 Bit pro Pixel).

Aufruf: python3 tools/gen_font.py
Braucht Pillow und die DejaVu-Schriften (Pfade unten anpassen).
"""
from PIL import Image, ImageDraw, ImageFont
import os

DEJAVU = "/usr/share/fonts/truetype/dejavu/"
FONTS = [
    ("font_text", DEJAVU + "DejaVuSans.ttf", 15),
    ("font_small", DEJAVU + "DejaVuSans.ttf", 12),
    ("font_title", DEJAVU + "DejaVuSans-Bold.ttf", 20),
    ("font_big", DEJAVU + "DejaVuSans-Bold.ttf", 44),
]
FIRST, LAST = 32, 255


def render(name, path, size):
    font = ImageFont.truetype(path, size)
    ascent, descent = font.getmetrics()
    height = ascent + descent
    glyphs, bitmap = [], bytearray()
    for code in range(FIRST, LAST + 1):
        ch = bytes([code]).decode("latin-1")
        if 127 <= code < 160:
            ch = "?"
        adv = int(round(font.getlength(ch)))
        w = max(adv, 1)
        img = Image.new("1", (w, height), 0)
        ImageDraw.Draw(img).text((0, 0), ch, font=font, fill=1)
        offset = len(bitmap)
        row_bytes = (w + 7) // 8
        for y in range(height):
            row = bytearray(row_bytes)
            for x in range(w):
                if img.getpixel((x, y)):
                    row[x >> 3] |= 0x80 >> (x & 7)
            bitmap += row
        glyphs.append((offset, w))
    out = [f"static const uint8_t {name}_bitmap[] = {{"]
    for i in range(0, len(bitmap), 24):
        out.append("    " + ",".join(f"0x{b:02x}" for b in bitmap[i:i + 24]) + ",")
    out.append("};")
    out.append(f"static const font_glyph_t {name}_glyphs[] = {{")
    for off, w in glyphs:
        out.append(f"    {{{off}, {w}}},")
    out.append("};")
    out.append(f"const font_t {name} = {{ {height}, {ascent}, {FIRST}, {LAST}, {name}_glyphs, {name}_bitmap }};")
    return "\n".join(out)


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    target = os.path.join(here, "..", "main", "fonts.c")
    parts = ["// Automatisch erzeugt von tools/gen_font.py - nicht von Hand bearbeiten.",
             "// Schrift: DejaVu Sans (Bitstream Vera License / Public Domain)",
             '#include "fonts.h"', ""]
    for name, path, size in FONTS:
        parts.append(render(name, path, size))
        parts.append("")
    with open(target, "w") as f:
        f.write("\n".join(parts))
    print("geschrieben:", os.path.normpath(target))


if __name__ == "__main__":
    main()
