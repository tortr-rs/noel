#!/bin/sh
# Linux and native programs wake each other on shared memory, as xshmfence needs, and the end of a Linux thread wakes who joins it
cd "$(dirname "$0")" && t=$(mktemp -d) || exit 1
trap 'rm -rf "${t:?}"' EXIT
cc -o $t/native native.c && cc --target=x86_64-unknown-linux-gnu -ffreestanding -fno-stack-protector -nostdlib -static \
    -fuse-ld=lld -o $t/linux linux.c || exit 1
dd if=/dev/zero of=$t/word bs=4096 count=1 2>/dev/null
bad=0
for w in linux native; do for k in linux native; do
	$t/$w w $t/word & sleep 1; $t/$k k $t/word; wait $! && echo "ok   $k wakes $w" || { echo "FAIL $k wakes $w"; bad=1; }
done; done
for w in j p; do $t/linux $w && echo "ok   a thread's end wakes $w" || { echo "FAIL a thread's end wakes $w"; bad=1; }; done
exit $bad
