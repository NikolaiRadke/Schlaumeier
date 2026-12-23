#!/bin/sh
# Baut die fertige Firmware fuer die Einrichtungsseite und legt sie nach firmware/.
# Aufruf in einer ESP-IDF-Umgebung (5.5): tools/release.sh [Version, sonst das Datum]
set -e
cd "$(dirname "$0")/.."
B=build-release
idf.py -B "$B" -D SDKCONFIG="$B/sdkconfig" -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.release" \
  -D IDF_TARGET=esp32s3 build
grep -q "SCHLAUMEIER_EIGENES_WAKEWORD is not set" "$B/sdkconfig" || { echo "Fehler: mww.cc waere enthalten"; exit 1; }
python3 - "$B" "${1:-$(date +%Y-%m-%d)}" <<'PY'
import hashlib, json, pathlib, shutil, sys
build, version = pathlib.Path(sys.argv[1]), sys.argv[2]
out = pathlib.Path("firmware")
out.mkdir(exist_ok=True)
args = json.loads((build / "flasher_args.json").read_text())
parts = []
for off, name in sorted(args["flash_files"].items(), key=lambda x: int(x[0], 16)):
    src = build / name
    shutil.copyfile(src, out / src.name)
    data = src.read_bytes()
    parts.append({"file": src.name, "offset": int(off, 16), "size": len(data), "sha256": hashlib.sha256(data).hexdigest()})
manifest = {"version": version, "chip": "ESP32-S3", "flash_mb": 8, "parts": parts}
(out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
print(json.dumps(manifest, indent=2))
PY
