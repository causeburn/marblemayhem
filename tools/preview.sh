#!/bin/sh
# Plays a scripted game on the computer and writes PNG frames to build/preview/.
set -e
cd "$(dirname "$0")/.."
python3 tools/gen_assets.py build >/dev/null
mkdir -p build/preview
python3 tools/gen_sounds.py build >/dev/null
cc -O2 -DHOST -DASSETS_BIN="$(pwd)/build/assets.bin" -DSOUNDS_BIN="$(pwd)/build/sounds.bin" -Ibuild -Wall -Wextra -o build/marbles-host src/marbles.c
build/marbles-host build/preview "${1:-420}" "${2:-12345}"
python3 - <<'PY'
import glob, os
from PIL import Image
for p in glob.glob("build/preview/*.ppm"):
    Image.open(p).resize((375 * 2, 320 * 2), Image.NEAREST).save(p[:-4] + ".png")
    os.remove(p)
PY
# the Q2's screen has rounded corners: a copy of each frame as the panel shows it
python3 - <<'PY'
import glob
from PIL import Image, ImageDraw
R, S = 58, 2
for p in glob.glob("build/preview/*.png"):
    if p.endswith("_q2.png"): continue
    im = Image.open(p).convert("RGB")
    m = Image.new("L", (375 * S, 320 * S), 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, 375 * S - 1, 320 * S - 1], radius=R * S, fill=255)
    out = Image.new("RGB", im.size, (0, 0, 0)); out.paste(im, (0, 0), m)
    out.save(p[:-4] + "_q2.png")
PY
