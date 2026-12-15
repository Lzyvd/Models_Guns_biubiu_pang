#!/bin/sh
# Regenerates every binary asset of the app (gun models, textures, sounds) into app/src/main/assets.
# Needs: python3 with numpy, scipy, pillow, manifold3d, shapely, mapbox_earcut.
set -e
cd "$(dirname "$0")/.."
OUT=app/src/main/assets
mkdir -p "$OUT"
python3 tools/gen/build_gun.py "$OUT/models" low,mid,high
python3 tools/gen/build_textures.py "$OUT/textures"
python3 tools/gen/build_sounds.py "$OUT/sounds"
