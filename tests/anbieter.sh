#!/bin/sh
# Prueft anbieter.json so, wie der Schlaumeier sie liest. Braucht gcc und cJSON (libcjson-dev),
# oder den Ordner mit cJSON.c in CJSON, zum Beispiel $IDF_PATH/components/json/cJSON
set -e
cd "$(dirname "$0")"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
if [ -n "$CJSON" ]; then LIB="-I$CJSON $CJSON/cJSON.c"; else LIB="-I/usr/include/cjson"; END=-lcjson; fi
gcc -std=gnu17 -Wall -Wextra -Wno-format-truncation -g -fsanitize=address,undefined -DHOST_TEST -I../main anbieter.c ../main/api.c $LIB $END -lm -o "$OUT/test"
"$OUT/test" ../anbieter.json anbieter-test.json 2> "$OUT/log" || { grep -v gekuerzt "$OUT/log"; exit 1; }
