#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# Build Noel on a Linux host with FreeBSD's tools/build/make.py.
#   ./build.sh [amd64|i386] [make targets...]   default: amd64 buildkernel
# FREEBSD_SRC: full FreeBSD tree, only for the host tools (bmake, config...).
set -e
here=$(cd "$(dirname "$0")" && pwd)
src=${FREEBSD_SRC:-$HOME/src/freebsd-src}
obj=${NOEL_OBJ:-$HOME/obj-noel}
arch=${1:-amd64}
[ $# -gt 0 ] && shift
[ $# -gt 0 ] || set -- kernel-toolchain buildkernel
# ./build.sh amd64 wine: Wine from wine/, natively for Noel (tools/wine.sh)
[ "$*" = wine ] && exec "$here/tools/wine.sh"

# buildenv refuses -j: give the shell inside it its own.
jobs=-j$(nproc)
case " $* " in *" buildenv "*) jobs= ;; esac

# modules find their sources under SRCTOP: Noel's sys, FreeBSD's include
mkdir -p "$obj/bsdsrctop"
ln -sfn "$here/sys" "$obj/bsdsrctop/sys"
ln -sfn "$src/include" "$obj/bsdsrctop/include"

# FreeBSD wants time(1) as a program; it only runs the command.
mkdir -p "$obj/hostbin"
printf '#!/bin/sh\nexec "$@"\n' >"$obj/hostbin/time"
chmod 755 "$obj/hostbin/time"
ln -sf /usr/bin/ld.lld "$obj/hostbin/ld"
ln -sf /usr/bin/ld.lld "$obj/hostbin/ld.lld"
# the kernel and module builds call size, nm, objcopy and the rest by name: LLVM's, whatever else is in PATH
for t in size nm objcopy strip ar ranlib readelf objdump; do ln -sf "/usr/bin/llvm-$t" "$obj/hostbin/$t"; done

# NO_WERROR is for host tools only (new glibc warnings); the kernel keeps -Werror.
# STRIP, AR, NM, CC, OBJCOPY... from the shell mean other things to bmake.
cd "$src"
exec env -u STRIP -u AR -u NM -u CC -u CXX -u CFLAGS -u OBJCOPY -u OBJDUMP \
	-u READELF -u RANLIB \
	LD=/usr/bin/ld.lld XLD=/usr/bin/ld.lld \
	PATH="$obj/hostbin:$PATH" MAKEOBJDIRPREFIX="$obj" \
	python3 tools/build/make.py --host-compiler-type clang \
	--cross-bindir=/usr/bin TARGET="$arch" TARGET_ARCH="$arch" \
	${jobs} WITHOUT_CAROOT=yes NO_WERROR=yes \
	WITH_DISK_IMAGE_TOOLS_BOOTSTRAP=yes KERNCONF=NOEL \
	KERNSRCDIR="$here/sys" NOEL_SRCTOP="$obj/bsdsrctop" \
	OBJCOPY=/usr/bin/llvm-objcopy NM=/usr/bin/llvm-nm SIZE=/usr/bin/llvm-size "$@"
