#!/bin/sh
# Zeichnet die Bildschirme mit dem echten ui.c am Rechner und baut daraus Bilder und Anleitung.
# Braucht gcc, Python mit Pillow und Chrome oder Chromium.
set -e
cd "$(dirname "$0")"
M=../../main
mkdir -p out
gcc -w -Istub -I$M bildschirme.c $M/ui.c $M/gfx.c $M/fonts.c $M/lang.c $M/logo.c -lm -o out/bildschirme
./out/bildschirme
python3 mkimg.py
"${CHROME:-google-chrome}" --headless --no-sandbox --no-pdf-header-footer \
  --print-to-pdf=../Schlaumeier-Anleitung.pdf "file://$PWD/anleitung.html"
