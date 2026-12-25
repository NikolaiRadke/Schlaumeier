#!/bin/sh
# Prueft die Adressen und Keys eigener Anbieter (main/own.c). Braucht nur gcc
set -e
cd "$(dirname "$0")"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
gcc -std=gnu17 -Wall -Wextra -Wno-format-truncation -g -fsanitize=address,undefined -DHOST_TEST -I../main eigen.c ../main/own.c -o "$OUT/test"
"$OUT/test"
