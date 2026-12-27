#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# fbsdbase.sh: FreeBSD 15's own programs for what Chamesle cannot do on Noel with Linux's: ifconfig,
# wpa_supplicant, dhclient, route, arp, pfctl, kbdcontrol, pwd_mkdb, with ld-elf.so.1 and every library they
# need (by DT_NEEDED), and vt's keymaps. from the release's base.txz, checked against its MANIFEST; staged in
# $obj/fbsd-stage for mkimg.sh
set -e
obj=${NOEL_OBJ:-$HOME/obj-noel}
rel=${FBSD_RELEASE:-15.1-RELEASE}
url=https://download.freebsd.org/releases/amd64/$rel
d=$obj/fbsdbase
mkdir -p "$d"
cd "$d"
[ -f base.txz ] || curl -fsS -o base.txz "$url/base.txz"
[ -f MANIFEST ] || curl -fsS -o MANIFEST "$url/MANIFEST"
[ "$(sha256sum base.txz | cut -d' ' -f1)" = "$(awk '$1 == "base.txz" { print $2 }' MANIFEST)" ] || { echo "base.txz: bad checksum" >&2; exit 1; }
if [ ! -d root ]; then mkdir root; unshare -Ur bsdtar -xf base.txz -C root 2>/dev/null || :; fi

s=$obj/fbsd-stage
rm -rf "$s"
progs="sbin/ifconfig sbin/dhclient sbin/dhclient-script sbin/route sbin/pfctl sbin/sysctl usr/sbin/arp
	usr/sbin/wpa_supplicant usr/sbin/wpa_cli usr/sbin/wpa_passphrase usr/sbin/kbdcontrol usr/sbin/vidcontrol
	usr/sbin/pwd_mkdb libexec/ld-elf.so.1"
todo=$progs
done=
while [ -n "$todo" ]; do
	set -- $todo
	f=$1; shift; todo=$*
	case " $done " in *" $f "*) continue;; esac
	done="$done $f"
	mkdir -p "$s/$(dirname "$f")"
	cp -p "root/$f" "$s/$f"
	for lib in $(llvm-readelf -d "root/$f" 2>/dev/null | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do
		for dir in lib usr/lib; do
			[ -e "root/$dir/$lib" ] && { todo="$todo $dir/$lib"; break; }
		done
	done
done
mkdir -p "$s/usr/share/vt" "$s/etc"
cp -R root/usr/share/vt/keymaps "$s/usr/share/vt/"
cp root/etc/dhclient.conf root/etc/pf.os "$s/etc/" 2>/dev/null || :
echo "staged: $(echo $done | wc -w) files"
