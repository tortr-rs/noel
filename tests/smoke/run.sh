#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# Boot Noel in QEMU with tests/smoke/init.c as PID 1 and check its output.
# Needs ./build.sh (kernel, host tools) and stand/efi built first.
set -e
here=$(cd "$(dirname "$0")" && pwd)
obj=${NOEL_OBJ:-$HOME/obj-noel}
fbsd=$obj$HOME/src/freebsd-src/amd64.amd64
kern=$fbsd$HOME/src/noel/sys/NOEL
tools=$fbsd/tmp/legacy/bin
ovmf=${OVMF:-/usr/share/edk2/x64}
out=${SMOKE_OUT:-$obj/smoke}

rm -rf "$out" && mkdir -p "$out/root/boot/kernel" "$out/root/sbin" \
	"$out/root/dev" "$out/root/tmp" "$out/esp/EFI/BOOT"
umask 022

clang --target=x86_64-unknown-freebsd15.0 -static -nostdlib -ffreestanding \
	-fno-stack-protector -O2 -Wall -fuse-ld=lld -Wl,-e,_start \
	-o "$out/root/sbin/init" "$here/init.c"

cp "$kern/kernel" "$out/root/boot/kernel/"
find "$kern/modules" -name '*.ko' -exec cp {} "$out/root/boot/kernel/" \;
cat >"$out/root/boot/loader.rc" <<EOF
set console=comconsole
set autoboot_delay=0
set vfs.root.mountfrom=ufs:/dev/gpt/noelroot
load /boot/kernel/kernel
boot
EOF
cp "$fbsd/stand/efi/loader_simp/loader_simp.efi" "$out/esp/EFI/BOOT/BOOTX64.EFI"

"$tools/makefs" -t ffs -B little -o version=2 -s 128m "$out/root.ufs" "$out/root"
"$tools/makefs" -t msdos -o fat_type=16 -s 32m "$out/esp.img" "$out/esp"
"$tools/mkimg" -s gpt -p efi:="$out/esp.img" \
	-p freebsd-ufs/noelroot:="$out/root.ufs" -o "$out/disk.img"

cp "$ovmf/OVMF_VARS.4m.fd" "$out/vars.fd"
accel=tcg
[ -w /dev/kvm ] && accel=kvm
timeout 180 qemu-system-x86_64 -machine q35,accel=$accel -m 1024 -nographic \
	-drive if=pflash,format=raw,readonly=on,file="$ovmf/OVMF_CODE.4m.fd" \
	-drive if=pflash,format=raw,file="$out/vars.fd" \
	-drive if=virtio,format=raw,file="$out/disk.img" \
	-no-reboot </dev/null | tee "$out/console.log" || true

grep -q '== NOEL SMOKE OK' "$out/console.log"
