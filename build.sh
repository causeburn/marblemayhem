#!/bin/sh
# The Q2's binary and the card ZIP: dist/marblemayhem.zip holds .marblemayhem/q2app and .marblemayhem/q2-marblemayhem.
# Needs python3 with Pillow and numpy (the art and the sound), clang and ld.lld, and for the first
# build curl, tar and unsquashfs: tools/q2libs.sh fetches the Q2's own glibc and alsa-lib to link
# against (set Q2LIBS to use another copy).
set -e
cd "$(dirname "$0")"
Q2LIBS=${Q2LIBS:-"$HOME/.cache/q2/libs"}
tools/q2libs.sh "$Q2LIBS"
python3 tools/gen_assets.py build >/dev/null
python3 tools/gen_sounds.py build >/dev/null
rm -rf dist && mkdir -p dist/.marblemayhem
CFLAGS="--target=mipsel-linux-gnu -march=mips32r2 -mabi=32 -mfp64 -mnan=2008 -mabs=2008 \
    -ffreestanding -fno-builtin -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables \
    -fno-math-errno -O2 -Wall -Wextra -Werror \
    -DASSETS_BIN=$(pwd)/build/assets.bin -DSOUNDS_BIN=$(pwd)/build/sounds.bin -Ibuild"
LIBS="$Q2LIBS/lib/libc.so.6 $Q2LIBS/lib/libpthread.so.0 $Q2LIBS/lib/libasound.so.2 $Q2LIBS/lib/ld-linux-mipsn8.so.1"
LDFLAGS="-m elf32ltsmip -e __start --dynamic-linker /lib/ld-linux-mipsn8.so.1 --image-base=0x400000 \
    --hash-style=sysv --build-id=none -z noexecstack --gc-sections"
clang $CFLAGS -c src/marbles.c -o build/marbles.o
ld.lld $LDFLAGS -s build/marbles.o $LIBS -o dist/.marblemayhem/q2-marblemayhem
cp q2app dist/.marblemayhem/
(cd dist && zip -qr marblemayhem.zip .marblemayhem)
if [ -n "${SELFTEST:-}" ]; then # the same build with -DSELFTEST, for tools/selftest.sh
    clang $CFLAGS -Wno-unused-function -DSELFTEST -c src/marbles.c -o build/selftest.o
    ld.lld $LDFLAGS build/selftest.o $LIBS -o build/q2-selftest
fi
echo dist/marblemayhem.zip
