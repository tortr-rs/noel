#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# tools/test-autoload.sh: what loads a driver by itself. devmatch's real matching against the modules' own tables, and
# live/usr/libexec/chamesle/devmatch with a stand-in kldload; nothing is loaded. MODDIRS says where the modules are.
here=$(cd "$(dirname "$0")/.." && pwd)
obj=${NOEL_OBJ:-$(dirname "$(dirname "$here")")/obj-noel}
dirs=${MODDIRS:-/boot/noel $obj/modules-clean}
t=$(mktemp -d) || exit 1
trap 'rm -rf "${t:?}"' EXIT
mkdir $t/mod $t/bin
bad=0
ok() { if eval "$1"; then echo "ok   $2"; else echo "FAIL $2"; bad=1; fi; }
for m in hgame ps4dshock ps5dsense xb360gp xgip; do
	for d in $dirs; do [ ! -f $d/$m.ko ] || { cp $d/$m.ko $t/mod/; break; }; done
	[ -f $t/mod/$m.ko ] || { echo "skip $m: no $m.ko in $dirs"; continue; }
done
kldxref $t/mod || exit 1
# a device nobody claimed, as devd hands it over: the module that says it is its driver
match() { devmatch -h $t/mod/linker.hints -p "$1" 2>/dev/null | grep -qx "$2.ko"; }
pad='? at  page=0x0001 usage=0x0005 bus=0x03 vendor=0x054c'
[ ! -f $t/mod/xgip.ko ] || ok 'match "? at bus=0 vendor=0x045e product=0x02ea mode=host intclass=0xff intsubclass=0x47 intprotocol=0xd0 on uhub0" xgip' "an Xbox One pad wants xgip"
ok 'match "$pad product=0x0ce6 version=0x0100 on hidbus3" ps5dsense' "a DualSense wants ps5dsense"
ok 'match "$pad product=0x09cc version=0x0100 on hidbus3" ps4dshock' "a DualShock 4 wants ps4dshock"
ok 'match "? at  page=0x0001 usage=0x0005 bus=0x03 vendor=0x1234 product=0x0001 version=0x0100 on hidbus3" hgame' "any other pad wants hgame"

stub() { printf '#!/bin/sh\necho "%s $*" >>%s/calls\n%s\n' "$1" $t "$2" >$t/bin/$1; chmod 755 $t/bin/$1; }
stub devmatch 'printf "xgip.ko\ni915kms.ko\nnvidia-modeset\nbad.ko\nskipme.ko\nxgip.ko\n"'
stub kldload '[ "$2" != bad ]'
stub kenv 'case $2 in devmatch_blocklist) echo skipme;; boot_safe) echo "$SAFE";; esac'
stub sysctl
run() { : >$t/calls; CHAMESLE_PATH=$t/bin sh $here/live/usr/libexec/chamesle/devmatch "$@" 2>/dev/null; }
run
ok '[ "$(grep "^kldload" $t/calls)" = "$(printf "kldload -n bad\nkldload -n xgip")" ]' "at boot: each once, not the screen drivers nor the blocked, on past a failure"
ok 'grep -q "^sysctl hw.bus.devctl_nomatch_enabled=1" $t/calls' "at boot: later devices are reported"
run '? at x on uhub0'
ok 'grep -qx "devmatch -p ? at x on uhub0" $t/calls && ! grep -q "^sysctl" $t/calls' "from devd: the event as one word"
SAFE=YES; export SAFE; run
ok '[ ! -s $t/calls ] || ! grep -qE "^(kldload|devmatch)" $t/calls' "boot_safe loads nothing"
ok '[ $(sed "s,service devmatch quietstart,/usr/libexec/chamesle/devmatch," ${FREEBSD_SRC:-$HOME/src/freebsd-src}/sbin/devd/devmatch.conf | grep -c "action \"/usr/libexec/chamesle/devmatch \\$\*\"") = 1 ]' "devd's rule calls it"
exit $bad
