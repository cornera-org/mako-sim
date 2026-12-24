#!/bin/bash
# Builds the simulator's kernel into build/kernel: the unit's version and configuration plus sim.config.
set -e
cd "$(dirname "$0")/.."
V=6.18.43 O=$PWD/build/kernel
export ARCH=arm CROSS_COMPILE=${CROSS_COMPILE:-arm-linux-gnueabihf-}
if [ ! -f build/linux/Makefile ]; then
  mkdir -p build/linux
  T=${LINUX_TARBALL:-build/linux-$V.tar.xz}
  [ -f "$T" ] || curl -fL -o "$T" https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-$V.tar.xz
  tar -xf "$T" -C build/linux --strip-components=1
fi
for p in kernel/patches/*.patch; do # already applied: skip
  patch -d build/linux -p1 -R -s -f --dry-run < "$p" > /dev/null || patch -d build/linux -p1 -N < "$p"
done
if [ ! -f build/regdb/regulatory.db ]; then
  mkdir -p build/regdb
  for f in regulatory.db regulatory.db.p7s; do
    curl -fsSL -o "build/regdb/$f" "https://git.kernel.org/pub/scm/linux/kernel/git/wens/wireless-regdb.git/plain/$f"
  done
fi
mkdir -p "$O"
build/linux/scripts/kconfig/merge_config.sh -m -O "$O" kernel/unit.config kernel/sim.config > "$O/merge.log"
make -s -C build/linux O="$O" olddefconfig
# every line of sim.config must have survived
grep -E '^CONFIG_[A-Z0-9_]+=[^n]' kernel/sim.config | while read -r l; do grep -qxF "$l" "$O/.config" || echo "not applied: $l"; done
make -s -C build/linux O="$O" -j"$(nproc)" zImage
ls -l "$O/arch/arm/boot/zImage"
