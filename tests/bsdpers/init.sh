#!/rescue/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# PID 1 for tests/bsdpers/run.sh. never on a real machine.
PATH=/rescue; export PATH
exec </dev/console >/dev/console 2>&1
mount -u -o rw / 2>/dev/null

t() {
	name=$1 want=$2
	shift 2
	o=$("$@" 2>&1)
	rc=$?
	echo "$o" | sed 's/^/   /'
	case $rc:$o in
	0:$want) echo "== ok   $name" ;;
	*) echo "== FAIL $name (rc $rc)" ;;
	esac
}

for os in obsd nbsd; do
	if [ $os = obsd ]; then b=/obsd/bin; sh=$b/ksh; else b=/nbsd/rescue; sh=$b/sh; fi
	t $os-echo "*hello $os*" $b/echo hello $os
	t $os-ls "*echo*" $b/ls -l $b
	t $os-cat "*hello from a file*" $b/cat /etc/motd
	t $os-date "*20??*" $b/date
	t $os-pwd "/" $b/pwd
	t $os-mkdir "*/tmp/$os*" $sh -c "$b/mkdir /tmp/$os && $b/ls -d /tmp/$os"
	t $os-df "*/*" $b/df /
	t $os-sleep "*" $b/sleep 1
	t $os-cp "*hello from a file*" $sh -c "$b/cp /etc/motd /tmp/$os/m && $b/cat /tmp/$os/m"
	t $os-mv "*n*" $sh -c "$b/mv /tmp/$os/m /tmp/$os/n && $b/ls /tmp/$os"
	t $os-ln "*l*" $sh -c "$b/ln -s n /tmp/$os/l && $b/ls /tmp/$os"
	[ -x $b/chmod ] && t $os-chmod "*r-x*" $sh -c "$b/chmod 555 /tmp/$os/n && $b/ls -l /tmp/$os/n"
	t $os-rm "*gone*" $sh -c "$b/rm -f /tmp/$os/n /tmp/$os/l && echo gone"
	t $os-expr "*42*" $b/expr 6 \* 7
	t $os-sh-arith "*42*" $sh -c 'echo $((6*7))'
	t $os-sh-subst "*sub*" $sh -c 'x=$(echo sub); echo $x'
	t $os-sh-pipe "*piped*" $sh -c "echo piped | $b/cat"
	t $os-sh-fork "*child 3*" $sh -c '(exit 3); echo child $?'
	t $os-sh-wait "*waited*" $sh -c "$b/sleep 1 & wait; echo waited"
	t $os-sh-trap "*trapped*" $sh -c 'trap "echo trapped" USR1; kill -USR1 $$; echo after'
	t $os-sh-glob "*echo*" $sh -c "cd $b && echo e*"
	t $os-sh-redir "*redir*" $sh -c "echo redir >/tmp/$os/f && $b/cat </tmp/$os/f"
done
t obsd-hostname "*" /obsd/bin/hostname
/nbsd/new

for os in openbsd netbsd; do
	[ -d /compat/$os ] || continue
	u=/compat/$os/usr/bin
	t $os-dyn-uname "?*" $u/uname -s
	t $os-dyn-wc "*3*" sh -c "echo a b c | $u/wc -w"
	t $os-dyn-sort "a?b" sh -c "printf 'b\\na\\n' | $u/sort"
	t $os-dyn-awk "two" sh -c "echo one two | $u/awk '{print \$2}'"
	t $os-dyn-sed "yes" sh -c "echo no | $u/sed s/no/yes/"
	t $os-dyn-tr "ABC" sh -c "echo abc | $u/tr a-z A-Z"
	t $os-dyn-head "first" sh -c "printf 'first\\nsecond\\n' | $u/head -1"
	t $os-dyn-env "*PATH=*" $u/env
done

echo "== DONE"
reboot -p
