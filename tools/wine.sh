#!/bin/sh
# wine.sh: Wine from ~/src/noel/wine, built natively for Noel with WoW64 (32 and 64-bit .exe), on FreeBSD 15's libc
# from base.txz (tools/fbsdbase.sh unpacks it), the PE side by clang and lld-link; installed into $obj/wine-install
# for mkimg.sh, /usr/local/bin/wine being imgact_pe's interpreter. ./build.sh amd64 wine runs it
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$HOME/obj-noel}
sys=$obj/fbsdbase/root
tools=$obj/wine-tools
b=$obj/wine-build
[ -f "$sys/usr/lib/libc.so" ] || "$here/tools/fbsdbase.sh"
# Wine's own build tools (widl, winebuild, wrc...), for this machine
if [ ! -x "$tools/tools/winebuild/winebuild" ]; then
	mkdir -p "$tools"
	(cd "$tools" && CC=clang "$here/wine/configure" --enable-win64 --without-x --without-freetype >configure.log 2>&1 &&
		make -j"$(nproc)" __tooldeps__ >tools.log 2>&1)
fi
# wrc finds locale.nls in nls/ beside its own build tree
mkdir -p "$tools/nls"
for f in "$here"/wine/nls/*.nls; do ln -sf "$f" "$tools/nls/"; done
mkdir -p "$b"
cd "$b"
if [ ! -f Makefile ]; then
	PKG_CONFIG_LIBDIR=/nonexistent \
	CC="clang --target=x86_64-unknown-freebsd15.0 --sysroot=$sys" LDFLAGS="-fuse-ld=lld" \
	i386_CC="clang --target=i386-windows" x86_64_CC="clang --target=x86_64-windows" \
	"$here/wine/configure" --host=x86_64-unknown-freebsd15.0 --build=x86_64-pc-linux-gnu --prefix=/usr/local \
		--with-wine-tools="$tools" --enable-archs=i386,x86_64 \
		--without-x --without-freetype --without-gnutls --without-wayland --without-vulkan --without-opencl \
		--without-gstreamer --without-pulse --without-alsa --without-cups --without-dbus --without-sane \
		--without-usb --without-v4l2 --without-krb5 --without-netapi --without-pcap --without-sdl --without-udev \
		--without-unwind --without-ffmpeg --without-capi --without-gphoto --without-inotify --without-pcsclite \
		--without-oss --without-fontconfig --without-gssapi >configure.log 2>&1 || { tail -20 configure.log >&2; exit 1; }
fi
make -j"$(nproc)" >build.log 2>&1 || { grep -m5 'error' build.log >&2; exit 1; }
rm -rf "$obj/wine-install"
make install DESTDIR="$obj/wine-install" >install.log 2>&1
w=$obj/wine-install
# no debug information: it is most of the size
find "$w" -type f \( -name '*.so' -o -name '*.dll' -o -name '*.exe' -o -name '*.drv' -o -name '*.sys' -o -perm -u+x \) \
	-exec llvm-strip --strip-debug {} + 2>/dev/null || :
# the FreeBSD libraries its programs need, by DT_NEEDED, from the same base
todo=$(find "$w/usr/local/bin" "$w/usr/local/lib/wine/x86_64-unix" -type f)
done=
while [ -n "$todo" ]; do
	set -- $todo
	f=$1; shift; todo=$*
	case " $done " in *" $f "*) continue;; esac
	done="$done $f"
	for lib in $(llvm-readelf -d "$f" 2>/dev/null | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do
		for dir in lib usr/lib; do
			[ -e "$sys/$dir/$lib" ] || continue
			[ -e "$w/$dir/$lib" ] || { mkdir -p "$w/$dir"; cp -p "$sys/$dir/$lib" "$w/$dir/"; todo="$todo $sys/$dir/$lib"; }
			break
		done
	done
done
du -sh "$w"
ls -l "$obj/wine-install/usr/local/bin/wine"
