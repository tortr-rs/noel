#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# gnu.sh ROOT: GNU's commands under their own names. FreeBSD's packages put a g before them; what GNU does not have
# stays rifle's (net, doas, faraday, joey, pgrep, free, ...)
set -eu
r=$1
n=0
for f in $r/usr/local/bin/g*; do
	b=${f##*/}; b=${b#g}
	case $b in awk*|zip|zexe|unzip) continue;; esac	# gawk, gzip, gzexe, gunzip are their names
	MAG_ROOT=$r mag owns /usr/local/bin/g"$b" 2>/dev/null | grep -qE 'coreutils|gnugrep|gsed|findutils|diffutils|gtar|patch|gmake' || continue
	for d in bin usr/bin; do
		[ $d = usr/bin ] || [ -e "$r/bin/$b" ] || [ -L "$r/bin/$b" ] || continue
		rm -f "$r/$d/$b"; ln -s /usr/local/bin/g"$b" "$r/$d/$b"
	done
	n=$((n + 1))
done
ln -sf /usr/local/bin/gawk $r/usr/bin/awk
for b in gzip gunzip zcat; do ln -sf /usr/local/bin/$b $r/usr/bin/$b; done
ln -sf /usr/local/bin/bash $r/usr/bin/bash
ln -sf /usr/local/bin/bash $r/bin/bash
ln -sf bash $r/bin/sh
ln -sf /usr/local/bin/bash $r/usr/bin/sh
ln -sf /usr/local/bin/gmake $r/usr/bin/gmake
ln -sf /usr/local/bin/gnustat $r/usr/bin/stat	# gstat is FreeBSD's, for disks
echo "gnu: $n commands"
