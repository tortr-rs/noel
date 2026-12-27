#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# curl and the ext4 tools for the base, from their own sources and without GNU's libraries: tools/ports.sh
# the packages of both bring gettext, libidn2 and libunistring. clang and BSD make, into $NOEL_OBJ/ports
set -e
export PATH=/usr/bin:/bin:/usr/sbin:/sbin:/usr/local/bin
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$(dirname "$(dirname "$here")")/obj-noel}
curl=8.24.0 e2fs=1.47.4 j=${JOBS:-3}
o=$obj/ports; d=$obj/ports-src
mkdir -p "$o/usr/bin" "$o/usr/sbin" "$o/usr/share/licenses/curl" "$o/usr/share/licenses/e2fsprogs" "$d"
get() { [ -s "$d/${1##*/}" ] || fetch -q -o "$d/${1##*/}" "$1"; }
quiet() { "$@" >"$d/log" 2>&1 || { tail -20 "$d/log" >&2; exit 1; }; }

if [ "$(cat "$o/curl.done" 2>/dev/null)" != $curl ]; then
	get https://curl.se/download/curl-$curl.tar.xz
	rm -rf "$d/curl-$curl"; tar -C "$d" -xf "$d/curl-$curl.tar.xz"
	cd "$d/curl-$curl"
	# HTTP, HTTPS and FTP over the base's OpenSSL and zlib. configure is only asked what this system has
	quiet env CC=clang ./configure --build=x86_64-unknown-freebsd15.0 --host=x86_64-unknown-freebsd15.0 --prefix=/usr \
		--with-openssl --with-zlib --with-ca-bundle=/etc/ssl/cert.pem --with-ca-path=/etc/ssl/certs --disable-shared --enable-static \
		--without-libpsl --without-libidn2 --without-nghttp2 --without-ngtcp2 --without-nghttp3 --without-brotli --without-zstd \
		--without-libssh2 --without-libssh --without-librtmp --without-gssapi --disable-ldap --disable-ldaps --disable-rtsp \
		--disable-dict --disable-telnet --disable-tftp --disable-pop3 --disable-imap --disable-smb --disable-smtp --disable-gopher \
		--disable-mqtt --disable-manual --disable-docs --disable-ntlm --disable-ares
	f="-O2 -DHAVE_CONFIG_H -DCURL_STATICLIB -DBUILDING_LIBCURL -Iinclude -Ilib -Isrc"
	rm -rf o; mkdir o
	find lib src -name '*.c' ! -name curlinfo.c | while read -r c; do
		echo "$c o/$(echo "$c" | tr / _).o"
	done | nice xargs -n 2 -P "$j" sh -c 'exec clang '"$f"' -c "$0" -o "$1"'
	clang -O2 -o o/curl o/*.o -lssl -lcrypto -lz -lpthread
	strip o/curl; cp o/curl "$o/usr/bin/curl"; cp COPYING "$o/usr/share/licenses/curl/"
	echo $curl >"$o/curl.done"
fi

if [ "$(cat "$o/e2fs.done" 2>/dev/null)" != $e2fs ]; then
	get https://mirrors.edge.kernel.org/pub/linux/kernel/people/tytso/e2fsprogs/v$e2fs/e2fsprogs-$e2fs.tar.xz
	rm -rf "$d/e2fsprogs-$e2fs"; tar -C "$d" -xf "$d/e2fsprogs-$e2fs.tar.xz"
	cd "$d/e2fsprogs-$e2fs"
	quiet env CC=clang CFLAGS=-O2 AWK=awk ./configure --build=x86_64-unknown-freebsd15.0 --host=x86_64-unknown-freebsd15.0 --prefix=/usr \
		--sysconfdir=/etc --disable-nls --enable-libuuid --enable-libblkid --disable-fsck --disable-uuidd --disable-fuse2fs \
		--disable-e2initrd-helper --disable-defrag --disable-debugfs --disable-imager --without-libarchive --with-crond-dir=no --with-systemd-unit-dir=no --with-udev-rules-dir=no
	quiet nice "${MAKE:-$obj/own/rifle/bin/make}" -j"$j" libs
	for t in e2fsck:e2fsck misc:mke2fs misc:tune2fs misc:dumpe2fs resize:resize2fs; do
		quiet nice "${MAKE:-$obj/own/rifle/bin/make}" -C ${t%%:*} ${t##*:}
		strip -o "$o/usr/sbin/${t##*:}" ${t%%:*}/${t##*:}
	done
	cp NOTICE "$o/usr/share/licenses/e2fsprogs/"; cp misc/mke2fs.conf "$o/usr/share/licenses/../mke2fs.conf"
	echo $e2fs >"$o/e2fs.done"
fi
for b in "$o"/usr/bin/* "$o"/usr/sbin/*; do echo "${b##*/}: $(readelf -d "$b" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | tr '\n' ' ')"; done
