#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# the C library, rifle, mag and Carbine as committed, built in $NOEL_OBJ/own: tools/own.sh
set -e
export PATH=/usr/bin:/bin:/usr/sbin:/sbin:/usr/local/bin
here=$(cd "$(dirname "$0")/.." && pwd)
src=${CHAMESLE_SRC:-$(dirname "$here")}
obj=${NOEL_OBJ:-$(dirname "$src")/obj-noel}
for p in c rifle mag desktop; do
	rm -rf "$obj/own/$p"; mkdir -p "$obj/own/$p"
	git -C "$src/$p" archive HEAD | tar -C "$obj/own/$p" -xf -
	echo "$p $(git -C "$src/$p" log -1 --format='%h %s')"
done
cd "$obj/own"
sh c/build-so.sh
sh rifle/build.sh
for t in '' efi bios; do sh mag/build.sh $t; done
(cd desktop && bmake -j"$(sysctl -n hw.ncpu)" PREFIX=/usr/local)
# Carbine's icons: not a package anywhere
[ -d "$obj/crystal-remix" ] ||
	git clone -q --depth 1 https://github.com/dangvd/crystal-remix-icon-theme "$obj/crystal-remix"
