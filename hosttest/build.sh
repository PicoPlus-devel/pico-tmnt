#!/usr/bin/env bash
# Build the host harnesses:
#   hosttest/tm_host     - the TMNT core (CPUs, sound board, video, ROM loader)
#
# The core in tmnt/ has no Pico dependencies; this compiles it for Linux
# with ASan. Drop -fsanitize=address (and use -O2) for timing measurements:
#   OPT="-O2" hosttest/build.sh
# With SDL2 installed (libsdl2-dev), tm_host also gets live mode (--live,
# hosttest/host_sdl.c): a window, sound and the keyboard.
set -euo pipefail
cd "$(dirname "$0")/.."

SDL=()
if pkg-config --exists sdl2 2>/dev/null; then
  SDL=(-DHOST_SDL=1 $(pkg-config --cflags sdl2))
  SDL_LIBS=$(pkg-config --libs sdl2)
  echo "SDL2 $(pkg-config --modversion sdl2) found: tm_host with live mode (--live)"
else
  SDL_LIBS=
  echo "SDL2 not found: tm_host without live mode (install libsdl2-dev for --live)"
fi

OPT=${OPT:--O1 -g -fsanitize=address -fno-omit-frame-pointer}
COMMON=(
  $OPT -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare
  -D_DEFAULT_SOURCE -DTM_M68K_PROFILE=1 ${DEFS:-}
  -I tmnt -I tmnt/musashi -I third_party/miniz -I pico_shared
  -DMINIZ_NO_STDIO -DMINIZ_NO_TIME -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_DEFLATE_APIS
  -DMINIZ_NO_ZLIB_APIS -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES
)
CFLAGS=("${COMMON[@]}" -std=c11)
# Musashi's generated code is not warning-free
MUSASHI_FLAGS=(-Wno-unused-variable -Wno-unused-function -Wno-unused-but-set-variable -Wno-implicit-fallthrough)

C_SRC=(
  tmnt/z80.c
  tmnt/tm.c
  tmnt/tm_sets.c
  tmnt/tm_load.c
  tmnt/tm_video.c
  tmnt/tm_sound.c
  tmnt/tm_input.c
  tmnt/ym2151.c
  tmnt/k007232.c
  tmnt/upd7759.c
  tmnt/romload.c
  tmnt/tm_flash.c
  pico_shared/flashstore_core.c
  third_party/miniz/miniz.c
)
MUSASHI=(
  tmnt/musashi/m68kcpu.c
  tmnt/musashi/m68kops.c
)

mkdir -p hosttest/obj
OBJS=()
for f in "${C_SRC[@]}"; do
  o="hosttest/obj/$(basename "$f" .c).o"
  gcc "${CFLAGS[@]}" -c "$f" -o "$o"
  OBJS+=("$o")
done
for f in "${MUSASHI[@]}"; do
  o="hosttest/obj/$(basename "$f" .c).o"
  gcc "${CFLAGS[@]}" "${MUSASHI_FLAGS[@]}" -c "$f" -o "$o"
  OBJS+=("$o")
done
gcc "${CFLAGS[@]}" "${SDL[@]}" -c hosttest/tm_host.c -o hosttest/obj/tm_host.o
HOSTOBJ=(hosttest/obj/tm_host.o)
if [ ${#SDL[@]} -gt 0 ]; then
  gcc "${CFLAGS[@]}" "${SDL[@]}" -c hosttest/host_sdl.c -o hosttest/obj/host_sdl.o
  HOSTOBJ+=(hosttest/obj/host_sdl.o)
fi
gcc "${CFLAGS[@]}" "${HOSTOBJ[@]}" "${OBJS[@]}" $SDL_LIBS -lm -o hosttest/tm_host
echo "built hosttest/tm_host"
