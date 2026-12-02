#!/usr/bin/env bash
# Builds the host UI preview and writes PNG screenshots of every page.
# usage: ./build_preview.sh <outdir>      (needs g++, curl, python3 + Pillow)
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"; FW="$HERE/../../../examples/TheWerewolf"; OUT="${1:-$HERE/out}"
mkdir -p "$OUT" "$HERE/.fonts"
B=https://raw.githubusercontent.com/lovyan03/LovyanGFX/master/src/lgfx/Fonts
for f in glcdfont.h Font16.h Font32rle.h; do [ -f "$HERE/.fonts/$f" ] || curl -sSf -o "$HERE/.fonts/$f" "$B/$f"; done
g++ -O1 -std=gnu++17 -w -DWW_UI_PREVIEW -I"$HERE" -I"$HERE/.fonts" -I"$FW" \
  "$HERE/preview_main.cpp" "$HERE/fonts.cpp" "$FW/ww_ui.cpp" "$FW/ww_engine.cpp" "$FW/ww_dsp.cpp" \
  "$FW/ww_params.cpp" "$FW/ww_storage.cpp" "$FW/ww_io.cpp" -o "$OUT/ww_preview"
"$OUT/ww_preview" "$OUT"
python3 -I -c "
import glob,sys
from PIL import Image
for p in sorted(glob.glob('$OUT/*.ppm')):
    Image.open(p).resize((640,480),Image.NEAREST).save(p[:-4]+'.png'); 
print('png ok')"
