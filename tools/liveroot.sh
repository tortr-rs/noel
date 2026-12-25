#!/bin/sh
# Chamesle's root for the live stick and the installer, made natively on FreeBSD or Noel, as root:
#   tools/liveroot.sh base      our libc, rifle, mag (init too) and FreeBSD's hardware tools
#   tools/liveroot.sh desktop   Xfce and what goes with it, by mag
#   tools/liveroot.sh system    the kernel with its Wine and graphics drivers, live/ over it all, the stick's user
#   tools/liveroot.sh image     the stick: chamesle-VERSION-amd64.img, for UEFI and BIOS
# LIVE is the root, HOST where FreeBSD's binaries and libraries come from.
set -e
export PATH=/usr/bin:/bin:/usr/sbin:/sbin:/usr/local/bin
here=$(cd "$(dirname "$0")/.." && pwd)
src=${CHAMESLE_SRC:-$(dirname "$here")}
obj=${NOEL_OBJ:-$(dirname "$src")/obj-noel}
r=${LIVE:-$obj/live}
h=${HOST:-}
umask 022

base() {
	mkdir -p $r/bin $r/sbin $r/lib $r/libexec $r/usr/bin $r/usr/sbin $r/usr/lib $r/usr/libexec $r/usr/share $r/usr/local \
		$r/etc/mag $r/var/run $r/var/log $r/var/db $r/var/empty $r/var/cache/mag/pkg $r/var/lib/mag $r/dev $r/proc \
		$r/mnt $r/boot $r/run $r/home
	mkdir -p -m 1777 $r/tmp $r/var/tmp
	mkdir -p -m 700 $r/root
	# FreeBSD's tools for the hardware, where Chamesle has none, and the libraries packages link to
	for f in sbin/ifconfig sbin/dhclient sbin/dhclient-script sbin/route sbin/sysctl sbin/kldload sbin/kldstat sbin/kldunload \
	    sbin/devd sbin/devfs sbin/mount sbin/umount sbin/mount_msdosfs sbin/mount_nullfs sbin/mdconfig sbin/gpart sbin/newfs \
	    sbin/newfs_msdos sbin/fsck sbin/fsck_ffs sbin/fsck_msdosfs sbin/zfs sbin/zpool sbin/swapon sbin/dmesg sbin/ping \
	    sbin/pfctl sbin/ldconfig bin/ps bin/kenv usr/bin/login usr/bin/su usr/bin/passwd usr/bin/top \
	    usr/bin/tar usr/bin/awk usr/bin/less usr/bin/vi usr/bin/procstat usr/bin/netstat usr/sbin/pw usr/sbin/arp \
	    usr/sbin/wpa_supplicant usr/sbin/wpa_cli usr/sbin/wpa_passphrase usr/sbin/kbdcontrol usr/sbin/vidcontrol \
	    usr/sbin/moused usr/sbin/powerd usr/sbin/ntpd usr/sbin/sshd usr/sbin/pciconf usr/sbin/efibootmgr \
	    usr/sbin/kldxref usr/sbin/devctl usr/sbin/makefs usr/libexec/getty usr/bin/bsddialog sbin/geom sbin/swapctl usr/sbin/diskinfo sbin/bsdlabel \
	    sbin/tunefs sbin/ldconfig; do
		[ -e $h/$f ] || { echo "liveroot: no $f" >&2; continue; }
		mkdir -p $r/${f%/*}
		cp -p $h/$f $r/$f
	done
	for d in lib usr/lib; do
		(cd $h/$d && find . -maxdepth 1 \( -name '*.so.[0-9]*' -o -name 'pam_*.so*' \) | tar cf - -T -) | tar xpf - --no-fflags -C $r/$d
	done
	cp -Rp $h/lib/geom $r/lib/
	chflags -R 0 $r/bin $r/sbin $r/lib $r/libexec $r/usr/bin $r/usr/sbin $r/usr/lib $r/usr/libexec
	mkdir -p $r/usr/libexec/chamesle
	cp $here/live/usr/libexec/chamesle/pwd_mkdb $r/usr/libexec/chamesle/
	ln -sf ../libexec/chamesle/pwd_mkdb $r/usr/sbin/pwd_mkdb
	# ours: the libc under every name a program asks for, the FreeBSD one stays out
	for n in libc.so.7 libsys.so.7 libthr.so.3 libm.so.5; do rm -f $r/lib/$n $r/usr/lib/$n; done
	install -m 755 $src/c/libc-chamesle.so $r/lib/libc-chamesle.so
	for n in libc.so.7 libsys.so.7 libthr.so.3 libm.so.5; do ln -sf libc-chamesle.so $r/lib/$n; done
	ln -sf ../lib/libc-chamesle.so $r/libexec/ld-elf.so.1
	# rifle has every name it knows, except where a FreeBSD tool of that name was copied above
	install -m 755 $src/rifle/rifle $r/usr/bin/rifle
	for a in $(ls $src/rifle/bin); do
		case $a in doas|foobar) continue;; esac
		for d in bin sbin usr/bin usr/sbin; do [ -e $r/$d/$a ] && continue 2; done
		ln -sf /usr/bin/rifle "$r/usr/bin/$a"
	done
	# the names scripts call by path
	for a in sh ls cat cp mv rm ln mkdir rmdir chmod date echo expr hostname kill pwd sleep stty sync test '[' dd df ed; do
		[ -e "$r/bin/$a" ] || ln -sf /usr/bin/rifle "$r/bin/$a"
	done
	install -m 755 $src/mag/mag $r/usr/bin/mag
	install -m 755 $src/mag/mag $r/sbin/init
	for a in svc winchester; do ln -sf mag $r/usr/bin/$a; done
	printf '#!/bin/sh\n# service NAME COMMAND, for packages'"'"' scripts: our linker needs no ldconfig, the rest is winchester'"'"'s\ncase $1 in ldconfig) exit 0;; esac\nexec svc "$2" "$1"\n' >$r/usr/sbin/service
	chmod 755 $r/usr/sbin/service
	for f in master.passwd group login.conf shells ttys gettytab protocols services netconfig pam.d devd.conf defaults/devfs.rules \
	    dhclient.conf ssl termcap.small; do
		[ -e $h/usr/share/certs/none ] || :
		if [ -e $here/live/etc/$f ]; then s=$here/live/etc/$f; else s=$h/etc/$f; fi
		[ -e $s ] && mkdir -p $r/etc/$(dirname $f) && cp -RpL $s $r/etc/$(dirname $f)/
	done
	for d in misc zoneinfo vt syscons certs; do [ -d $h/usr/share/$d ] && cp -Rp $h/usr/share/$d $r/usr/share/; done
	# the accounts of a new system, not of the machine that builds it: FreeBSD's own from its source tree
	for f in master.passwd group; do cp ${FREEBSD_SRC:-$src/freebsd-src}/etc/$f $r/etc/$f; done
	chmod 600 $r/etc/master.passwd
	sh $here/live/usr/libexec/chamesle/pwd_mkdb -d $r/etc -p $r/etc/master.passwd
	printf 'freebsd https://pkg.freebsd.org/FreeBSD:15:amd64/quarterly\n' >$r/etc/mag/repos
}

desktop() {
	mount -t devfs devfs $r/dev 2>/dev/null || :
	trap 'umount $r/dev' EXIT
	env MAG_ROOT=$r $src/mag/mag update
	env MAG_ROOT=$r $src/mag/mag -y install $(sed 's/#.*//' $here/tools/desktop.pkgs)
}

system() {
	v=$(cat $here/live/etc/chamesle-version)
	k=$obj/NOEL-HOST
	# our own programs again: they may be newer than the base this root was started with
	for f in c/libc-chamesle.so:lib/libc-chamesle.so rifle/rifle:usr/bin/rifle mag/mag:usr/bin/mag mag/mag:sbin/init; do
		install -m 755 $src/${f%%:*} $r/${f#*:}.new && mv -f $r/${f#*:}.new $r/${f#*:}
	done
	# the kernel, every module, its Wine, the graphics drivers built against it
	rm -rf $r/boot/noel; mkdir -p $r/boot/noel/wine $r/boot/modules $r/boot/efi
	cp -R $h/boot/lua $h/boot/defaults $h/boot/fonts $h/boot/firmware $r/boot/
	cp $h/boot/device.hints $h/boot/loader $h/boot/loader.efi $h/boot/pmbr $h/boot/gptboot $h/boot/loader.help.bios $r/boot/ 2>/dev/null || :
	for f in $h/boot/noel/*.ko; do cp $f $r/boot/noel/; done
	install -m 444 $k/kernel $r/boot/noel/kernel
	for f in dmabuf/dmabuf ttm/ttm drm/drm i915/i915kms amd/amdgpu/amdgpu radeon/radeonkms; do
		install -m 555 $src/drm-kmod/$f.ko $r/boot/noel/
	done
	kldxref $r/boot/noel
	cp $h/boot/noel/wine.tar $r/boot/noel/wine.tar
	# firmware for the Wi-Fi and graphics chips
	[ -d $obj/live-firmware ] && cp -R $obj/live-firmware/. $r/boot/
	[ -d $r/boot/modules ] && kldxref $r/boot/modules
	cat >$r/boot/loader.conf <<F
kernel="noel"
loader_logo="chamesle"
loader_brand="chamesle"
loader_menu_title="Chamesle $v"
autoboot_delay="3"
cpu_microcode_load="YES"
cpu_microcode_name="/boot/firmware/intel-ucode.bin"
hw.psm.synaptics_support="1"
hw.psm.trackpoint_support="1"
kern.geom.label.disk_ident.enable="0"
kern.geom.label.gptid.enable="0"
vfs.root.mountfrom="ufs:/dev/ufs/chamesle"
chamesle.live="YES"
F
	cp -R $here/live/. $r/
	ln -sf ../usr/libexec/chamesle/shutdown $r/sbin/shutdown
	for a in reboot halt poweroff; do printf '#!/bin/sh\nexec /usr/bin/svc %s\n' $a >$r/sbin/$a; chmod 755 $r/sbin/$a; done
	install -o root -m 4555 $src/rifle/rifle $r/usr/bin/doas
	chmod 600 $r/etc/doas.conf
	cp $here/live/etc/os-release $r/usr/local/etc/os-release
	# what xfdesktop draws on a monitor it has no settings for
	cp $here/live/usr/local/share/backgrounds/chamesle/default.svg $r/usr/local/share/backgrounds/xfce/xfce-x.svg
	ln -sf /usr/share/zoneinfo/UTC $r/etc/localtime
	mkdir -p $r/etc/ssl $r/etc/X11 $r/var/lib/lightdm
	[ -e $r/etc/ssl/cert.pem ] || ln -sf ../../usr/local/share/certs/ca-root-nss.crt $r/etc/ssl/cert.pem
	grep -q /usr/local/bin/oksh $r/etc/shells || echo /usr/local/bin/oksh >>$r/etc/shells
	# the stick's user, new each time: nothing of a test stays in its home
	chroot $r pw usershow live >/dev/null 2>&1 && chroot $r pw userdel live
	rm -rf "${r:?}/home/live"
	# what only building programs needs, 2 GB of it: mag -f install NAME brings a package's back
	find $r/usr/local/lib $r/usr/local/llvm* -name '*.a' -type f -exec rm -f {} +
	rm -rf "${r:?}/usr/local/share/doc" "${r:?}/usr/local/share/gtk-doc" "${r:?}/usr/local/share/info" "${r:?}/usr/local/share/examples"
	for d in $r/usr/local/llvm*; do rm -rf "${d:?}/bin" "${d:?}/include" "${d:?}/share"; done
	chroot $r pw useradd live -c "Chamesle live" -m -k /etc/skel -s /usr/local/bin/oksh -G wheel,operator,video -w none
	mkdir -p $r/home/live/Desktop
	for f in chamesle-install chamesle-wifi; do install -m 755 $here/live/usr/local/share/applications/$f.desktop $r/home/live/Desktop/; done
	chown -R $(chroot $r pw usershow live | cut -d: -f3,4) $r/home/live
	chown -R root:wheel $r/etc $r/boot $r/usr/libexec $r/usr/bin $r/compat 2>/dev/null
	chmod 4555 $r/usr/bin/doas; for f in login su passwd; do chmod 4555 $r/usr/bin/$f; done
	rm -rf $r/etc/hostid $r/var/cache/mag/index.old
}

image() {
	v=$(cat $here/live/etc/chamesle-version)
	o=$obj/release; mkdir -p $o
	i=$o/chamesle-$v-amd64.img
	rm -rf $o/esp; mkdir -p $o/esp/EFI/BOOT
	cp $r/boot/loader.efi $o/esp/EFI/BOOT/BOOTX64.EFI
	makefs -t msdos -o fat_type=16 -o volume_label=CHAMESLE -s 33m $o/esp.img $o/esp >/dev/null
	mv $r/var/cache/mag/pkg $obj/live-pkgs.$$; mv $r/tmp $obj/live-tmp.$$
	mkdir -p $r/var/cache/mag/pkg
	mkdir -m 1777 $r/tmp
	makefs -t ffs -B little -o label=chamesle,version=2,softupdates=1,density=32768 -b 10% -f 15% $o/root.ufs $r || bad=1
	rmdir $r/var/cache/mag/pkg; mv $obj/live-pkgs.$$ $r/var/cache/mag/pkg
	rmdir $r/tmp; mv $obj/live-tmp.$$ $r/tmp
	[ -z "$bad" ] || exit 1
	mkimg -s gpt -b $r/boot/pmbr -p freebsd-boot:=$r/boot/gptboot -p efi:=$o/esp.img -p freebsd-ufs:=$o/root.ufs -o $i
	rm -rf $o/esp $o/esp.img $o/root.ufs
	ls -la $i
}

for what; do $what; done
