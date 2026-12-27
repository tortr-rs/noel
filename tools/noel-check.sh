# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# One-shot check of a chamesle.img (CHECK=1 tools/mkimg.sh), run by
# winchester. Writes to the console; foobar only ever runs --dry-run.
exec >/dev/console 2>&1
PATH=/bin:/usr/bin:/usr/local/bin
echo "== noel check"
uname -a
uname -o
echo "pid 1 is $(cat /proc/1/comm 2>/dev/null || echo ?)"
cat /proc/mounts | while read dev dir type rest; do echo "mount $type on $dir"; done
test -e /dev/fb0 && echo "fb0: there"
grep " / " /proc/mounts
touch /root/rw-test && echo "root: writable"
linux-hello
if command -v wine >/dev/null; then
	# a real Windows program, run by name: imgact_pe gives it to Wine
	cp /compat/linux/usr/lib/wine/x86_64-windows/hostname.exe /tmp/ && chmod 755 /tmp/hostname.exe
	echo "exe: $(HOME=/root WINEDEBUG=-all /tmp/hostname.exe 2>&1 | tr -d '\r' | tr A-Z a-z | tail -n 1)"
else
	/root/hello.exe
fi
test -e /dev/ntsync && echo "ntsync: there"
ls /boot/firmware | grep -c . | sed 's/^/firmware files: /'
command -v wine >/dev/null && wine --version
faraday status
faraday on
faraday off
printf 'hunter2\nhunter2\n' | foobar --set && echo "foobar password set"
printf 'y\ny\nn\n' | foobar --dry-run
printf 'y\ny\ny\nwrong\n' | foobar --dry-run
printf 'y\ny\ny\nhunter2\n' | foobar --dry-run
echo hello > /tmp/hello
why /tmp/hello
ls --tree /etc/winchester
svc status
echo "== screenshot now"
sleep 8
echo "== NOEL CHECK OK"
svc poweroff
