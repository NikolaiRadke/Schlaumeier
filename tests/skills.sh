#!/bin/sh
# Prueft Uhrzeiten und Daten der Skills (main/plan.c, main/data.c, main/ical.c). Braucht gcc und cJSON (libcjson-dev),
# oder den Ordner mit cJSON.c in CJSON, zum Beispiel $IDF_PATH/components/json/cJSON
set -e
cd "$(dirname "$0")"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
if [ -n "$CJSON" ]; then LIB="-I$CJSON $CJSON/cJSON.c"; else LIB="-I/usr/include/cjson"; END=-lcjson; fi
gcc -std=gnu17 -Wall -Wextra -g -fsanitize=address,undefined -DHOST_TEST -I../main skills.c ../main/plan.c ../main/data.c ../main/ical.c $LIB $END -lm -o "$OUT/test"
"$OUT/test"
