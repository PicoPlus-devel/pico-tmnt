#!/usr/bin/env bash
# Makes the screenshots of the README (docs/screenshots/*.png) from your own
# ROM sets with the host harness:
#
#   hosttest/build.sh
#   tools/screenshots.sh <romroot>      # the folder with TMNT and MIA
#
# The attract mode of TMNT, then each game played with scripted input (a
# coin, start, then mostly right, attacking and jumping). The 320x224
# picture, cut from the canvas, doubled to 640x448.
#
# From pico-rastan's tools/screenshots.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
ROMROOT=${1:?usage: tools/screenshots.sh <romroot>}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
mkdir -p docs/screenshots
./hosttest/tm_host "$ROMROOT" tmnt 2401 60 "$OUT/tmnt" --coin 1800 --play 1900 > /dev/null 2>&1
./hosttest/tm_host "$ROMROOT" mia 3601 40 "$OUT/mia" --coin 2400 --start 2460 --play 2520 > /dev/null 2>&1
shot() { # <game> <frame> <name>
  local f
  f=$(printf '%s/%s/frame_%05d' "$OUT" "$1" "$2")
  python3 - "$f.ppm" <<'PY'
import sys
p = sys.argv[1]
d = open(p, 'rb').read()
parts = d.split(b'\n', 3)
w, h = map(int, parts[1].split())
px = parts[3][:w * h * 3]
top = (h - 224) // 2
open(p, 'wb').write(b'P6\n%d 224\n255\n' % w + px[top * w * 3:(top + 224) * w * 3])
PY
  python3 hosttest/ppm2png.py --x2 "$f.ppm" > /dev/null
  mv "$f.png" "docs/screenshots/$3.png"
}
shot tmnt 1500 tmnt-title
shot tmnt 1200 tmnt-turtles
shot tmnt 2400 tmnt-fire
shot mia 3600 mia-jungle
ls -l docs/screenshots
