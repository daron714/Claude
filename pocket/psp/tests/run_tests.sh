#!/bin/sh
# Runs the library scanner tests on a desktop (needs SDL2 dev, zlib, and: pip install pycdlib pillow lameenc mutagen).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
TMP=$(mktemp -d)
python3 "$HERE/make_fixtures.py" "$TMP/ms0" > /dev/null
cc -O1 -Wno-format-truncation -I"$HERE/../src" $(pkg-config --cflags sdl2) -o "$TMP/test_library" \
   "$HERE/test_library.c" "$HERE/../src/library.c" $(pkg-config --libs sdl2) -lz
"$TMP/test_library" "$TMP/ms0/" "$TMP/library.cache" "$TMP/ms0/PSP/GAME/Pocket/config.txt"
# second start: edit a cached title (same file size) and check the cache is what gets read
sed -i 's/\tOrbital Golf$/\tOrbital Golf (from cache)/' "$TMP/library.cache"
"$TMP/test_library" "$TMP/ms0/" "$TMP/library.cache" "$TMP/ms0/PSP/GAME/Pocket/config.txt" second

# Music library
python3 "$HERE/make_music_fixtures.py" "$TMP/ms0" > /dev/null
cc -O1 -Wno-format-truncation -I"$HERE/../src" $(pkg-config --cflags sdl2 SDL2_mixer) -o "$TMP/test_music" \
   "$HERE/test_music.c" "$HERE/../src/music.c" $(pkg-config --libs sdl2 SDL2_mixer)
"$TMP/test_music" "$TMP/ms0"

# RetroArch settings Pocket keeps tuned
cc -O1 -Wall -I"$HERE/../src" -o "$TMP/test_retrotune" "$HERE/test_retrotune.c" "$HERE/../src/retrotune.c"
mkdir -p "$TMP/RETROARCH" && "$TMP/test_retrotune" "$TMP/RETROARCH"
