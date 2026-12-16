#!/bin/bash
set -euo pipefail
tools=$(dirname "$(realpath "$0")")
truncate -s 128M boot.fs
mkfs.vfat -F 32 -h 65536 -n R3SBOOT boot.fs
mcopy -i boot.fs -s boot/* ::/
fsck.fat -n boot.fs
cat mbr boot.fs > test.img
truncate -s 1G test.img
mkdir -p data/rw
touch data/.r3s-data data/rw/REBOOT
mkfs.ext4 -q -F -b 4096 -L R3SDATA -E offset=167772160 -d data test.img 121856
python3 "$tools/seed.py" "$1"
dd if=test.img of=state bs=1M skip=160 count=476 status=none
e2fsck -p state || test $? = 1
e2fsck -fn state
debugfs -R 'ls -l /rw/store' state 2>/dev/null | grep 'cfg\.'
cat mbr boot.fs state > R3S-7.24.8.img
truncate -s 640M R3S-7.24.8.img
sfdisk --verify R3S-7.24.8.img
sha256sum R3S-7.24.8.img > SHA256SUMS
