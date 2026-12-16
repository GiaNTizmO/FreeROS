#!/bin/bash
set -euo pipefail
export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
export KBUILD_BUILD_USER=builder KBUILD_BUILD_HOST=freeros
board=$(dirname "$(realpath "$0")")
cd "$1"
patch -p1 --fuzz=0 < "$board/ros-direct.patch"
cp "$board/ros_compat.c" drivers/misc/
echo 'obj-$(CONFIG_COMPAT) += ros_compat.o' >> drivers/misc/Makefile
cp "$board/config" .config
make olddefconfig
make -j"$2" Image modules
gcc -E -nostdinc -Iinclude -Iarch/arm64/boot/dts/rockchip -undef -D__DTS__ -x assembler-with-cpp "$board/upstream.dts" > board.pp
scripts/dtc/dtc -I dts -O dtb -o board.dtb board.pp
