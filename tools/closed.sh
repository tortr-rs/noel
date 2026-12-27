#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# closed.sh ROOT: what has no source goes out of the kernel's way into usr/share/chamesle/closed, a small root of its own
# with its packages' lists. live/usr/libexec/chamesle/closed takes from there what somebody said yes to
set -eu
r=$1 c=$1/usr/share/chamesle/closed
mods=$(cat "$(dirname "$0")/closed.mods")
# the firmware packages, as mag installed them
for d in $r/var/lib/mag/wifi-firmware-*; do
	[ -d "$d" ] || continue
	p=${d##*/}
	while read -r f; do mkdir -p "$c/${f%/*}"; mv "$r/$f" "$c/$f"; done <$d/files
	mkdir -p $c/var/lib/mag; rm -rf "${c:?}/var/lib/mag/$p"
	[ $p = wifi-firmware-kmod ] && { rm -rf "$d"; continue; }	# only a list of the others
	: >$d/explicit; mv $d $c/var/lib/mag/
done
# what FreeBSD's kernel tree carries, by closed.mods: the package noel-firmware
mkdir -p $c/boot/modules $c/boot/firmware
cd $r/boot/noel
for f in $mods; do
	[ ! -e $f ] || mv $f $c/boot/modules/
done
[ ! -e $r/boot/firmware/intel-ucode.bin ] || mv $r/boot/firmware/intel-ucode.bin $c/boot/firmware/
for d in $r/boot/firmware $r/boot/loader.conf.d; do [ ! -d $d ] || find $d -depth -type d -empty -delete; done
mkdir -p $r/boot/firmware
left=$(cd $r && find boot/firmware boot/modules -type f ! -name linker.hints 2>/dev/null)
[ -z "$left" ] || { echo "closed.sh: still where the kernel looks: $left" >&2; exit 1; }
echo "closed: $(ls $c/var/lib/mag | wc -l) packages, $(ls $c/boot/modules | wc -l) modules"
