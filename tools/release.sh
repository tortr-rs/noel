#!/bin/sh
# the release from nothing, as root: tools/release.sh. what mag downloaded before is used again
set -e
export PATH=/usr/bin:/bin:/usr/sbin:/sbin:/usr/local/bin
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$(dirname "$(dirname "$here")")/obj-noel}
r=${LIVE:-$obj/live}
mount | grep -q " on $r/" && { echo "release: something is mounted in $r" >&2; exit 1; }
if [ -d "$r" ]; then
	[ -d "$r/var/cache/mag/pkg" ] && mv "$r/var/cache/mag/pkg" "$obj/live-cache"
	mv "$r" "$r.old"
fi
mkdir -p "$r/var/cache/mag"
[ -d "$obj/live-cache" ] && mv "$obj/live-cache" "$r/var/cache/mag/pkg"
for s in base desktop system image; do
	echo "== $s $(date +%T)"
	sh "$here/tools/liveroot.sh" $s
done
echo "== done $(date +%T)"
