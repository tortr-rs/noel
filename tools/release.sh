#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# the release, as root: tools/release.sh [--keep]
# from nothing, except the packages mag downloaded before; --keep: only our own parts new, over the root of last time
set -e
export PATH=/usr/bin:/bin:/usr/sbin:/sbin:/usr/local/bin
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$(dirname "$(dirname "$here")")/obj-noel}
r=${LIVE:-$obj/live}
repo=${REPO:-$obj/repo}
me=$(ls -ld "$here" | awk '{ print $3 }')
key=${KEY:-$(eval echo "~$me")/.chamesle-keys/chamesle-20261118.rsa}
steps="base pkgs system"; [ "$1" = --keep ] && steps=system
mount | grep -q " on $r/" && { echo "release: something is mounted in $r" >&2; exit 1; }
step() { echo "== $* $(date +%T)"; }
step kernel; su -m "$me" -c "HOME=$(eval echo "~$me") sh '$here/tools/kernel.sh'"
step ports; su -m "$me" -c "HOME=$(eval echo "~$me") sh '$here/tools/ports.sh'"
step own; su -m "$me" -c "HOME=$(eval echo "~$me") sh '$here/tools/own.sh'"
if [ "$1" != --keep ]; then
	if [ -d "$r" ]; then
		[ -d "$r/var/cache/mag/pkg" ] && mv "$r/var/cache/mag/pkg" "$obj/live-cache"
		rm -rf "$r.old"; mv "$r" "$r.old"
	fi
	mkdir -p "$r/var/cache/mag"
	[ -d "$obj/live-cache" ] && mv "$obj/live-cache" "$r/var/cache/mag/pkg"
fi
for s in $steps; do step $s; sh "$here/tools/liveroot.sh" $s; done
step repo; CARBINE_ROOT="$obj/carbine-root" python3.12 -I "$here/tools/mkpkgs.py" all "$r" "$repo" "$key"
step image; sh "$here/tools/liveroot.sh" image
step done
