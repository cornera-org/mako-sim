#!/bin/bash
# Packs the boot stage into build/bootstage.zst: busybox, the slot picker, the Bluetooth line attacher, the buttons, the phone's Wi-Fi station and init.
set -euo pipefail
cd "$(dirname "$0")/.."
U=https://deb.debian.org/debian/pool/main/b/busybox/busybox-static_1.37.0-6+b9_armhf.deb
mkdir -p build
[ -f build/busybox.deb ] || curl -fsSL -o build/busybox.deb "$U"
R=build/bootstage; rm -rf $R; mkdir -p $R/{bin,dev,proc,sys,newroot,x}
dpkg-deb -x build/busybox.deb $R/x; mv $R/x/usr/bin/busybox $R/bin/; rm -r $R/x; ln -s busybox $R/bin/sh
for p in slots hciat buttons station; do ${CROSS_COMPILE:-arm-linux-gnueabihf-}gcc -O2 -Wall -static -s -o $R/$p bootstage/$p.c; done
install -m755 bootstage/init $R/init
(cd $R; find . | cpio -o -H newc -R 0:0 --quiet) | zstd -q -f -o build/bootstage.zst
