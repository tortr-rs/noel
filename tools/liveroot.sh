#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# Chamesle's root for the live stick and the installer, made natively on FreeBSD or Noel, as root:
#   tools/liveroot.sh base      our libc, rifle, mag (init too) and FreeBSD's hardware tools
#   tools/liveroot.sh pkgs      the packages of tools/base.pkgs, gnu.pkgs and window.pkgs, by mag
#   tools/liveroot.sh system    the kernel with its Wine and graphics drivers, live/ and the installer's window
#   tools/liveroot.sh image     the stick: chamesle-VERSION-amd64.img, for UEFI and BIOS
# LIVE is the root, HOST where FreeBSD's binaries and libraries come from.
set -e
export PATH=/usr/bin:/bin:/usr/sbin:/sbin:/usr/local/bin
here=$(cd "$(dirname "$0")/.." && pwd)
src=${CHAMESLE_SRC:-$(dirname "$here")}
obj=${NOEL_OBJ:-$(dirname "$src")/obj-noel}
own=${OWN:-$obj/own}	# c, rifle and mag as tools/own.sh built them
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
	for f in sbin/ifconfig sbin/route sbin/sysctl sbin/kldload sbin/kldstat sbin/kldunload \
	    sbin/devd sbin/devmatch sbin/devfs sbin/mount sbin/umount sbin/mount_msdosfs sbin/mount_nullfs sbin/mdconfig sbin/gpart sbin/newfs \
	    sbin/newfs_msdos sbin/fsck sbin/fsck_ffs sbin/fsck_msdosfs sbin/zfs sbin/zpool sbin/swapon sbin/dmesg sbin/ping \
	    sbin/pfctl sbin/ldconfig bin/ps bin/kenv usr/bin/login usr/bin/su usr/bin/passwd usr/bin/top \
	    usr/bin/bsdtar usr/bin/xz usr/bin/bzip2 usr/bin/less usr/bin/mandoc usr/bin/vi usr/bin/procstat usr/bin/netstat usr/bin/lockf usr/sbin/pw usr/sbin/arp \
	    usr/sbin/kbdcontrol usr/sbin/vidcontrol \
	    usr/sbin/moused usr/sbin/powerd usr/sbin/sshd usr/sbin/pciconf usr/sbin/efibootmgr \
	    usr/sbin/kldxref usr/sbin/devctl usr/sbin/makefs usr/libexec/getty usr/bin/bsddialog sbin/geom sbin/swapctl usr/sbin/diskinfo sbin/bsdlabel \
	    sbin/tunefs usr/sbin/mixer usr/bin/ssh usr/bin/scp usr/bin/sftp usr/bin/ssh-keygen usr/bin/ssh-agent usr/bin/ssh-add \
	    usr/libexec/sshd-session usr/libexec/sshd-auth usr/libexec/sftp-server \
	    sbin/mount_fusefs sbin/mount_cd9660 usr/sbin/acpiconf usr/sbin/usbconfig usr/bin/backlight \
	    usr/sbin/ngctl usr/sbin/hccontrol usr/sbin/hcsecd usr/sbin/bthidd usr/sbin/bthidcontrol \
	    usr/sbin/iwmbtfw usr/sbin/rtlbtfw; do
		[ -e $h/$f ] || { echo "liveroot: no $f" >&2; continue; }
		mkdir -p $r/${f%/*}
		cp -p $h/$f $r/$f
	done
	# their pages, for man
	for f in $r/bin/* $r/sbin/* $r/usr/bin/* $r/usr/sbin/*; do
		for s in 1 8; do
			m=usr/share/man/man$s/${f##*/}.$s.gz
			[ ! -e $h/$m ] || { mkdir -p $r/${m%/*}; cp $h/$m $r/$m; }
		done
	done
	for a in unxz xzcat; do ln -sf xz $r/usr/bin/$a; done
	for a in bunzip2 bzcat; do ln -sf bzip2 $r/usr/bin/$a; done
	for d in lib usr/lib; do
		# not LLVM's own, which only a compiler or debugger wants
		(cd $h/$d && find . -maxdepth 1 \( -name '*.so.[0-9]*' -o -name libomp.so -o -name 'pam_*.so*' \) ! -name 'libprivatecl*' ! -name 'libprivatell*' | bsdtar cf - -T -) | bsdtar xpf - --no-fflags -C $r/$d
	done
	cp -Rp $h/lib/geom $r/lib/
	chflags -R 0 $r/bin $r/sbin $r/lib $r/libexec $r/usr/bin $r/usr/sbin $r/usr/lib $r/usr/libexec
	mkdir -p $r/usr/libexec/chamesle
	cp $here/live/usr/libexec/chamesle/pwd_mkdb $r/usr/libexec/chamesle/
	ln -sf ../libexec/chamesle/pwd_mkdb $r/usr/sbin/pwd_mkdb
	# ours: the libc under every name a program asks for, the FreeBSD one stays out
	for n in libc.so.7 libsys.so.7 libthr.so.3 libm.so.5; do rm -f $r/lib/$n $r/usr/lib/$n; done
	install -m 755 $own/c/libc-chamesle.so $r/lib/libc-chamesle.so
	for n in libc.so.7 libsys.so.7 libthr.so.3 libm.so.5; do ln -sf libc-chamesle.so $r/lib/$n; done
	ln -sf ../lib/libc-chamesle.so $r/libexec/ld-elf.so.1
	# rifle has every name it knows, except where a FreeBSD tool of that name was copied above
	install -m 755 $own/rifle/rifle $r/usr/bin/rifle
	for a in $(ls $own/rifle/bin); do
		case $a in doas|foobar) continue;; esac
		for d in bin sbin usr/bin usr/sbin; do [ -e $r/$d/$a ] && continue 2; done
		ln -sf /usr/bin/rifle "$r/usr/bin/$a"
	done
	# the names scripts call by path
	for a in sh ls cat cp mv rm ln mkdir rmdir chmod date echo expr hostname kill pwd sleep stty sync test '[' dd df ed; do
		[ -e "$r/bin/$a" ] || ln -sf /usr/bin/rifle "$r/bin/$a"
	done
	install -m 755 $own/mag/mag $r/usr/bin/mag
	install -m 755 $own/mag/mag $r/sbin/init
	for a in svc winchester; do ln -sf mag $r/usr/bin/$a; done
	printf '#!/bin/sh\n# service NAME COMMAND, for packages'"'"' scripts: our linker needs no ldconfig, the rest is winchester'"'"'s\ncase $1 in ldconfig) exit 0;; esac\nexec svc "$2" "$1"\n' >$r/usr/sbin/service
	chmod 755 $r/usr/sbin/service
	# settings from FreeBSD's source tree: never from the machine that builds, whose own could be somebody's
	f=${FREEBSD_SRC:-$src/freebsd-src}
	cp $f/usr.bin/login/login.conf $f/libexec/getty/gettytab $f/etc/shells $f/sbin/init/ttys $f/lib/libc/net/protocols \
		$f/usr.sbin/services_mkdb/services $f/lib/libc/rpc/netconfig $f/sbin/devd/devd.conf $r/etc/
	mkdir -p $r/etc/defaults $r/etc/pam.d $r/etc/ssl $r/etc/ssh
	cp $f/crypto/openssh/ssh_config $f/crypto/openssh/sshd_config $f/crypto/openssh/moduli $r/etc/ssh/
	cp $f/sbin/devfs/devfs.rules $r/etc/defaults/
	for p in $f/lib/libpam/pam.d/*; do case ${p##*/} in Makefile*|convert.pl|README*) ;; *) cp $p $r/etc/pam.d/;; esac; done
	cp $f/crypto/openssl/apps/openssl.cnf $r/etc/ssl/ 2>/dev/null || :
	# Bluetooth: FreeBSD's script and configuration, for devd and Settings
	b=$f/usr.sbin/bluetooth
	mkdir -p $r/etc/rc.d $r/etc/devd $r/etc/bluetooth
	cp $f/libexec/rc/rc.subr $r/etc/
	cp $f/libexec/rc/rc.d/bluetooth $r/etc/rc.d/
	cp $f/libexec/rc/rc.conf $b/hccontrol/bluetooth.device.conf $r/etc/defaults/
	cp $b/iwmbtfw/iwmbtfw.conf $b/rtlbtfw/rtlbtfw.conf $r/etc/devd/
	# a device nobody claimed: devd hands it to our devmatch
	sed 's,service devmatch quietstart,/usr/libexec/chamesle/devmatch,' $f/sbin/devd/devmatch.conf >$r/etc/devd/devmatch.conf
	# our service(8) has no quietstart or quietstop
	sed 's,service bluetooth quiet,/etc/rc.d/bluetooth quiet,' $f/sbin/devd/bluetooth.conf >$r/etc/devd/bluetooth.conf
	# the comments only: the samples have made-up devices, and a PIN for anybody
	grep '^#' $b/hcsecd/hcsecd.conf >$r/etc/bluetooth/hcsecd.conf
	echo '# what Settings pairs comes here' >$r/etc/bluetooth/bthidd.conf
	find $r/etc -type f -exec chmod 644 {} +	# a source tree's modes are its owner's
	chmod 755 $r/etc/rc.d/bluetooth
	for d in misc zoneinfo vt syscons certs; do [ -d $h/usr/share/$d ] && cp -Rp $h/usr/share/$d $r/usr/share/; done
	# the accounts of a new system, not of the machine that builds it: FreeBSD's own from its source tree
	for f in master.passwd group; do cp ${FREEBSD_SRC:-$src/freebsd-src}/etc/$f $r/etc/$f; done
	chmod 600 $r/etc/master.passwd; chmod 644 $r/etc/group
	sh $here/live/usr/libexec/chamesle/pwd_mkdb -d $r/etc -p $r/etc/master.passwd
	printf 'freebsd https://pkg.freebsd.org/FreeBSD:15:amd64/quarterly\n' >$r/etc/mag/repos
}

pkgs() {
	mount -t devfs devfs $r/dev 2>/dev/null || :
	trap 'umount $r/dev' EXIT
	env MAG_ROOT=$r $own/mag/mag update
	# GNU's first, and under their names: the others' install scripts want awk
	env MAG_ROOT=$r $own/mag/mag -y install $(sed 's/#.*//' $here/tools/gnu.pkgs)
	sh $here/tools/gnu.sh $r
	env MAG_ROOT=$r $own/mag/mag -y install $(cd $here/tools && sed 's/#.*//' base.pkgs window.pkgs)
}

system() {
	v=$(cat $here/live/etc/chamesle-version)
	k=$obj/NOEL-CLEAN
	# our own programs again: they may be newer than the base this root was started with
	for f in c/libc-chamesle.so:lib/libc-chamesle.so rifle/rifle:usr/bin/rifle mag/mag:usr/bin/mag mag/mag:sbin/init; do
		install -m 755 $own/${f%%:*} $r/${f#*:}.new && mv -f $r/${f#*:}.new $r/${f#*:}
	done
	sh $here/tools/gnu.sh $r
	# curl and the ext4 tools of tools/ports.sh
	cp -R $obj/ports/usr/. $r/usr/; mv $r/usr/share/mke2fs.conf $r/etc/mke2fs.conf
	# the kernel, every module, its Wine, the graphics drivers built against it
	rm -rf $r/boot/noel; mkdir -p $r/boot/noel/wine $r/boot/modules $r/boot/efi
	cp -R $h/boot/defaults $h/boot/fonts $r/boot/
	mkdir -p $r/boot/lua $r/boot/firmware
	cp ${FREEBSD_SRC:-$src/freebsd-src}/stand/lua/*.lua $r/boot/lua/
	chmod 644 $r/boot/lua/*.lua
	cp $h/boot/firmware/intel-ucode.bin $r/boot/firmware/ 2>/dev/null || :
	cp $h/boot/device.hints $h/boot/loader $h/boot/loader.efi $h/boot/pmbr $h/boot/gptboot $h/boot/loader.help.bios $r/boot/ 2>/dev/null || :
	for f in BOOTX64.EFI:mag-boot.efi mag-boot.mbr:mag-boot.mbr mag-boot.bios:mag-boot.bios; do
		install -m 444 $own/mag/${f%%:*} $r/boot/${f##*:}
	done
	for f in $h/boot/noel/*.ko; do cp $f $r/boot/noel/; done
	# the ones Noel changes, by tools/kernel.sh
	for f in $obj/modules-clean/*.ko; do [ -e $f ] && cp $f $r/boot/noel/; done
	install -m 444 $k/kernel $r/boot/noel/kernel
	for f in dmabuf/dmabuf ttm/ttm drm/drm i915/i915kms amd/amdgpu/amdgpu radeon/radeonkms; do
		install -m 555 $src/drm-kmod/$f.ko $r/boot/noel/
	done
	cp $obj/wine.tar $r/boot/noel/wine.tar
	# Wine starts on a system without packages: what its loader needs is in the base
	rm -rf $obj/wine-check; mkdir -p $obj/wine-check
	tar -C $obj/wine-check -xf $obj/wine.tar bin lib/wine/x86_64-unix/ntdll.so
	for l in $(readelf -d $obj/wine-check/bin/wine $obj/wine-check/bin/wineserver $obj/wine-check/lib/wine/x86_64-unix/ntdll.so | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | sort -u); do
		[ -e $r/lib/$l ] || [ -e $r/usr/lib/$l ] || { echo "liveroot: Wine needs $l, which the base does not have" >&2; exit 1; }
	done
	rm -rf $obj/wine-check
	# the path it was built in is nobody's business: another of the same length
	home=$(dirname "$src"); same=$(echo "$home" | sed 's,[^/],_,g')
	mhome=$(echo "$home" | sed 's,/,?1,g'); msame=$(echo "$same" | sed 's,/,?1,g')	# as Microsoft's names spell it
	chmod u+w $r/boot/noel/wine.tar $r/boot/noel/*.ko $r/boot/noel/kernel
	LC_ALL=C perl -pi -e "s{\\Q$home\\E}{$same}g; s{\\Q$mhome\\E}{$msame}g" $r/boot/noel/wine.tar $r/boot/noel/*.ko $r/boot/noel/kernel
	sh $here/tools/closed.sh $r
	kldxref $r/boot/noel
	cat >$r/boot/loader.conf <<F
kernel="noel"
loader_logo="chamesle"
loader_brand="chamesle"
loader_menu_title="Chamesle GNU/Noel $v"
autoboot_delay="3"
hw.psm.synaptics_support="1"
hw.psm.trackpoint_support="1"
kern.geom.label.disk_ident.enable="0"
kern.geom.label.gptid.enable="0"
vfs.root.mountfrom="ufs:/dev/ufs/chamesle"
chamesle.live="YES"
# gamepads: there before USB is looked at, so that theirs wins over the generic hgame, and the Xbox 360's has no
# name for devmatch to find while usbhid holds the pad
hidmap_load="YES"
hgame_load="YES"
xb360gp_load="YES"
ps4dshock_load="YES"
ps5dsense_load="YES"
loader_start_title="Install Chamesle"
loader_entry_1="Install in text mode|chamesle.installer=text"
loader_entry_2="Console|chamesle.installer=console"
F
	cp -R $here/live/. $r/
	# which firmware the hardware here wants: FreeBSD's tables, mag to install it
	f=${FREEBSD_SRC:-$src/freebsd-src}/usr.sbin/fwget
	mkdir -p $r/usr/libexec/fwget; install -m 555 $f/pci/pci* $f/usb/usb* $r/usr/libexec/fwget/
	sed 's/^pkg install -qy /mag -y install /; 1s,.*,#!/bin/sh,' $f/fwget.sh >$r/usr/sbin/fwget; chmod 755 $r/usr/sbin/fwget
	l=$r/usr/share/licenses/chamesle; mkdir -p $l
	install -m 444 $here/COPYING $l/GPL-3.0.txt; install -m 444 $own/c/LICENSE $l/LGPL-3.0.txt
	cat >$l/README <<F
Chamesle GNU/Noel $v. Copyright (c) 2026 The Chamesle Project.
mag, rifle, Carbine, the installer and Chamesle's scripts: GPL 3 or later. The C library: LGPL 3 or later.
Their source: https://github.com/tortr-rs and https://git.chamesle.org
The kernel: ../noel. Barrel's engine and the compositor's libraries: MIT, in carbine.txt here.
Packages bring theirs into /usr/local/share/licenses.
F
	for f in term/LICENSE swc/LICENSE wld/COPYING; do printf '%s\n\n' "$f"; cat $own/desktop/$f; echo; done >$l/carbine.txt
	mkdir -p $r/usr/share/licenses/noel; install -m 444 $here/COPYRIGHT $r/usr/share/licenses/noel/COPYRIGHT
	ln -sf ../usr/libexec/chamesle/shutdown $r/sbin/shutdown
	for a in reboot halt poweroff; do printf '#!/bin/sh\nexec /usr/bin/svc %s\n' $a >$r/sbin/$a; chmod 755 $r/sbin/$a; done
	install -o root -m 4555 $own/rifle/rifle $r/usr/bin/doas
	printf 'permit persist :wheel\npermit nopass :wheel as root cmd chamesle-wifi\npermit nopass :wheel as root cmd wifictl\n' >$r/etc/doas.conf
	chmod 600 $r/etc/doas.conf
	# sudo by doas' rule: wheel, with their password
	mkdir -p $r/usr/local/etc/sudoers.d; printf '%%wheel ALL=(ALL:ALL) ALL\n' >$r/usr/local/etc/sudoers.d/chamesle
	chmod 440 $r/usr/local/etc/sudoers.d/chamesle; chroot $r /usr/local/sbin/visudo -c >/dev/null
	cp $here/live/etc/os-release $r/usr/local/etc/os-release
	ln -sf /usr/share/zoneinfo/UTC $r/etc/localtime
	mkdir -p $r/etc/ssl
	/usr/sbin/certctl -D $r rehash >/dev/null	# curl looks in certs/, others in cert.pem
	grep -q /usr/local/bin/bash $r/etc/shells || echo /usr/local/bin/bash >>$r/etc/shells
	# the stick logs root in and says what to do; what an installed system has instead is beside it
	mv $r/etc/dinit.d/getty-ttyv0 $r/etc/dinit.d/getty-ttyv0.login; mv $r/etc/dinit.d/getty-ttyv0.live $r/etc/dinit.d/getty-ttyv0
	mv $r/etc/motd $r/etc/motd.login; mv $r/etc/motd.live $r/etc/motd
	# who logs in gets joey as the editor, until their ~/.profile says something else
	perl -pi -e 's/:setenv=BLOCKSIZE=K:/:setenv=BLOCKSIZE=K,EDITOR=joey,VISUAL=joey:/' $r/etc/login.conf
	grep -q '^installer:' $r/etc/gettytab || echo 'installer:al=root:lo=/usr/libexec/chamesle/installer-session:tc=Pc:' >>$r/etc/gettytab
	carbine
	dev
	mkdir -p $r/etc/skel $r/home
	chown -R root:wheel $r/etc $r/boot $r/usr/libexec $r/usr/bin $r/compat 2>/dev/null
	chmod 4555 $r/usr/bin/doas; for f in login su passwd; do chmod 4555 $r/usr/bin/$f; done
	rm -rf $r/etc/hostid $r/var/cache/mag/index.old
}

# Carbine and Crystal Remix into $obj/carbine-root, which mkpkgs packs as the package carbine. the stick gets only what
# the installer's window runs and draws: usr/share/chamesle/stick.files says which, chamesle-install leaves them out
carbine() {
	c=$obj/carbine-root; l=usr/share/chamesle/stick.files
	rm -rf "${c:?}"; mkdir -p $c
	bmake -C $own/desktop install DESTDIR=$c PREFIX=/usr/local >/dev/null
	i=$c/usr/local/share/icons/crystal-remix; mkdir -p $i
	(cd $obj/crystal-remix && tar -cf - --exclude .git --exclude install.sh --exclude '*.jpg' .) | tar -xf - -C $i
	# the theme says LGPL and brings no text of it
	cp ${FREEBSD_SRC:-$src/freebsd-src}/gnu/COPYING.LIB $i/
	sh $own/desktop/art/icons/crystal.sh $i
	chown -R root:wheel $c
	chmod 4555 $c/usr/local/libexec/carbine-check	# root's, or no locking
	[ ! -f $r/$l ] || while read -r p; do rm -f "${r:?}/${p:?}"; done <$r/$l
	(cd $c && for p in bin/carbine bin/swc-launch libexec/carbine-install share/carbine/icons share/carbine/symbols \
	    share/carbine/breeze.svg share/icons/Carbine share/icons/Taupi; do
		[ -e usr/local/$p ] || { echo "liveroot: Carbine has no $p" >&2; exit 1; }
		find usr/local/$p -type f -o -type l
	done) >$obj/stick.files
	(cd $c && tar -cf - -T $obj/stick.files) | tar -xpf - -C $r
	# GBM: carbine links it, but its package wants LLVM, so only the library, out of a root of its own
	g=$obj/gbm-root; mkdir -p $g/etc/mag $g/var/cache/mag $g/var/lib/mag
	cp -R $r/etc/mag/. $g/etc/mag/
	env MAG_ROOT=$g $own/mag/mag update
	env MAG_ROOT=$g $own/mag/mag -y install mesa-libs
	(cd $g && ls -d usr/local/lib/libgbm.so*) >>$obj/stick.files
	(cd $g && tar -cf - usr/local/lib/libgbm.so*) | tar -xpf - -C $r
	mkdir -p $r/usr/share/chamesle
	mv $obj/stick.files $r/$l
	cp $here/tools/desktop.pkgs $r/usr/share/chamesle/
}

# what a compiler wants of the base into $obj/dev-root, the package chamesle-dev: FreeBSD's headers, and names to link with
# for the libraries this root has
dev() {
	d=$obj/dev-root
	rm -rf "${d:?}"; mkdir -p $d/usr/lib
	cp -Rp $h/usr/include $d/usr/
	cp -p $h/usr/lib/*crt*.o $h/usr/lib/lib*_nonshared.a $h/usr/lib/libgcc.a $h/usr/lib/libgcc_eh.a $d/usr/lib/
	for f in $h/usr/lib/lib*.so; do
		n=${f##*/}
		if [ -L $f ]; then
			t=$(readlink -f $f); t=${t#"$h"}
			[ ! -e "$r$t" ] || ln -s $t $d/usr/lib/$n
		elif head -c 200 $f | grep -qaE '^(GROUP|INPUT)|GNU ld script'; then cp -p $f $d/usr/lib/; fi	# libc.so is a script
	done
	# ours has no symbol versions and GNU ld wants those that libstdc++ asks for: it links with FreeBSD's own, and the
	# program finds ours by the same name when it starts
	w=$obj/wine-install/lib l=/usr/lib/link; mkdir -p $d$l $d/usr/bin
	for n in c m thr sys; do
		cp $w/lib$n.so.[0-9] $d$l/; rm -f $d/usr/lib/lib$n.so
		[ $n = c ] || ln -s $(cd $d && ls .$l/lib$n.so.* | cut -c2-) $d/usr/lib/lib$n.so
	done
	ln -sf libthr.so $d/usr/lib/libpthread.so
	echo "GROUP ( $l/libc.so.7 AS_NEEDED ( $l/libsys.so.7 ) /usr/lib/libc_nonshared.a )" >$d/usr/lib/libc.so
	ln -s /usr/local/bin/gcc $d/usr/bin/cc; ln -s /usr/local/bin/g++ $d/usr/bin/c++
	m=usr/share/man/man1; mkdir -p $d/$m; for n in gcc g++; do ln -s /usr/local/share/man/man1/${n}14.1.gz $d/$m/$n.1.gz; done
	[ -e $d/usr/lib/libc.so ] && [ -L $d/usr/lib/libm.so ] || { echo "liveroot: no libraries to link with" >&2; exit 1; }
	chown -R root:wheel $d
}

image() {
	v=$(cat $here/live/etc/chamesle-version)
	o=$obj/release; mkdir -p $o
	i=$o/chamesle-$v-amd64.img
	rm -rf $o/esp; mkdir -p $o/esp/EFI/BOOT
	cp $r/boot/mag-boot.efi $o/esp/EFI/BOOT/BOOTX64.EFI
	makefs -t msdos -o fat_type=16 -o volume_label=CHAMESLE -s 33m $o/esp.img $o/esp >/dev/null
	mv $r/var/cache/mag/pkg $obj/live-pkgs.$$; mv $r/tmp $obj/live-tmp.$$
	mkdir -p $r/var/cache/mag/pkg
	mkdir -m 1777 $r/tmp
	makefs -t ffs -B little -o label=chamesle,version=2,softupdates=1,density=32768 -b 300m -f 15% $o/root.ufs $r || bad=1
	rmdir $r/var/cache/mag/pkg; mv $obj/live-pkgs.$$ $r/var/cache/mag/pkg
	rmdir $r/tmp; mv $obj/live-tmp.$$ $r/tmp
	[ -z "$bad" ] || exit 1
	mkimg -s gpt -b $r/boot/mag-boot.mbr -p freebsd-boot:=$r/boot/mag-boot.bios -p efi:=$o/esp.img -p freebsd-ufs:=$o/root.ufs -o $i
	rm -rf $o/esp $o/esp.img $o/root.ufs
	ls -la $i
}

for what; do $what; done
