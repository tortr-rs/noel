#!/bin/sh
# Pack chamesle.img: GPT, an ESP with mag-boot, a UFS root with Noel and
# Chamesle's own userland (rifle, mag/winchester, con). Everything is built
# from its source here, for amd64. Needs ./build.sh (kernel, host tools) and
# stand/efi built first.
#   tools/mkimg.sh [OUT.img]        CHECK=1: a one-shot check runs at boot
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

[ -d "$out/root" ] && chmod -R u+w "$out/root"	# staged packages have read-only directories
rm -rf "$out/root" "$out/esp"
mkdir -p "$out"
umask 022
r=$out/root
for d in bin sbin etc/winchester/enabled etc/systemd/system etc/chamesle dev proc sys tmp run \
	var/log var/lib/mag root boot/kernel usr/bin usr/local/bin usr/share/fonts; do
	mkdir -p "$r/$d"
done
chmod 1777 "$r/tmp"
chmod 700 "$r/root"

cc="clang --target=x86_64-unknown-freebsd15.0 -std=gnu11 -O2 -w -static -nostdlib -ffreestanding \
	-fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -fno-pie -ffunction-sections \
	-fdata-sections -fuse-ld=lld -Wl,--gc-sections -Wl,-s -Wl,-z,norelro"

# rifle in /bin, a link a tool; *.debug: the same, unstripped, for crash addresses
$cc -o "$r/bin/rifle" "$src/rifle/rifle.c"
${cc% -Wl,-s*} -Wl,-z,norelro -Wl,--gc-sections -o "$out/rifle.debug" "$src/rifle/rifle.c"
for t in sh $(sed -n 's/^    { "\([^"]*\)", t_.*/\1/p' "$src/rifle/rifle.c"); do
	[ "$t" = rifle ] || ln -sf rifle "$r/bin/$t"
done

# mag: the package manager, winchester as /sbin/init, svc
$cc -o "$r/usr/bin/mag" "$src/mag/mag.c"
${cc% -Wl,-s*} -Wl,-z,norelro -Wl,--gc-sections -o "$out/mag.debug" "$src/mag/mag.c"
ln -s ../usr/bin/mag "$r/sbin/init"
ln -s mag "$r/usr/bin/winchester"
ln -s mag "$r/usr/bin/svc"

# con, a command (the console is vt's ttyv0), and a font for it
$cc -o "$r/usr/local/bin/con" "$src/con/con.c"
cp "$font-Regular.ttf" "$font-Bold.ttf" "$r/usr/share/fonts/"

# the installer, and chamesle-disk for the GPT, the mounts and the UEFI entry
install -m 755 "$here/tools/chamesle-install" "$r/bin/chamesle-install"
$cc -I"$src/mag" -o "$r/bin/chamesle-disk" "$here/tools/chamesle-disk.c"

# GPU modules (tools/gpu.sh) and firmware (tools/firmware.sh), loaded by winchester
mkdir -p "$r/boot/modules" "$r/boot/firmware"
[ -d "$obj/gpu" ] && cp "$obj"/gpu/*.ko "$r/boot/modules/" && "$tools/kldxref" "$r/boot/modules"
[ -d "$obj/firmware" ] && cp -R "$obj/firmware/." "$r/boot/firmware/"
cat >"$r/etc/winchester/modules" <<'EOF'
# loaded at boot by winchester, a module a line. they are in /boot/modules,
# which only the boot entry "with GPU drivers" puts in the module path
i915kms
nvidia-drm
EOF

# Noel
cp "$kern/kernel" "$r/boot/kernel/"
find "$kern/modules" -name '*.ko' -exec cp {} "$r/boot/kernel/" \;
"$tools/kldxref" "$r/boot/kernel"
cat >"$r/boot/loader.rc" <<EOF
set console="efi"
set autoboot_delay=0
set vfs.root.mountfrom=ufs:/dev/gpt/noelroot
set vfs.root.mountfrom.options=rw
load /boot/kernel/kernel
boot
EOF
# a check reads the serial console: make it the one /dev/console writes to
[ -n "$CHECK" ] && sed -i 's/^set console=.*/set console="comconsole efi"/; s/^load /set boot_multicons=YES\nset boot_serial=YES\nset init_path=\/sbin\/init-shim\nload /' "$r/boot/loader.rc"
# without Wine, a check sees imgact_pe hand the .exe to echo
[ -n "$CHECK" ] && sed -i 's/^load /set kern.chamesle.pe_interpreter=\/bin\/echo\nload /' "$r/boot/loader.rc"
# a Windows program in name only: MZ, e_lfanew 0x40, PE\0\0 (a check runs it through imgact_pe)
[ -n "$CHECK" ] && printf 'MZ%58s\100\0\0\0PE\0\0' '' | tr ' ' '\0' >"$r/root/hello.exe" && chmod 755 "$r/root/hello.exe"
[ -n "$CHECK" ] && clang --target=x86_64-unknown-freebsd15.0 -static -nostdlib -ffreestanding -fno-stack-protector \
	-O2 -fuse-ld=lld -Wl,-e,_start -o "$r/sbin/init-shim" "$here/tools/init-shim.c"

# /etc
printf 'root:x:0:0:root:/root:/bin/sh\n' >"$r/etc/passwd"
printf 'wheel:x:0:root\ntty:x:4:\n' >"$r/etc/group"
echo chamesle >"$r/etc/hostname"
printf 'PATH=/bin:/usr/bin:/usr/local/bin\nexport TERM=xterm HOME=/root USER=root LOGNAME=root\n' >"$r/etc/profile"
# rifle's sh on vt's ttyv0: winchester gives it a session, ttyv0 as its
# controlling terminal and as fds 0-2, and starts it again when it exits
cat >"$r/etc/systemd/system/console.service" <<'EOF'
[Unit]
Description=rifle's sh on ttyv0

[Service]
ExecStart=/bin/sh -l
StandardInput=tty
TTYPath=/dev/ttyv0
WorkingDirectory=/root
Environment=TERM=xterm HOME=/root USER=root LOGNAME=root
Restart=always
EOF
ln -s /etc/systemd/system/console.service "$r/etc/winchester/enabled/console"
if [ -n "$CHECK" ]; then
	cp "$here/tools/noel-check.sh" "$r/etc/noel-check.sh"
	cat >"$r/etc/systemd/system/noel-check.service" <<'EOF'
[Unit]
Description=check Chamesle on Noel once, then power off

[Service]
Type=oneshot
ExecStart=/bin/sh /etc/noel-check.sh
EOF
	ln -s /etc/systemd/system/noel-check.service "$r/etc/winchester/enabled/noel-check"
fi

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
"$tools/makefs" -t ffs -B little -o version=2 -b 25% -f 25% -F "$out/root.mtree" "$out/root.ufs" "$r"
"$tools/makefs" -t msdos -o fat_type=16 -s 64m "$out/esp.img" "$out/esp"
"$tools/mkimg" -s gpt -p efi:="$out/esp.img" -p freebsd-ufs/noelroot:="$out/root.ufs" -o "$img"
ls -l "$img"
