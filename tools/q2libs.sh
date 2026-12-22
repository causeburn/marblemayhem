#!/bin/sh
# The Q2's own runtime libraries, which the game links against for its sound: glibc 2.28, libpthread
# and alsa-lib, taken from a pinned Q2 Pod release's root filesystem (the stock Shanling ones).
# Writes them to $1 (default ~/.cache/q2/libs), with the root filesystem's ALSA configuration for
# tools/selftest.sh. Needs curl, tar and unsquashfs (squashfs-tools).
set -eu
out=${1:-"$HOME/.cache/q2/libs"}
libs="ld-linux-mipsn8.so.1 libc.so.6 libpthread.so.0 libasound.so.2 libm.so.6 libdl.so.2 librt.so.1"
ok=1
for l in $libs; do [ -f "$out/lib/$l" ] || ok=0; done
[ $ok = 1 ] && [ -d "$out/usr/share/alsa" ] && exit 0
mkdir -p "$out"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
curl -fsSL --retry 3 https://github.com/DiamondBond/q2-pod/releases/download/1.9.5/update.tar -o "$tmp/update.tar"
echo "c62c565bc193c3555b46499f17d965f8c54ae86e4907c118cb06ab679379bf01  $tmp/update.tar" | sha256sum -c - >/dev/null
tar -xOf "$tmp/update.tar" recovery-update/rootfs.squashfs > "$tmp/rootfs.squashfs"
unsquashfs -q -n -d "$tmp/root" "$tmp/rootfs.squashfs" lib usr/lib usr/share/alsa >/dev/null
mkdir -p "$out/lib" "$out/usr/share"
for l in $libs; do
    if [ -e "$tmp/root/lib/$l" ]; then cp -L "$tmp/root/lib/$l" "$out/lib/$l"; else cp -L "$tmp/root/usr/lib/$l" "$out/lib/$l"; fi
done
rm -rf "$out/usr/share/alsa"
cp -r "$tmp/root/usr/share/alsa" "$out/usr/share/alsa"
echo "Q2 libraries in $out"
