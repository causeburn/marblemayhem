#!/bin/sh
# Runs the device build under qemu-mipsel with the Q2's own libraries (tools/q2libs.sh): a 90 s
# scripted game, once mixing the sound to build/selftest_mix.raw (44100 Hz stereo s16) and once
# playing it through the Q2's alsa-lib to its "null" device.
set -e
cd "$(dirname "$0")/.."
Q2LIBS=${Q2LIBS:-"$HOME/.cache/q2/libs"}
SELFTEST=1 ./build.sh >/dev/null
cd build
qemu-mipsel -cpu P5600 -L "$Q2LIBS" ./q2-selftest && echo "game and mix: ok"
qemu-mipsel -cpu P5600 -L "$Q2LIBS" ./q2-selftest null && echo "alsa-lib playback: ok"
