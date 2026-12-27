#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# Pack chamesle.img: GPT, an ESP with mag-boot, and a UFS root: Chamesle's
# live ISO root with the Noel kernel in place of Linux's.
#   tools/isoroot.sh chamesle.iso; tools/fbsdbase.sh; tools/mkimg.sh [OUT.img]
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$HOME/obj-noel}
fbsd=$obj$HOME/src/freebsd-src/amd64.amd64
kern=$fbsd$here/sys/NOEL
tools=$fbsd/tmp/legacy/bin
src=${CHAMESLE_SRC:-$HOME/src}
out=$obj/image
img=${1:-$out/chamesle.img}

[ -d "$out/root" ] && chmod -R u+w "$out/root"
rm -rf "$out/root" "$out/esp"
mkdir -p "$out"
umask 022
r=$out/root

# Chamesle: the live ISO's root, as it is (tools/isoroot.sh unpacks it), less
# the Linux kernel, its modules and its firmware. Noel runs it with its Linux ABI
unshare -Ur cp -a "${ISOROOT:-$obj/isoroot/root}" "$r"	# root of a user namespace reads bbsuid (4111)
rm -rf "$r"/boot/* "$r"/lib/modules "$r"/lib/firmware
mkdir -p "$r/boot/kernel" "$r/boot/modules" "$r/boot/firmware"

# what Noel needs underneath, in place of what only works on Linux: noelctl (native: the
# GPT, mounts, the UEFI entry, kldload), the installer on it, and OpenRC services
cc="clang --target=x86_64-unknown-freebsd15.0 -std=gnu11 -O2 -w -static -nostdlib -ffreestanding \
	-fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -fno-pie -ffunction-sections \
	-fdata-sections -fuse-ld=lld -Wl,--gc-sections -Wl,-s -Wl,-z,norelro"
$cc -I"$src/mag" -o "$r/usr/bin/noelctl" "$here/tools/noelctl.c"
install -m 755 "$here/tools/chamesle-install" "$r/usr/bin/chamesle-install"
cp -R "$here/files/." "$r/"
# FreeBSD's own ifconfig, wpa_supplicant, dhclient, route, pfctl, kbdcontrol... with ld-elf.so.1 and their
# libraries (tools/fbsdbase.sh). they take the names of busybox's Linux ones: the links go, busybox stays
[ -d "$obj/fbsd-stage" ] || "$here/tools/fbsdbase.sh"
cp -a --remove-destination "$obj/fbsd-stage/." "$r/"
# dhclient's privilege-separation user
grep -q '^_dhcp:' "$r/etc/passwd" || echo '_dhcp:x:65:65:dhcp programs:/var/empty:/sbin/nologin' >>"$r/etc/passwd"
grep -q '^_dhcp:' "$r/etc/group" || echo '_dhcp:x:65:' >>"$r/etc/group"
mkdir -p "$r/var/empty" "$r/var/db"
lv() { l=$1; shift; for s; do ln -sf "/etc/init.d/$s" "$r/etc/runlevels/$l/$s"; done; }
# Linux-only: devtmpfs, eudev, the RTC, modprobe, Linux's sysctl and random, nftables, dhcpcd, iwd
for s in devfs dmesg udev udev-trigger udev-settle udev-postmount hwclock modules sysctl seedrng swap \
	loadkeys nftables dhcpcd iwd syslog; do
	rm -f "$r"/etc/runlevels/*/"$s"
done
lv sysinit noel-fs
lv boot noel-modules noel-keymap noel-pf
lv default noel-net noel-wifi
printf '\nrc_verbose="YES"\n' >>"$r/etc/rc.conf"
# root's shell is rifle's sh: rifle is sh when its name is
mkdir -p "$r/usr/lib/rifle"
ln -sf /usr/bin/rifle "$r/usr/lib/rifle/sh"
sed -i 's|^\(root:[^:]*:0:0:[^:]*:/root:\).*|\1/usr/lib/rifle/sh|' "$r/etc/passwd"
grep -qx /usr/lib/rifle/sh "$r/etc/shells" || echo /usr/lib/rifle/sh >>"$r/etc/shells"

# Wine, upstream from ~/src/noel/wine built from source, is part of the kernel: wine.tar goes beside it, and it
# mounts that on wine/ there. Its FreeBSD libraries go in the root
if [ -f "$obj/wine.tar" ]; then
	mkdir -p "$r/boot/kernel/wine"
	cp "$obj/wine.tar" "$r/boot/kernel/"
	for d in lib usr/lib; do [ -d "$obj/wine-install/$d" ] && mkdir -p "$r/$d" && cp -a "$obj/wine-install/$d/." "$r/$d/"; done
fi

# GPU modules (tools/gpu.sh) and firmware (tools/firmware.sh)
[ -d "$obj/gpu" ] && cp "$obj"/gpu/*.ko "$r/boot/modules/" && "$tools/kldxref" "$r/boot/modules"
[ -d "$obj/firmware" ] && cp -R "$obj/firmware/." "$r/boot/firmware/"

# Noel, with the Linuxulator loaded before init (the ISO's programs carry no
# ELF brand: an unbranded ELF file is a Linux one) and ntsync for Wine
cp "$kern/kernel" "$r/boot/kernel/"
find "$kern/modules" -name '*.ko' -exec cp {} "$r/boot/kernel/" \;
"$tools/kldxref" "$r/boot/kernel"
cat >"$r/boot/loader.rc" <<EOF
set console="efi"
set boot_serial=NO
set boot_multicons=NO
set hw.uart.console=""
set autoboot_delay=0
set vfs.root.mountfrom=ufs:/dev/gpt/noellive
set vfs.root.mountfrom.options=rw
set kern.elf64.fallback_brand=3
set compat.linux.debug=0
load /boot/kernel/kernel
load /boot/kernel/linux_common.ko
load /boot/kernel/linux64.ko
load /boot/kernel/bsdpers.ko
load /boot/kernel/linprocfs.ko
load /boot/kernel/linsysfs.ko
load /boot/kernel/ntsync.ko
boot
EOF

# OpenRC's boot on the screen: busybox init's console output does not reach it on Noel
sed -i 's|^\(::[a-z]*:/sbin/openrc [a-z]*\)$|\1 >/dev/ttyv0 2>\&1|' "$r/etc/inittab"

# busybox login cannot learn its tty's name on Noel ("UNKNOWN"), so a securetty
# list would keep root out everywhere: without the file, root logs in on any tty
rm -f "$r/etc/securetty"

# Noel's consoles are ttyv0 to ttyv5 (vt speaks xterm), its serial port ttyu0
sed -i '/^tty[1-6]::/d; s/ttyS0/ttyu0/g' "$r/etc/inittab"
for n in 0 1 2 3 4 5; do
	echo "ttyv$n::respawn:/sbin/agetty --autologin root --noclear ttyv$n xterm"
done >>"$r/etc/inittab"

# the ESP: mag-boot, and FreeBSD's loader.efi for it to chainload
mkdir -p "$out/esp/EFI/BOOT" "$out/esp/EFI/noel" "$out/esp/boot"
(cd "$src/mag" && ./build.sh efi)
cp "$src/mag/BOOTX64.EFI" "$src/mag/BOOTIA32.EFI" "$out/esp/EFI/BOOT/"
cp "$fbsd/stand/efi/loader_simp/loader_simp.efi" "$out/esp/EFI/noel/loader.efi"
cat >"$out/esp/boot/mag.cfg" <<'EOF'
set default=0
set timeout=3
menuentry "Chamesle t1 (Noel 1.0.0)" {
    chainload /EFI/noel/loader.efi
}
menuentry "Chamesle t1 (Noel 1.0.0), without GPU drivers" {
    chainload /EFI/noel/loader.efi
    options module_path=/boot/kernel
}
menuentry "Chamesle t1 (Noel 1.0.0), single user" {
    chainload /EFI/noel/loader.efi
    options boot_single=YES module_path=/boot/kernel
}
EOF

# everything root's: an mtree spec with uid and gid 0
{ echo "/set uid=0 gid=0"; (cd "$r" && "$tools/nmtree" -c -k type,mode,link,size -p .); } >"$out/root.mtree"
chmod -R u+r "$r"	# setuid programs with no read bit (bbsuid): the spec keeps their modes
"$tools/makefs" -t ffs -B little -o version=2 -b 25% -f 25% -F "$out/root.mtree" "$out/root.ufs" "$r"
"$tools/makefs" -t msdos -o fat_type=16 -s 64m "$out/esp.img" "$out/esp"
"$tools/mkimg" -s gpt -p efi:="$out/esp.img" -p freebsd-ufs/noellive:="$out/root.ufs" -o "$img"
ls -l "$img"
