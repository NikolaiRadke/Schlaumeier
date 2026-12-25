#!/bin/sh
# Prueft die Todo-Listen pro Person (main/todo.c). Braucht gcc und cJSON (libcjson-dev),
# oder den Ordner mit cJSON.c in CJSON, zum Beispiel $IDF_PATH/components/json/cJSON
set -e
cd "$(dirname "$0")"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
if [ -n "$CJSON" ]; then LIB="-I$CJSON $CJSON/cJSON.c"; else LIB="-I/usr/include/cjson"; END=-lcjson; fi
gcc -std=gnu17 -Wall -Wextra -g -fsanitize=address,undefined -DHOST_TEST -I../main todo.c ../main/todo.c $LIB $END -lm -o "$OUT/test"
"$OUT/test"
