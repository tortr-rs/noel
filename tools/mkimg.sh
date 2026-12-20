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
for d in bin sbin etc/winchester/enabled etc/sv/con etc/systemd/system etc/chamesle dev proc sys tmp run \
	var/log var/lib/mag root boot/kernel usr/bin usr/local/bin usr/share/fonts \
	compat/linux/proc compat/linux/sys compat/linux/dev; do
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

# con, and a font for it
$cc -o "$r/usr/local/bin/con" "$src/con/con.c"
cp "$font-Regular.ttf" "$font-Bold.ttf" "$r/usr/share/fonts/"


# Linux programs staged by mag (MAG_ROOT=$obj/compat-linux mag install wine ...), with links by name
if [ -d "$obj/compat-linux/usr/bin" ]; then
	cp -a "$obj/compat-linux/." "$r/compat/linux/"
	rm -rf "$r/compat/linux/var/cache/mag"		# mag's downloads
	for f in "$r"/compat/linux/usr/bin/*; do
		b=${f##*/}
		[ -e "$r/usr/local/bin/$b" ] || [ -L "$r/usr/local/bin/$b" ] || ln -s "/compat/linux/usr/bin/$b" "$r/usr/local/bin/$b"
	done
fi

# a Linux program, for the Linuxulator
mkdir -p "$r/compat/linux/usr/bin"
clang --target=x86_64-linux-gnu -static -nostdlib -ffreestanding -fno-stack-protector -O2 -fuse-ld=lld \
	-Wl,-e,_start -Wl,-s -o "$r/compat/linux/usr/bin/linux-hello" "$here/tools/linux-hello.c"
ln -sf /compat/linux/usr/bin/linux-hello "$r/usr/local/bin/linux-hello"

# GPU modules (tools/gpu.sh) and firmware (tools/firmware.sh), loaded by winchester
mkdir -p "$r/boot/modules" "$r/boot/firmware"
[ -d "$obj/gpu" ] && cp "$obj"/gpu/*.ko "$r/boot/modules/" && "$tools/kldxref" "$r/boot/modules"
[ -d "$obj/firmware" ] && cp -R "$obj/firmware/." "$r/boot/firmware/"
cat >"$r/etc/winchester/modules" <<'EOF'
# loaded at boot by winchester, a module a line. off for now: with them the
# screen goes from efifb to DRM, and con on the T480 stayed black
#i915kms
#nvidia-drm
EOF

# Noel
cp "$kern/kernel" "$r/boot/kernel/"
find "$kern/modules" -name '*.ko' -exec cp {} "$r/boot/kernel/" \;
"$tools/kldxref" "$r/boot/kernel"
cat >"$r/boot/loader.rc" <<EOF
set console="comconsole efi"
set autoboot_delay=0
set vfs.root.mountfrom=ufs:/dev/gpt/noelroot
set vfs.root.mountfrom.options=rw
load /boot/kernel/kernel
boot
EOF
# a check reads the serial console: make it the one /dev/console writes to
[ -n "$CHECK" ] && sed -i 's/^load /set boot_multicons=YES\nset boot_serial=YES\nset init_path=\/sbin\/init-shim\nload /' "$r/boot/loader.rc"
# without Wine, a check sees imgact_pe hand the .exe to echo
[ -n "$CHECK" ] && [ ! -e "$r/compat/linux/usr/bin/wine" ] && sed -i 's/^load /set kern.chamesle.pe_interpreter=\/bin\/echo\nload /' "$r/boot/loader.rc"
# a Windows program in name only: MZ, e_lfanew 0x40, PE\0\0 (a check runs it through imgact_pe)
[ -n "$CHECK" ] && printf 'MZ%58s\100\0\0\0PE\0\0' '' | tr ' ' '\0' >"$r/root/hello.exe" && chmod 755 "$r/root/hello.exe"
[ -n "$CHECK" ] && clang --target=x86_64-unknown-freebsd15.0 -static -nostdlib -ffreestanding -fno-stack-protector \
	-O2 -fuse-ld=lld -Wl,-e,_start -o "$r/sbin/init-shim" "$here/tools/init-shim.c"

# /etc
printf 'root:x:0:0:root:/root:/bin/sh\n' >"$r/etc/passwd"
printf 'wheel:x:0:root\ntty:x:4:\n' >"$r/etc/group"
echo chamesle >"$r/etc/hostname"
printf 'PATH=/bin:/usr/bin:/usr/local/bin\n' >"$r/etc/profile"
cat >"$r/etc/sv/con/run" <<'EOF'
#!/bin/sh
exec /usr/local/bin/con -v 1 /bin/sh
EOF
chmod 755 "$r/etc/sv/con/run"
ln -s /etc/sv/con "$r/etc/winchester/enabled/con"
# CON_DEBUG=1: con logs its keys and its pty on the serial port, even in a normal image
[ -n "$CON_DEBUG" ] && printf '#!/bin/sh\nexport CON_DEBUG=1\nexec /usr/local/bin/con -v 1 /bin/sh 2>/dev/ttyu0\n' >"$r/etc/sv/con/run"
if [ -n "$CHECK" ]; then
	# con says what the keyboard sends, on the serial console
	printf '#!/bin/sh\nexport CON_DEBUG=1\nexec /usr/local/bin/con -v 1 /bin/sh 2>/dev/console\n' >"$r/etc/sv/con/run"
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
    options module_path=/boot/kernel boot_multicons=YES boot_serial=YES
}
menuentry "Chamesle t1 (Noel 1.0.0), with GPU drivers" {
    chainload /EFI/noel/loader.efi
    options boot_multicons=YES boot_serial=YES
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
