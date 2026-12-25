#!/bin/sh
# Prueft den Vergleich von Wochenplan und Kalender (main/timetable.c). Braucht nur gcc
set -e
cd "$(dirname "$0")"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
: > "$OUT/esp_attr.h"
gcc -std=gnu17 -Wall -Wextra -Wno-format-truncation -g -fsanitize=address,undefined -DHOST_TEST -DEXT_RAM_BSS_ATTR= -I"$OUT" -I../main stundenplan.c ../main/timetable.c ../main/ical.c ../main/lang.c -lm -o "$OUT/test"
"$OUT/test"
