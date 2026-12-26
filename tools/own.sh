#!/bin/sh
# the C library, rifle and mag as committed, built in $NOEL_OBJ/own: tools/own.sh
set -e
export PATH=/usr/bin:/bin:/usr/sbin:/sbin:/usr/local/bin
here=$(cd "$(dirname "$0")/.." && pwd)
src=${CHAMESLE_SRC:-$(dirname "$here")}
obj=${NOEL_OBJ:-$(dirname "$src")/obj-noel}
for p in c rifle mag; do
	rm -rf "$obj/own/$p"; mkdir -p "$obj/own/$p"
	git -C "$src/$p" archive HEAD | tar -C "$obj/own/$p" -xf -
	echo "$p $(git -C "$src/$p" log -1 --format='%h %s')"
done
cd "$obj/own"
sh c/build-so.sh
sh rifle/build.sh
for t in '' efi bios; do sh mag/build.sh $t; done
