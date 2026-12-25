#!/bin/sh
# wine for noel, wow64, into $obj/wine-install. run by ./build.sh amd64 wine
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$HOME/obj-noel}
tools=$obj/wine-tools
b=$obj/wine-build
# freebsd host: / is the sysroot
if case $(uname -s) in FreeBSD|Noel) ;; *) false;; esac; then
	sys=/ build=x86_64-unknown-freebsd15.0 sysroot=
else
	sys=$obj/fbsdbase/root build=x86_64-pc-linux-gnu sysroot="--sysroot=$sys"
	[ -f "$sys/usr/lib/libc.so" ] || "$here/tools/fbsdbase.sh"
fi
# base lld is elf only
mkdir -p "$obj/hostbin"
llvm=$(ls -d /usr/local/llvm*/bin 2>/dev/null | sort -V | tail -1)
for t in lld-link llvm-dlltool; do
	command -v $t >/dev/null || ln -sf "$llvm/$t" "$obj/hostbin/$t"
done
# gnu make syntax: rifle make, never gmake
rifle=${RIFLE:-$HOME/src/rifle/rifle}
ln -sf "$rifle" "$obj/hostbin/make"
ln -sf "$rifle" "$obj/hostbin/gmake"
PATH=$obj/hostbin:$PATH
# base clang has no stddef.h
pe=clang
[ -x "$llvm/clang" ] && pe=$llvm/clang
command -v nproc >/dev/null || nproc() { sysctl -n hw.ncpu; }
# widl, winebuild, wrc for the build host
if [ ! -x "$tools/tools/winebuild/winebuild" ]; then
	mkdir -p "$tools"
	(cd "$tools" && CC=clang i386_CC="$pe --target=i386-windows" x86_64_CC="$pe --target=x86_64-windows" "$here/wine/configure" --enable-win64 --without-x --without-freetype >configure.log 2>&1 &&
		make -j"$(nproc)" __tooldeps__ >tools.log 2>&1)
fi
# wrc wants nls/ next to it
mkdir -p "$tools/nls"
for f in "$here"/wine/nls/*.nls; do ln -sf "$f" "$tools/nls/"; done
mkdir -p "$b"
cd "$b"
if [ ! -f Makefile ]; then
	PKG_CONFIG_LIBDIR=/nonexistent \
	CC="clang --target=x86_64-unknown-freebsd15.0 $sysroot" LDFLAGS="-fuse-ld=lld" \
	i386_CC="$pe --target=i386-windows" x86_64_CC="$pe --target=x86_64-windows" \
	"$here/wine/configure" --host=x86_64-unknown-freebsd15.0 --build=$build --prefix=/usr/local \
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
# debug info is most of the size
find "$w" -type f \( -name '*.so' -o -name '*.dll' -o -name '*.exe' -o -name '*.drv' -o -name '*.sys' -o -perm -u+x \) \
	-exec llvm-strip --strip-debug {} + 2>/dev/null || :
# freebsd libs by DT_NEEDED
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
			[ -e "$w/$dir/$lib" ] || { mkdir -p "$w/$dir"; cp "$sys/$dir/$lib" "$w/$dir/"; todo="$todo $sys/$dir/$lib"; }
			break
		done
	done
done
# the image the kernel mounts (imgact_pe): kept beside it as wine.tar, not compressed, tarfs reads it at random
tar --format ustar --uid 0 --gid 0 --uname root --gname wheel -C "$w/usr/local" -cf "$obj/wine.tar" bin lib share
ls -l "$obj/wine.tar"
