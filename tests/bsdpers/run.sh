#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# boot Noel in QEMU with bsdpers.ko and run real OpenBSD and NetBSD binaries.
#   tests/bsdpers/run.sh OBSD_DIR NBSD_DIR		ARCH=i386: the 32-bit kernel, by BIOS
# OBSD_DIR holds bin/ from OpenBSD's base set, NBSD_DIR rescue/ from NetBSD's.
set -e
here=$(cd "$(dirname "$0")" && pwd)
obj=${NOEL_OBJ:-$HOME/obj-noel}
obsd=$1 nbsd=$2
arch=${ARCH:-amd64}
if [ $arch = i386 ]; then
	kern=${KERNEL:-$obj/NOEL-i386/kernel}
	ko=${BSDPERS_KO:-$obj/bsdpers32$HOME/src/noel/sys/modules/bsdpers/bsdpers.ko}
	rescue=${RESCUE:?an i386 FreeBSD /rescue/rescue}
	ct=i386
else
	kern=${KERNEL:-$obj/NOEL-HOST/kernel}
	ko=${BSDPERS_KO:-$obj/bsdpers$HOME/src/noel/sys/modules/bsdpers/bsdpers.ko}
	rescue=${RESCUE:-/rescue/rescue}
	ct=x86_64
fi
fw=${OVMF:-/usr/local/share/edk2-qemu}
out=${OUT:-$obj/bsdpers-test}

rm -rf "$out" && mkdir -p "$out/root/boot/kernel" "$out/root/dev" \
	"$out/root/tmp" "$out/root/etc" "$out/root/sbin" "$out/root/rescue" \
	"$out/root/obsd/bin" "$out/root/nbsd/rescue" "$out/esp/EFI/BOOT"
umask 022
r=$out/root

cp "$kern" "$r/boot/kernel/kernel"
cp -R /boot/lua /boot/defaults "$r/boot/"
cp "$ko" "$r/boot/kernel/"
cat >"$r/boot/loader.conf" <<EOF
console="comconsole"
autoboot_delay="0"
beastie_disable="YES"
vfs.root.mountfrom="ufs:/dev/gpt/noelroot"
bsdpers_load="YES"
compat.bsdpers.debug="${DEBUG:-1}"
machdep.uprintf_signal="1"
kern.coredump="0"
EOF
cp /boot/loader.efi "$out/esp/EFI/BOOT/BOOTX64.EFI"

cp "$rescue" "$r/rescue/rescue"
for t in sh echo mount reboot cat ls sed; do ln -s rescue "$r/rescue/$t"; done
cp "$obsd"/bin/* "$r/obsd/bin/"
cp "$nbsd/rescue/sh" "$r/nbsd/rescue/rescue"
for t in sh echo ls cat date pwd mkdir df sleep cp mv rm ln chmod expr \
    hostname test kill; do
	ln -s rescue "$r/nbsd/rescue/$t"
done
clang --target=$ct-unknown-netbsd -static -nostdlib -ffreestanding \
	-fno-stack-protector -O1 -fno-pic -fuse-ld=lld -Wl,-e,_start \
	-o "$r/nbsd/new" "$here/nbsd-new.c"
[ -n "$ODYN" ] && mkdir -p "$r/compat/openbsd" && cp -RP "$ODYN"/. "$r/compat/openbsd/"
[ -n "$NDYN" ] && mkdir -p "$r/compat/netbsd" && cp -RP "$NDYN"/. "$r/compat/netbsd/"
echo "hello from a file" >"$r/etc/motd"
cp "${INIT:-$here/init.sh}" "$r/sbin/init"
chmod 755 "$r/sbin/init"

[ $arch = i386 ] || makefs -t ffs -B little -o version=2 -s 256m "$out/root.ufs" "$r"
if [ $arch = i386 ]; then
	cp /boot/loader "$r/boot/loader"
	makefs -t ffs -B little -o version=2 -s 256m "$out/root.ufs" "$r"
	mkimg -s gpt -b /boot/pmbr -p freebsd-boot:=/boot/gptboot \
	    -p freebsd-ufs/noelroot:="$out/root.ufs" -o "$out/disk.img"
	timeout ${TIMEOUT:-900} qemu-system-i386 -m 1024 -nographic \
	    -drive format=raw,file="$out/disk.img" \
	    -no-reboot </dev/null >"$out/console.log" 2>&1 || true
else
	makefs -t msdos -o fat_type=16 -s 32m "$out/esp.img" "$out/esp"
	mkimg -s gpt -p efi:="$out/esp.img" -p freebsd-ufs/noelroot:="$out/root.ufs" \
	    -o "$out/disk.img"
	cp "$fw/QEMU_UEFI_VARS-x86_64.fd" "$out/vars.fd"
	timeout ${TIMEOUT:-900} qemu-system-x86_64 -machine q35 -m 1024 -nographic \
	    -drive if=pflash,format=raw,readonly=on,file="$fw/QEMU_UEFI_CODE-x86_64.fd" \
	    -drive if=pflash,format=raw,file="$out/vars.fd" \
	    -drive if=virtio,format=raw,file="$out/disk.img" \
	    -no-reboot </dev/null >"$out/console.log" 2>&1 || true
fi
tr -d '\r' <"$out/console.log" >"$out/console.txt"
grep '^== ' "$out/console.txt" || true
! grep -q '^== FAIL' "$out/console.txt" && grep -q '^== DONE' "$out/console.txt"
