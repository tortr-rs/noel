#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# Build the GPU modules for Noel (amd64) into $obj/gpu:
#   drm-kmod (6.12-lts): dmabuf, ttm, drm, i915kms        ~/src/drm-kmod
#   NVIDIA's FreeBSD driver: nvidia, nvidia-modeset, nvidia-drm
# NVIDIA's driver is downloaded from nvidia.com (its own license) and kept out of git.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$HOME/obj-noel}
nv=${NVIDIA_VERSION:-620.85.02}
kern=$obj$HOME/src/freebsd-src/amd64.amd64$here/sys/NOEL
drm=${DRMKMOD:-$HOME/src/drm-kmod}
out=$obj/gpu
mkdir -p "$out" "$obj/nvidia/dl" "$obj/bsdsrctop"

[ -d "$drm" ] || git clone -q --depth 1 -b 6.12-lts https://github.com/freebsd/drm-kmod.git "$drm"
# ours on top, once
if patch -d "$drm" -p1 -N -C -s <"$here/tools/drm-kmod.patch" >/dev/null 2>&1; then patch -d "$drm" -p1 -N -s <"$here/tools/drm-kmod.patch"
else patch -d "$drm" -p1 -R -C -s <"$here/tools/drm-kmod.patch" >/dev/null || { echo "drm-kmod.patch does not apply" >&2; exit 1; }; fi
"$here/build.sh" amd64 buildenv BUILDENV_SHELL="env MAKEOBJDIRPREFIX=$obj/drm-kmod bmake -j$(nproc) -C $drm \
	SYSDIR=$here/sys KERNBUILDDIR=$kern KMODS='dmabuf ttm drm i915' obj all"
find "$obj/drm-kmod" -name '*.ko' -exec cp {} "$out/" \;

t=NVIDIA-FreeBSD-x86_64-$nv
[ -f "$obj/nvidia/dl/$t.tar.xz" ] || curl -s -o "$obj/nvidia/dl/$t.tar.xz" \
	"https://download.nvidia.com/XFree86/FreeBSD-x86_64/$nv/$t.tar.xz"
rm -rf "$obj/nvidia/src" && mkdir -p "$obj/nvidia/src"
tar -xJf "$obj/nvidia/dl/$t.tar.xz" -C "$obj/nvidia/src"
n=$obj/nvidia/src/$t/src
# its conftests call undeclared functions on purpose, which clang 16+ refuses
sed -i 's|^\(NV_CONFTEST_CFLAGS = \\\)$|\1\n        -Wno-error=implicit-function-declaration -Wno-implicit-function-declaration -Wno-error=int-conversion \\|' \
	"$n/nvidia-drm/Makefile"
ln -sfn "$here/sys" "$obj/bsdsrctop/sys"
ln -sfn "$HOME/src/freebsd-src/include" "$obj/bsdsrctop/include"
"$here/build.sh" amd64 buildenv BUILDENV_SHELL="env -u MAKEOBJDIRPREFIX bmake -C $n SYSDIR=$here/sys KERNBUILDDIR=$kern all"
"$here/build.sh" amd64 buildenv BUILDENV_SHELL="env -u MAKEOBJDIRPREFIX bmake -C $n/nvidia-drm SYSDIR=$here/sys \
	KERNBUILDDIR=$kern DRMKMODDIR=$drm BSDSRCTOP=$obj/bsdsrctop WERROR= all"
find "$n" -name '*.ko' -exec cp {} "$out/" \;
ls "$out"
