#!/bin/sh
# The Q2's binary and the card ZIP: dist/marbles.zip holds .marbles/q2app and .marbles/q2-marbles.
# Needs python3 + Pillow (for the art), clang and ld.lld (no MIPS sysroot: the game makes its own syscalls).
set -e
cd "$(dirname "$0")"
python3 tools/gen_assets.py build >/dev/null
rm -rf dist && mkdir -p dist/.marbles
clang --target=mipsel-linux-gnu -march=mips32r2 -mabi=32 -mfp64 -mnan=2008 -mabs=2008 \
    -mno-abicalls -fno-pic -G0 -ffreestanding -fno-builtin -fno-stack-protector \
    -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-math-errno -O2 -Wall -Wextra -Werror \
    -DASSETS_BIN="$(pwd)/build/assets.bin" -Ibuild -c src/marbles.c -o build/marbles.o
ld.lld -m elf32ltsmip -static -e __start --gc-sections -s -z noexecstack build/marbles.o -o dist/.marbles/q2-marbles
cp q2app dist/.marbles/
(cd dist && zip -qr marbles.zip .marbles)
echo dist/marbles.zip
