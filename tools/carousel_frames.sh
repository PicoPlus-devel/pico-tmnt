#!/usr/bin/env bash
# Makes carousel_art.c and carousel_art.h, the pictures of the set menu (the
# game carousel), from your own ROM sets (the sets are not part of this
# project, so neither are pictures of the games):
#
#   tools/carousel_frames.sh <romroot> <outdir>
#
# <romroot> holds the folders TMNT and MIA as on the SD card. The
# host harness runs each game to its title screen, the frame
# tools/carousel.txt names, into <outdir>/<game>/; then
# pico_shared/tools/mkcarousel.py scales them to the carousel's pictures.
set -euo pipefail
cd "$(dirname "$0")/.."

[ $# -eq 2 ] || { sed -n 2,11p "$0"; exit 1; }
roms=$1
out=$2

[ -x hosttest/tm_host ] || hosttest/build.sh

# shot <set> <dir> <frame> [harness options]: that frame into $out/<dir>
shot() {
    local set=$1 dir=$2 frame=$3
    shift 3
    mkdir -p "$out/$dir"
    ./hosttest/tm_host "$roms" "$set" "$((frame + 1))" "$frame" "$out/$dir" "$@" > /dev/null 2>&1
    echo "$set frame $frame"
}
shot tmnt tmnt 1500
shot mia mia 800

python3 pico_shared/tools/mkcarousel.py tools/carousel.txt "$out" .
