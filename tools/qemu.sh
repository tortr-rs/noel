#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# Boot chamesle.img in QEMU (OVMF): the serial console on stdout, the
# screen into screen.ppm when the check says so, and the check's results.
#   tools/qemu.sh [IMG]      INTERACTIVE=1: a window, no checks
set -e
obj=${NOEL_OBJ:-$HOME/obj-noel}
out=$obj/image
img=${1:-$out/chamesle.img}
ovmf=${OVMF:-/usr/share/edk2/x64}
cp "$ovmf/OVMF_VARS.4m.fd" "$out/vars.fd"
accel=tcg
[ -w /dev/kvm ] && accel=kvm
set -- -machine q35,accel=$accel -m 2048 \
	-drive if=pflash,format=raw,readonly=on,file="$ovmf/OVMF_CODE.4m.fd" \
	-drive if=pflash,format=raw,file="$out/vars.fd" \
	-drive if=virtio,format=raw,file="$img" -no-reboot
if [ -n "$INTERACTIVE" ]; then exec qemu-system-x86_64 "$@" -serial stdio; fi

log=$out/console.log
mon=$out/monitor.sock
rm -f "$log" "$mon" "$out/screen.ppm"
timeout ${TIMEOUT:-240} qemu-system-x86_64 "$@" -display none -serial file:"$log" \
	-monitor unix:"$mon",server,nowait &
q=$!
i=0
while kill -0 $q 2>/dev/null; do
	if grep -q '== screenshot now' "$log" 2>/dev/null && [ ! -e "$out/screen.ppm" ]; then
		sleep 2
		printf 'screendump %s\n' "$out/screen.ppm" | python3 -c '
import socket, sys
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.recv(4096)
s.sendall(sys.stdin.read().encode()); s.recv(4096)' "$mon" || true
	fi
	sleep 1
done
tr -d '\r' <"$log" >"$log.txt"

fail=0
expect() {
	if grep -q -- "$1" "$log.txt"; then echo "ok   $2"; else echo "FAIL $2"; fail=1; fi
}
expect 'mag-boot\|booting Chamesle t1' 'mag-boot ran and chainloaded loader.efi'
expect 'winchester .*: booting' 'winchester is PID 1'
expect '^Noel .* 1.0.0 Noel 1.0.0' 'uname -a: Noel 1.0.0'
expect '^Chamesle$' 'uname -o: Chamesle'
expect 'mount proc on /proc$' 'linprocfs on /proc'
expect 'mount sysfs on /compat/linux/sys' 'the Linuxulator under /compat/linux'
expect 'mount tmpfs on /tmp' 'tmpfs on /tmp'
expect '^fb0: there' '/dev/fb0 for con'
expect '^hello from a Linux binary' 'a Linux ELF ran through linux64'
expect '^/root/hello.exe$\|^exe: chamesle$' 'imgact_pe ran a .exe through kern.chamesle.pe_interpreter'
expect '^wine-11' 'wine --version'
expect '^ntsync: there' '/dev/ntsync'
expect '^firmware files: [1-9]' 'firmware in /boot/firmware'
expect 'chamesle: faraday on by pid' 'faraday on reached the kernel'
expect 'foobar password set' 'foobar --set'
expect 'foobar: not done' 'foobar stops at a no'
expect 'foobar: wrong password, not done' 'foobar refuses a wrong password'
expect 'chamesle: foobar dry run: would wipe' 'foobar dry run reached the kernel'
expect 'foobar: dry run, nothing wiped' 'foobar --dry-run returned'
expect 'path=/tmp/hello' 'why: the path'
expect 'lineage=[0-9]*:rifle<.*1:mag' 'why: the lineage up to winchester'
expect '== NOEL CHECK OK' 'the check ran to the end'
expect 'powering off' 'winchester powered off'
[ -e "$out/screen.ppm" ] && echo "screen: $out/screen.ppm"
[ $fail = 0 ]
