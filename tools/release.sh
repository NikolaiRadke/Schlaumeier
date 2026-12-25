#!/bin/sh
# Baut die fertige Firmware fuer die Einrichtungsseite und legt sie nach firmware/.
# Aufruf in einer ESP-IDF-Umgebung (5.5): tools/release.sh
# Die Versionsnummer steht in version.txt. Vorher hochzaehlen, sonst meldet die Seite kein Update.
set -e
cd "$(dirname "$0")/.."
B=build-release
idf.py -B "$B" -D SDKCONFIG="$B/sdkconfig" -D IDF_TARGET=esp32s3 build
python3 - "$B" "$(date +%Y-%m-%d)" "$(cat version.txt)" <<'PY'
import hashlib, json, pathlib, shutil, sys
build, date, release = pathlib.Path(sys.argv[1]), sys.argv[2], sys.argv[3]
out = pathlib.Path("firmware")
out.mkdir(exist_ok=True)
args = json.loads((build / "flasher_args.json").read_text())
parts = []
for off, name in sorted(args["flash_files"].items(), key=lambda x: int(x[0], 16)):
    src = build / name
    shutil.copyfile(src, out / src.name)
    data = src.read_bytes()
    parts.append({"file": src.name, "offset": int(off, 16), "size": len(data), "sha256": hashlib.sha256(data).hexdigest()})
# "ota" ist UPDATE_LAYOUT aus main/update.h: nur bei gleicher Zahl geht das Update ueber WLAN
# "version" ist das Datum: so lesen es die ersten Einrichtungsseiten
manifest = {"version": date, "release": release, "chip": "ESP32-S3", "flash_mb": 8, "ota": 1, "parts": parts}
(out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
print(json.dumps(manifest, indent=2))
PY
