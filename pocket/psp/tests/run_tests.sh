#!/bin/sh
# Runs the library scanner tests on a desktop (needs SDL2 dev, zlib, and: pip install pycdlib pillow).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
TMP=$(mktemp -d)
python3 "$HERE/make_fixtures.py" "$TMP/ms0" > /dev/null
cc -O1 -Wno-format-truncation -I"$HERE/../src" $(pkg-config --cflags sdl2) -o "$TMP/test_library" \
   "$HERE/test_library.c" "$HERE/../src/library.c" $(pkg-config --libs sdl2) -lz
"$TMP/test_library" "$TMP/ms0/"
