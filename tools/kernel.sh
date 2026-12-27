#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# the kernel and the modules Noel changes, natively and from what is committed: tools/kernel.sh [REV]
# not as root. a second run compiles only what changed
set -e
export PATH=/usr/bin:/bin:/usr/sbin:/sbin:/usr/local/bin
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$(dirname "$(dirname "$here")")/obj-noel}
fbsd=${FREEBSD_SRC:-$(dirname "$here")/freebsd-src}
j=${JOBS:-4}
w=$obj/clean-src k=$obj/NOEL-CLEAN t=$obj/srctop-clean
rev=$(git -C "$here" rev-parse "${1:-HEAD}")
[ -d "$w" ] || git -C "$here" worktree add -q --detach "$w" "$rev"
git -C "$w" checkout -q --detach "$rev"
# modules look for their sources under one top: Noel's sys, the rest FreeBSD's
if [ ! -e "$t/sys" ]; then
	mkdir -p "$t"
	for f in "$fbsd"/*; do ln -sfn "$f" "$t/${f##*/}"; done
	ln -sfn "$w/sys" "$t/sys"
fi
cmp -s "$w/sys/conf/files" "$k/files" || (cd "$w/sys/amd64/conf" && config -d "$k" NOEL-HOST && cp "$w/sys/conf/files" "$k/files")
quiet() { "$@" >"$obj/kernel.log" 2>&1 || { grep -E 'error:|\*\*\*' "$obj/kernel.log" | head >&2; exit 1; }; }
(cd "$k" && quiet nice bmake -j"$j" kernel)
mkdir -p "$obj/modules-clean"
for m in linux_common linux linux64 fdescfs bsdpers filemon ext2fs usb/xgip; do
	mkdir -p "$obj/mod-clean/$m"
	(cd "$w/sys/modules/$m" && quiet nice bmake MAKEOBJDIR="$obj/mod-clean/$m" SYSDIR="$w/sys" SRCTOP="$t" KERNBUILDDIR="$k" -j"$j")
	cp "$obj/mod-clean/$m/${m##*/}.ko" "$obj/modules-clean/"
done
strings "$k/kernel" | grep -m1 '^Noel 1'
