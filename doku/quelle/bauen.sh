#!/bin/sh
# Zeichnet die Bildschirme mit dem echten ui.c am Rechner und baut daraus die Bilder und die
# Anleitung in allen Sprachen. Texte: texte/<sprache>.txt, Aufbau: anleitung.html
# Braucht gcc, Python mit Pillow und Chrome oder Chromium.
set -e
cd "$(dirname "$0")"
M=../../main
mkdir -p out
rm -f out/*.pbm
gcc -w -Istub -I$M bildschirme.c $M/ui.c $M/gfx.c $M/fonts.c $M/lang.c $M/logo.c -lm -o out/bildschirme
./out/bildschirme
python3 mkimg.py
python3 anleitung.py
pdf() {
  "${CHROME:-google-chrome}" --headless --no-sandbox --no-pdf-header-footer \
    --print-to-pdf="../$2" "file://$PWD/out/anleitung-$1.html"
}
pdf de Schlaumeier-Anleitung.pdf
pdf en Schlaumeier-Manual-EN.pdf
pdf es Schlaumeier-Manual-ES.pdf
pdf fr Schlaumeier-Manuel-FR.pdf
pdf it Schlaumeier-Manuale-IT.pdf
