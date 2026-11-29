#!/usr/bin/env bash
# Takes the pictures tools/mkartwork.py lays out from your own ROM sets (the
# sets are not part of this project, so neither are pictures of the games):
#
#   tools/capture_footage.sh <romroot> <outdir>
#
# <romroot> holds the folders TMNT and MIA as on the SD card. The host
# harness plays the games with the input of tools/screenshots.sh; each
# picture is a 320x240 PPM, the canvas, with the 320x224 picture in its
# middle. The frames were chosen with tmnt (World 4 Players) and mia
# (version T); another version may show something else at the same frame.
# To change a part of the artwork, copy another frame over its name.
#
# From pico-rastan's tools/capture_footage.sh.
set -euo pipefail
cd "$(dirname "$0")/.."

[ $# -eq 2 ] || { sed -n 2,13p "$0"; exit 1; }
roms=$1
out=$2
work="$out/frames"
mkdir -p "$work/tmnt" "$work/mia"

[ -x hosttest/tm_host ] || hosttest/build.sh
./hosttest/tm_host "$roms" tmnt 2401 60 "$work/tmnt" --coin 1800 --play 1900 > /dev/null 2>&1
./hosttest/tm_host "$roms" mia 3601 40 "$work/mia" --coin 2400 --start 2460 --play 2520 > /dev/null 2>&1

grab() { cp "$work/$1" "$out/$2.ppm"; echo "$1 -> $out/$2.ppm"; }
grab tmnt/frame_01500.ppm title     # theme 0 badge: the TMNT logo
grab mia/frame_00800.ppm mia-title  # theme 0 badge: the M.I.A. logo
grab tmnt/frame_02400.ppm left      # theme 1: Leonardo in the burning building
grab tmnt/frame_01200.ppm middle    # theme 1: the four turtles
grab mia/frame_03600.ppm right      # theme 1: the jungle of M.I.A.
