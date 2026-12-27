#!/bin/sh
# tools/test-install.sh: chamesle-install, chamesle-desktop and installer-session with stand-ins for everything that
# touches a disk, the network or the system. writes only in a directory of its own.
here=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d) || exit 1
trap 'rm -rf "${t:?}"' EXIT
export STUB=$t/stub
mkdir -p $t/bin $STUB $t/boot $t/zone/Europe
: >$t/zone/Europe/Paris
: >$t/boot/mag-boot.efi; : >$t/boot/mag-boot.bios
stub() { printf '#!/bin/sh\necho "%s $*" >>$STUB/calls\n%s\n' "$1" "$2" >$t/bin/$1; chmod 755 $t/bin/$1; }
# the stick's sed is rifle's
[ ! -x /usr/chamesle/bin/sed ] || ln -s /usr/chamesle/bin/sed $t/bin/sed
for c in umount swapctl swapoff dd newfs_msdos newfs mke2fs kldload zpool zfs efibootmgr sync chown kldxref svc sleep clear chamesle-wifi; do stub $c; done
stub id 'echo 0'
stub mount '[ "$1" != -p ] || echo "/dev/ufs/live / ufs rw 0 0"'
stub sysctl 'case $2 in kern.geom.conftxt) printf "0 DISK da0 1 512\n1 LABEL ufs/live 1 512\n";; kern.disks) echo da0 ada0;; hw.physmem) echo 8000000000;; machdep.bootmethod) echo BIOS;; esac'
stub diskinfo 'echo "$1 512 ${DISK_BYTES:-500000000000} 1"'
stub geom 'echo "   descr: Test Disk"'
stub gpart '[ "$1" != show ] || printf "=>  40  100  ada0  GPT  (1G)\n    40  10  1  ms-reserved  (16M)\n    50  10  2  linux-data  (1G)\n"; [ "$1" != "$GPART_FAILS" ]'
stub uuidgen 'echo 12345678-0000'
stub curl 'exit ${OFFLINE:-0}'
stub route 'echo "  interface: wlan0"'
stub ifconfig 'echo "  ssid \"a net\" channel 6"'
stub pciconf 'echo "vgapci0@pci0:0:2:0: class=0x030000 rev=0x0c hdr=0x00 vendor=0x8086 device=0x3ea0"'
stub pw '[ "$1" != usershow ] || { [ "$2" = root ]; exit; }; case $3 in useradd) cat >$STUB/password; mkdir -p $2/home/$4;; esac'
# the copy: an installed tree comes out of the second tar
stub tar 'case "$*" in *-xpf*) cat >/dev/null; cp -R $STUB/tree/. $2/;; esac'
stub mag 'echo "MAG_ROOT=$MAG_ROOT" >>$STUB/calls
case "$*" in
"info gpu-firmware-kmod") echo "  needs: gpu-firmware-amd-kmod-raven gpu-firmware-intel-kmod-skylake gpu-firmware-radeon-kmod-r600";;
*-n\ install*) printf "\ndownload 1.5 GiB, installed 7.0 GiB\n";;
*install*)
	printf "install (2)\ndownload 1.5 GiB, installed 7.0 GiB\n==> fetching 2 files\n"
	[ -z "$MAG_FAILS" ] || { echo "mag: could not fetch" >&2; exit 1; }
	mkdir -p $MAG_ROOT/usr/local/bin; echo >$MAG_ROOT/usr/local/bin/carbine-session; chmod 755 $MAG_ROOT/usr/local/bin/carbine-session
	printf "==> installed a 1\n==> installed b 1\n";;
esac'

tree=$STUB/tree
mkdir -p $tree/etc/dinit.d $tree/etc/winchester/enabled $tree/etc/ssh $tree/boot $tree/var/db $tree/usr/libexec/chamesle $tree/usr/share/chamesle $tree/usr/local/bin $tree/home
cp $here/live/etc/dinit.d/getty-ttyv0.carbine $tree/etc/dinit.d/
cp $here/live/etc/dinit.d/getty-ttyv0 $tree/etc/dinit.d/getty-ttyv0.login
cp $here/live/etc/dinit.d/getty-ttyv0.live $tree/etc/dinit.d/getty-ttyv0
echo login >$tree/etc/motd.login
printf 'Pc:\\\n\t:np:\ninstaller:al=root:lo=/x:tc=Pc:\n' >$tree/etc/gettytab
printf 'kernel="noel"\nchamesle.live="YES"\nloader_start_title="Install Chamesle"\nloader_entry_1="a|b=c"\n' >$tree/boot/loader.conf
: >$tree/usr/libexec/chamesle/installer-session
: >$tree/usr/local/bin/carbine
echo usr/local/bin/carbine >$tree/usr/share/chamesle/stick.files
cp $here/tools/desktop.pkgs $tree/usr/share/chamesle/

export CHAMESLE_PATH=$t/bin:$here/live/usr/bin INSTALL_LOG=$t/log INSTALL_MNT=$t/mnt INSTALL_BOOT=$t/boot ZONEINFO=$t/zone
export PATH=$t/bin:$PATH
export CHAMESLE_SHARE=$here/tools
ins=$here/live/usr/bin/chamesle-install
bad=0
ok() { if eval "$1"; then echo "ok   $2"; else echo "FAIL $2"; bad=1; fi; }
# run NAME=VALUE...: the usual answers, those given instead
run() {
	rm -rf "${t:?}/mnt" "${t:?}/stub/calls" "${t:?}/stub/password"; mkdir -p $t/mnt; : >$STUB/calls
	{ printf '%s\n' keyboard=us disk=ada0 fs=ufs zone=Europe/Paris 'name=A B' user=ab 'password=p\n=w d' host=box desktop=full "$@" .; } | timeout 60 sh $ins run >$t/ev
}
refused() { run "$1"; [ $? = 1 ] && grep -q '^error ' $t/ev && ! grep -q '^erasing' $t/ev && ! grep -qE '^(gpart (destroy|create|add)|newfs)' $STUB/calls; }

ok '[ "$(sh $ins list disks)" = "$(printf "ada0\t500000000000\tTest Disk\tWindows and Linux")" ]' "list disks leaves the stick out"
ok 'sh $ins list keyboards | grep -q "^ch-fr	Swiss French	ch	fr$"' "list keyboards"
ok '[ "$(sh $ins list network)" = "$(printf "online\twlan0\ta net")" ] && [ "$(OFFLINE=1 sh $ins list network)" = offline ]' "list network"
ok 'sh $ins list desktops | grep -q "^full	.*	1610612736	7516192768$"' "list desktops asks mag"
ok '[ "$(sh $ins list zones | tail -1)" = Europe/Paris ]' "list zones"

for a in keyboard=xx disk=da0 disk=ada9 disk= fs=ntfs 'fs=u.s' zone=../etc user=Ab user=root user= password= 'name=a:b' host='a b' desktop=kde foo=1; do
	ok 'refused "$a"' "refuses $a"
done
ok 'OFFLINE=1; export OFFLINE; refused desktop=full; r=$?; unset OFFLINE; [ $r = 0 ]' "refuses a desktop without a network"
export DISK_BYTES=8000000000
ok 'refused desktop=full' "refuses a disk too small for the desktop"
unset DISK_BYTES
ok 'printf "keyboard=us\n" | sh $ins run >$t/ev; grep -q "^error " $t/ev' "refuses answers with no dot"

run; st=$?
ok '[ $st = 0 ] && [ "$(tail -1 $t/ev)" = done ] && [ $(grep -c "^erasing" $t/ev) = 1 ]' "installs"
ok '! grep -qvE "^(step |progress [0-9]+$|erasing$|warn |error |done$)" $t/ev' "stdout has only events"
ok '[ "$(cat $STUB/password)" = "p\n=w d" ] && ! grep -qF "p\n=w" $t/log $STUB/calls $t/ev' "password reaches pw, nothing else"
ok 'grep -q "^carbine:" $t/mnt/etc/gettytab && grep -q ":al=ab:" $t/mnt/etc/gettytab && ! grep -q installer $t/mnt/etc/gettytab' "gettytab"
ok 'grep -q "getty carbine" $t/mnt/etc/dinit.d/getty-ttyv0 && grep -q carbine-session $t/mnt/home/ab/.profile' "the console is Carbine's"
ok '[ ! -e $t/mnt/usr/libexec/chamesle/installer-session ] && [ ! -e $t/mnt/usr/local/bin/carbine ] && ! grep -qE "loader_|chamesle.live" $t/mnt/boot/loader.conf' "nothing of the stick's stays"
ok 'grep -q "install carbine firefox .*gpu-firmware-intel-kmod-skylake" $STUB/calls && ! grep -qE "^mag .*(amd|radeon)-kmod" $STUB/calls && grep -q "MAG_ROOT=$t/mnt" $STUB/calls' "apps and this screen's firmware, into the disk"

export MAG_FAILS=1
run; st=$?; unset MAG_FAILS
ok '[ $st = 0 ] && grep -q "^warn .*chamesle-desktop" $t/ev && [ "$(tail -1 $t/ev)" = done ]' "a download that fails is only a warning"
ok 'grep -q "getty Pc" $t/mnt/etc/dinit.d/getty-ttyv0 && ! grep -q carbine $t/mnt/etc/gettytab && ! grep -q carbine-session $t/mnt/home/ab/.profile' "and leaves a plain console"
ok 'CHAMESLE_ROOT=$t/mnt sh $here/live/usr/bin/chamesle-desktop >/dev/null && grep -q "getty carbine" $t/mnt/etc/dinit.d/getty-ttyv0 && CHAMESLE_ROOT=$t/mnt sh $here/live/usr/bin/chamesle-desktop >/dev/null && [ $(grep -c carbine-session $t/mnt/home/ab/.profile) = 1 ] && [ $(grep -c "^carbine:" $t/mnt/etc/gettytab) = 1 ]' "chamesle-desktop finishes it, twice is once"

run desktop=none
ok '[ "$(tail -1 $t/ev)" = done ] && ! grep -q "^mag " $STUB/calls && ! grep -q carbine $t/mnt/etc/gettytab' "no desktop downloads nothing"
export GPART_FAILS=add
run; st=$?; unset GPART_FAILS
ok '[ $st = 1 ] && grep -q "^erasing" $t/ev && tail -1 $t/ev | grep -q "^error "' "a disk step that fails ends in error"

# the text face, its dialogs answered for it
stub bsddialog 'case "$*" in
*"--title Keyboard"*) a=us;; *"--title Disk"*) a=ada0;; *"--title Desktop"*) a=carbine;; *"--title File system"*) a=zfs;;
*"Where are you"*) a=Europe;; *"--title Time zone"*) a=Paris;; *"Your name"*) a="A B";; *"Your user name"*) a=ab;;
*--passwordbox*) a="s e";; *"Its name"*) a=box;; *) a=;; esac
printf %s "$a" >&2'
rm -rf "${t:?}/mnt" "${t:?}/stub/calls"; mkdir -p $t/mnt
INSTALL_TTY=/dev/null timeout 60 sh $ins >/dev/null 2>&1
ok '[ $? = 0 ] && grep -q "^zpool create" $STUB/calls && [ "$(cat $STUB/password)" = "s e" ] && grep -q "^desktop=carbine" $t/mnt/etc/chamesle-desktop && grep -q "^svc reboot" $STUB/calls' "the text questions drive the same engine"

# the stick's first console
for c in swc-launch login chamesle-install; do stub $c; done
stub kenv 'case $2 in chamesle.installer) echo "$MODE";; chamesle.safe_graphics) echo "$SAFE";; esac'
stub date 'echo 100'
ses() { : >$STUB/calls; sed 's,^export PATH=.*HOME=,export HOME=,' $here/live/usr/libexec/chamesle/installer-session >$t/ses
	CARD=${1:-$t/boot/mag-boot.efi} INSTALLER_RUN=$t/run INSTALLER_LOG=$t/ilog sh $t/ses </dev/null; }
ses
ok '[ $(grep -c "^swc-launch carbine -i" $STUB/calls) = 3 ] && grep -q "^chamesle-install" $STUB/calls' "three quick failures, then the text installer"
stub swc-launch 'exit ${ENDS:-0}'
export ENDS=10; ses
ok '[ $(grep -c "^swc-launch carbine -i" $STUB/calls) = 1 ] && grep -q "^chamesle-install" $STUB/calls' "Text Installer"
export ENDS=11; ses
ok '[ $(grep -c "^swc-launch carbine -i" $STUB/calls) = 1 ] && ! grep -q "^chamesle-install" $STUB/calls && grep -q "^login" $STUB/calls' "Console"
unset ENDS
mkdir -p $t/run; echo done >$t/run/carbine-install.run; lockf -k $t/run/carbine-install.run /bin/sleep 2 & /bin/sleep .5; ses >$t/said
ok '! grep -q "^chamesle-install" $STUB/calls && grep -q "^done$" $t/said' "no second installation beside one that runs"
rm $t/run/carbine-install.run
for c in "$t/none::" ":text:" "::YES"; do
	IFS=: read -r card MODE SAFE <<E
$c
E
	export MODE SAFE; ses "$card"
	ok '! grep -q "^swc-launch" $STUB/calls && grep -q "^chamesle-install" $STUB/calls' "text at once: card=${card:-there} mode=$MODE safe=$SAFE"
done
MODE=console SAFE= ; export MODE SAFE; ses
ok 'grep -q "^login -fp root" $STUB/calls && ! grep -qE "^(chamesle-install|swc-launch)" $STUB/calls' "console entry"
exit $bad
