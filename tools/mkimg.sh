#!/bin/sh
# Pack chamesle.img: GPT, an ESP with mag-boot, and a UFS root: Chamesle's
# live ISO root with the Noel kernel in place of Linux's.
#   tools/mkimg.sh [OUT.img]        ISOROOT: the unpacked ISO root
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$HOME/obj-noel}
fbsd=$obj$HOME/src/freebsd-src/amd64.amd64
kern=$fbsd$here/sys/NOEL
tools=$fbsd/tmp/legacy/bin
src=${CHAMESLE_SRC:-$HOME/src}
out=$obj/image
img=${1:-$out/chamesle.img}
font=${FONT:-/usr/share/fonts/TTF/JetBrainsMonoNLNerdFontMono}

[ -d "$out/root" ] && chmod -R u+w "$out/root"
rm -rf "$out/root" "$out/esp"
mkdir -p "$out"
umask 022
r=$out/root

# Chamesle: the live ISO's root, as it is (tools/isoroot.sh unpacks it), less
# the Linux kernel, its modules and its firmware. Noel runs it with its Linux ABI
unshare -Ur cp -a "${ISOROOT:-$obj/isoroot/root}" "$r"	# root of a user namespace reads bbsuid (4111)
rm -rf "$r"/boot/* "$r"/lib/modules "$r"/lib/firmware
mkdir -p "$r/boot/kernel" "$r/boot/modules" "$r/boot/firmware" "$r/usr/local/sbin"

# Noel's installer and chamesle-disk (GPT, mounts, the UEFI entry): native, in
# /usr/local/sbin, ahead of the ISO's Linux installer in PATH
cc="clang --target=x86_64-unknown-freebsd15.0 -std=gnu11 -O2 -w -static -nostdlib -ffreestanding \
	-fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -fno-pie -ffunction-sections \
	-fdata-sections -fuse-ld=lld -Wl,--gc-sections -Wl,-s -Wl,-z,norelro"
install -m 755 "$here/tools/chamesle-install" "$r/usr/local/sbin/chamesle-install"
$cc -I"$src/mag" -o "$r/usr/local/sbin/chamesle-disk" "$here/tools/chamesle-disk.c"

# GPU modules (tools/gpu.sh) and firmware (tools/firmware.sh)
[ -d "$obj/gpu" ] && cp "$obj"/gpu/*.ko "$r/boot/modules/" && "$tools/kldxref" "$r/boot/modules"
[ -d "$obj/firmware" ] && cp -R "$obj/firmware/." "$r/boot/firmware/"

# Noel, with its Linux ABI loaded before init. the ISO's programs carry no
# ELF brand: an unbranded ELF file is a Linux one
cp "$kern/kernel" "$r/boot/kernel/"
find "$kern/modules" -name '*.ko' -exec cp {} "$r/boot/kernel/" \;
"$tools/kldxref" "$r/boot/kernel"
cat >"$r/boot/loader.rc" <<EOF
set console="efi"
set autoboot_delay=0
set vfs.root.mountfrom=ufs:/dev/gpt/noelroot
set vfs.root.mountfrom.options=rw
set kern.elf64.fallback_brand=3
load /boot/kernel/kernel
load /boot/kernel/linux_common.ko
load /boot/kernel/linux64.ko
boot
EOF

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
    options module_path=/boot/kernel
}
menuentry "Chamesle t1 (Noel 1.0.0), with GPU drivers" {
    chainload /EFI/noel/loader.efi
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
"$tools/mkimg" -s gpt -p efi:="$out/esp.img" -p freebsd-ufs/noelroot:="$out/root.ufs" -o "$img"
ls -l "$img"
