#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# DXVK and VKD3D-Proton for Noel's Wine, from source with clang: tools/dxvk.sh. their own releases are made with GCC and
# have its libstdc++ and libgcc inside. here it is LLVM's libc++ and compiler-rt, from llvm-mingw's libraries
# needs meson, ninja, git, glslang (GLSLANG is its directory) and the LLVM 19 packages; into $NOEL_OBJ/dxvk/clang
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$(dirname "$(dirname "$here")")/obj-noel}
dxvk=3.2.1 vkd3d=3.2 llvm=${LLVM:-/usr/local/llvm19/bin} j=${JOBS:-3}
d=$obj/dxvk-src o=$obj/dxvk/clang
export PATH=$d/bin:$obj/own/rifle/bin:/usr/bin:/bin:/usr/local/bin:${GLSLANG:-/usr/local/bin}
[ "$(cat "$o/done" 2>/dev/null)" = "$dxvk $vkd3d" ] && exit 0
mkdir -p "$d/bin" "$o"
[ -d "$d/llvm-mingw" ] || {
	r=20250114 n=llvm-mingw-20250114-ucrt-ubuntu-20.04-x86_64
	[ -s "$d/$n.tar.xz" ] || curl -fsSL -o "$d/$n.tar.xz" https://github.com/mstorsjo/llvm-mingw/releases/download/$r/$n.tar.xz
	mkdir -p "$d/x"; tar -C "$d/x" -xf "$d/$n.tar.xz" $n/generic-w64-mingw32 $n/x86_64-w64-mingw32 $n/i686-w64-mingw32 $n/lib/clang
	mv "$d/x/$n" "$d/llvm-mingw"
}
s=$d/llvm-mingw rt=$(ls -d "$d"/llvm-mingw/lib/clang/*)
for a in x86_64 i686; do
	t=$a-w64-mingw32
	for c in clang:gcc clang++:g++; do
		cat >"$d/bin/$t-${c##*:}" <<W
#!/bin/sh
exec $llvm/${c%%:*} --target=$t --sysroot=$s/$t -resource-dir=$rt -idirafter $s/generic-w64-mingw32/include -stdlib=libc++ -rtlib=compiler-rt -unwindlib=libunwind -fuse-ld=lld -Wno-unused-command-line-argument "\$@"
W
	done
	for x in ar strip; do printf '#!/bin/sh\nexec %s/llvm-%s "$@"\n' $llvm $x >"$d/bin/$t-$x"; done
	printf '#!/bin/sh\nexec %s/llvm-windres --target=%s --preprocessor=%s --preprocessor-arg=-E --preprocessor-arg=-xc-header --preprocessor-arg=-DRC_INVOKED=1 "$@"\n' $llvm $t "$d/bin/$t-gcc" >"$d/bin/$t-windres"
	case $a in i686) w=-m32;; *) w=-m64;; esac
	printf '#!/bin/sh\nexec %s/wine-tools/tools/widl/widl %s "$@"\n' "$obj" $w >"$d/bin/$t-widl"
done
ln -sf "$(command -v python3 || ls /usr/local/bin/python3.[0-9]* | grep -v config | tail -1)" "$d/bin/python3"
chmod 755 "$d"/bin/*-*
[ -d "$d/dxvk" ] || git clone -q --recursive --depth 1 --shallow-submodules -b v$dxvk https://github.com/doitsujin/dxvk "$d/dxvk"
[ -d "$d/vkd3d" ] || git clone -q --recursive --depth 1 --shallow-submodules -b v$vkd3d https://github.com/HansKristian-Work/vkd3d-proton "$d/vkd3d"
for p in dxvk vkd3d; do
	for a in 64:x86_64 32:i386; do
		b=$d/$p-${a%%:*}
		[ -d "$b" ] || meson setup --cross-file "$d/$p/build-win${a%%:*}.txt" --buildtype release --strip "$b" "$d/$p" >"$b.log" 2>&1 || { tail -20 "$b.log" >&2; rm -rf "$b"; exit 1; }
		nice ninja -j"$j" -C "$b" >>"$b.log" 2>&1 || { grep -A6 -E 'error|FAILED' "$b.log" | head -30 >&2; exit 1; }
		mkdir -p "$o/${a##*:}-windows"
		find "$b" -name '*.dll' -exec cp {} "$o/${a##*:}-windows/" \;
	done
done
for f in "$o"/*-windows/*.dll; do "$llvm/llvm-strip" "$f"; done
echo "$dxvk $vkd3d" >"$o/done"
