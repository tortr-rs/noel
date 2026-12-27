#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# isoroot.sh ISO: unpack the Chamesle live ISO's root (LiveOS/rootfs.sfs) into $obj/isoroot/root for mkimg.sh
set -e
obj=${NOEL_OBJ:-$HOME/obj-noel}
iso=${1:?usage: isoroot.sh chamesle.iso}
d=$obj/isoroot
[ -d "$d/root" ] && chmod -R u+w "$d/root"
rm -rf "$d"
mkdir -p "$d"
bsdtar -xf "$iso" -C "$d" LiveOS/rootfs.sfs
# the device nodes fail unprivileged: Noel's devfs makes /dev
unshare -Ur unsquashfs -q -d "$d/root" "$d/LiveOS/rootfs.sfs" >/dev/null 2>&1 || :
rm -rf "$d/LiveOS"
[ -x "$d/root/bin/busybox" ] || { echo "isoroot.sh: no root in $iso" >&2; exit 1; }
du -sh "$d/root"
