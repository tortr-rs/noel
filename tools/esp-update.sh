#!/bin/sh
# Stage an update of a Chamesle stick on its ESP, without writing it whole:
#   tools/esp-update.sh ESP-MOUNTPOINT ESP-PARTUUID
# The next boot runs tools/esp-update.c as init with the ESP as root: it puts
# the new con and mag on the UFS root, restores the normal boot, reboots.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$HOME/obj-noel}
src=${CHAMESLE_SRC:-$HOME/src}
kern=$obj$HOME/src/freebsd-src/amd64.amd64$here/sys/NOEL
esp=$1 uuid=$2
[ -d "$esp/EFI" ] && [ -n "$uuid" ] || { echo "usage: $0 ESP-MOUNTPOINT ESP-PARTUUID" >&2; exit 2; }

cc="clang --target=x86_64-unknown-freebsd15.0 -std=gnu11 -O2 -w -static -nostdlib -ffreestanding \
	-fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -fno-pie -ffunction-sections \
	-fdata-sections -fuse-ld=lld -Wl,--gc-sections -Wl,-s -Wl,-z,norelro"
mkdir -p "$esp/update" "$esp/mnt" "$esp/dev" "$esp/boot/kernel"
$cc -Wl,-e,_start -o "$esp/update/init" "$here/tools/esp-update.c"
$cc -o "$esp/update/newcon" "$src/con/con.c"
$cc -o "$esp/update/newmag" "$src/mag/mag.c"
cp "$kern/kernel" "$esp/boot/kernel/kernel"
sed -n '/^set default=0$/,/^EOF$/p' "$here/tools/mkimg.sh" | sed '$d' >"$esp/update/mag.cfg"
cat >"$esp/boot/loader.rc" <<EOT
set console="comconsole efi"
set autoboot_delay=0
set vfs.root.mountfrom=msdosfs:/dev/gptid/$uuid
set vfs.root.mountfrom.options=rw
set init_path=/update/init
load /boot/kernel/kernel
boot
EOT
cp "$esp/update/mag.cfg" "$esp/boot/mag.cfg"
sync
ls -l "$esp/update" "$esp/boot"
