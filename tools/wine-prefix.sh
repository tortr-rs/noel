#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# the Windows folder a new user starts with, made once here so a first .exe does not wait for wineboot:
#   tools/wine-prefix.sh WINE      WINE has bin, lib and share; it goes into WINE/share/wine/prefix
# Wine's own files in it are only listed, "new" copies them from lib/wine
set -e
w=$(cd "$1" && pwd)
t=$(mktemp -d)
trap 'WINEPREFIX=$t/p "$w/bin/wineserver" -k 2>/dev/null || :; rm -rf "$t"' EXIT
d=$w/share/wine/prefix
rm -rf "$d"
mkdir -p "$t/home"
env -i PATH="$PATH" HOME="$t/home" WINEPREFIX="$t/p" WINEDEBUG=-all "$w/bin/wine" wineboot --init
WINEPREFIX=$t/p "$w/bin/wineserver" -w
u=$(id -un)
[ -d "$t/p/drive_c/users/$u" ]
mkdir -p "$d"
(cd "$t/p/drive_c" && find . -type f) | sort | while read -r f; do
	b=${f##*/}
	for a in x86_64 i386; do
		if cmp -s "$t/p/drive_c/$f" "$w/lib/wine/$a-windows/$b"; then
			printf '%s\t%s\t%s\n' "${f%/*}" $a "$b"
			rm "$t/p/drive_c/$f"
			break
		fi
	done
done | awk -F'\t' '{ k = $1 "\t" $2; n[k] = n[k] " " $3 } END { for (k in n) print k "\t" n[k] }' | sort >"$d/list"
mv "$t/p/drive_c/users/$u" "$t/p/drive_c/users/@user@"
find "$t/p/drive_c/users" -type l -exec rm {} +
cp -R "$t/p/drive_c" "$d/drive_c"
h=$(hostname | cut -d. -f1) H=$(hostname | cut -d. -f1 | tr a-z A-Z)
g=$(sed -n 's/^"MachineGuid"="\(.*\)"/\1/p' "$t/p/system.reg" | head -1)
for r in system user userdef; do
	sed "s,$t/home,@home@,g; s,$t/p,@prefix@,g; s,\\\\\\\\$u\\\\\\\\,\\\\\\\\@user@\\\\\\\\,g; s,\\\\\\\\$u\",\\\\\\\\@user@\",g; s,\"$u\",\"@user@\",g; s,${g:-none},@guid@,g; s,$H\",@HOST@\",g; s,\"$h\",\"@host@\",g" "$t/p/$r.reg" >"$d/$r.reg"
done
if grep -l -i -e "$u" -e "$h" "$d"/*.reg; then echo "wine-prefix: $u or $h is still in there" >&2; exit 1; fi
cat >"$d/new" <<'N'
# new PREFIX DATA: run by Wine for a prefix that is not there yet
p=$1 d=$2/prefix lib=${2%/share/wine}/lib/wine u=$(id -un)
umask 022
cp -R "$d/drive_c" "$p/" && chmod -R u+w "$p/drive_c" || exit 1
mv "$p/drive_c/users/@user@" "$p/drive_c/users/$u"
t=$(printf '\t')
copy() { while IFS=$t read -r dir a names; do [ $a = $1 ] && (cd "$lib/$a-windows" && cp $names "$p/drive_c/$dir/"); done <"$d/list"; }
copy x86_64 & copy i386 & wait
chmod -R u+w "$p/drive_c"
# My Documents and the like are the ones you have
for n in Desktop Documents Downloads Music Pictures Videos; do
	[ -d "$HOME/$n" ] && rmdir "$p/drive_c/users/$u/$n" 2>/dev/null && ln -s "$HOME/$n" "$p/drive_c/users/$u/$n"
done
date -r "$2/wine.inf" +%s >"$p/.update-timestamp"
g=$(uuidgen) h=$(hostname | cut -d. -f1 | cut -c1-15); H=$(echo "$h" | tr a-z A-Z)
for r in user userdef system; do
	sed "s,@home@,$HOME,g; s,@prefix@,$p,g; s,@user@,$u,g; s,@guid@,$g,g; s,@host@,$h,g; s,@HOST@,$H,g" "$d/$r.reg" >"$p/$r.reg"
done
N
wc -l "$d/list"; du -sh "$d"
