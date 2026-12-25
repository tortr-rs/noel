#!/bin/sh
# wine for noel, wow64, into $obj/wine-install. run by ./build.sh amd64 wine
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$HOME/obj-noel}
tools=$obj/wine-tools
b=${WINE_BUILD:-$obj/wine-build}
# freebsd host: / is the sysroot
if case $(uname -s) in FreeBSD|Noel) ;; *) false;; esac; then
	sys=/ build=x86_64-unknown-freebsd15.0 sysroot=
else
	sys=$obj/fbsdbase/root build=x86_64-pc-linux-gnu sysroot="--sysroot=$sys"
	[ -f "$sys/usr/lib/libc.so" ] || "$here/tools/fbsdbase.sh"
fi
# what Chamesle changes in Wine
git -C "$here/wine" apply --check "$here/tools/wine.patch" 2>/dev/null && git -C "$here/wine" apply "$here/tools/wine.patch"
git -C "$here/wine" apply --check -R "$here/tools/wine.patch" || { echo "wine.patch does not fit this Wine" >&2; exit 1; }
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
	(cd "$tools" && CC=clang i386_CC="$pe --target=i386-windows" x86_64_CC="$pe --target=x86_64-windows" CPPFLAGS=-I/usr/local/include LDFLAGS=-L/usr/local/lib PKG_CONFIG_LIBDIR=/usr/local/libdata/pkgconfig:/usr/libdata/pkgconfig "$here/wine/configure" --enable-win64 --without-x >configure.log 2>&1 &&
		make -j"$(nproc)" __tooldeps__ >tools.log 2>&1)
fi
# wrc wants nls/ next to it
mkdir -p "$tools/nls"
for f in "$here"/wine/nls/*.nls; do ln -sf "$f" "$tools/nls/"; done
mkdir -p "$b"
cd "$b"
if [ ! -f Makefile ]; then
	# X, fonts, Vulkan, OpenGL and TLS are looked for when a program wants them: their headers are needed here, the
	# libraries come with the packages of a desktop
	PKG_CONFIG_LIBDIR=$sys/usr/local/libdata/pkgconfig:$sys/usr/libdata/pkgconfig \
	CC="clang --target=x86_64-unknown-freebsd15.0 $sysroot" CPPFLAGS="-I$sys/usr/local/include" \
	LDFLAGS="-fuse-ld=lld -L$sys/usr/local/lib" \
	i386_CC="$pe --target=i386-windows" x86_64_CC="$pe --target=x86_64-windows" \
	"$here/wine/configure" --host=x86_64-unknown-freebsd15.0 --build=$build --prefix=/usr/local \
		--with-wine-tools="$tools" --enable-archs=i386,x86_64 --disable-tests \
		--with-x --with-freetype --with-fontconfig --with-gnutls --with-vulkan --with-opengl --with-oss \
		--without-wayland --without-opencl \
		--without-gstreamer --without-pulse --without-alsa --without-cups --without-dbus --without-sane \
		--without-usb --without-v4l2 --without-krb5 --without-netapi --without-pcap --without-sdl --without-udev \
		--without-unwind --without-ffmpeg --without-capi --without-gphoto --without-inotify --without-pcsclite \
		--without-gssapi --without-hwloc >configure.log 2>&1 || { tail -20 configure.log >&2; exit 1; }
fi
make -j"${JOBS:-$(nproc)}" >build.log 2>&1 || { grep -m5 'error' build.log >&2; exit 1; }
w=${WINE_INSTALL:-$obj/wine-install}
rm -rf "$w"
make install DESTDIR="$w" >install.log 2>&1
# debug info is most of the size
find "$w" -type f \( -name '*.so' -o -name '*.dll' -o -name '*.exe' -o -name '*.drv' -o -name '*.sys' -o -perm -u+x \) \
	-exec llvm-strip --strip-debug {} + 2>/dev/null || :
# import libraries are for building programs
find "$w/usr/local/lib/wine" -name '*.a' -delete
# DXVK and VKD3D-Proton, their releases: ntdll's loader takes them where the card's Vulkan is good enough
dxvk=3.2.1 vkd3d=3.2
g=https://github.com raw=https://raw.githubusercontent.com
get() { [ -f "$obj/dxvk/$1" ] || curl -fL -o "$obj/dxvk/$1" "$2"; }
mkdir -p "$obj/dxvk"
get dxvk-$dxvk.tar.gz $g/doitsujin/dxvk/releases/download/v$dxvk/dxvk-$dxvk.tar.gz
get vkd3d-proton-$vkd3d.tar.zst $g/HansKristian-Work/vkd3d-proton/releases/download/v$vkd3d/vkd3d-proton-$vkd3d.tar.zst
get LICENSE.dxvk $raw/doitsujin/dxvk/v$dxvk/LICENSE
get LICENSE.vkd3d-proton $raw/HansKristian-Work/vkd3d-proton/v$vkd3d/LICENSE
rm -rf "$obj/dxvk/x"; mkdir -p "$obj/dxvk/x"
tar -xf "$obj/dxvk/dxvk-$dxvk.tar.gz" -C "$obj/dxvk/x"
tar -xf "$obj/dxvk/vkd3d-proton-$vkd3d.tar.zst" -C "$obj/dxvk/x"
d=$w/usr/local/lib/wine/dxvk
mkdir -p "$d/x86_64-windows" "$d/i386-windows"
cp "$obj/dxvk/x/dxvk-$dxvk/x64/"*.dll "$obj/dxvk/x/vkd3d-proton-$vkd3d/x64/"*.dll "$d/x86_64-windows/"
cp "$obj/dxvk/x/dxvk-$dxvk/x32/"*.dll "$obj/dxvk/x/vkd3d-proton-$vkd3d/x86/"*.dll "$d/i386-windows/"
cp "$obj/dxvk/LICENSE.dxvk" "$obj/dxvk/LICENSE.vkd3d-proton" "$here/wine/COPYING.LIB" "$d/"
chmod 644 "$d"/*-windows/*.dll "$d"/COPYING.LIB "$d"/LICENSE.*
"$tools/tools/winebuild/winebuild" --builtin "$d"/*-windows/*.dll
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
# what a user's first .exe starts with. it is made by running this Wine, so only where that is possible
case $(uname -s) in FreeBSD|Noel) sh "$here/tools/wine-prefix.sh" "$w/usr/local" >prefix.log 2>&1 || { tail -5 prefix.log >&2; exit 1; };; esac
# the image the kernel mounts (imgact_pe): kept beside it as wine.tar, not compressed, tarfs reads it at random
tar --format ustar --uid 0 --gid 0 --uname root --gname wheel -C "$w/usr/local" -cf "${WINE_TAR:-$obj/wine.tar}" bin lib share
ls -l "${WINE_TAR:-$obj/wine.tar}"
