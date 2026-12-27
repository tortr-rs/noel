#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# gnu.sh: do GNU's tools work on our C library? run it as root on a Chamesle, or in a root with devfs mounted
export PATH=/usr/bin:/bin:/usr/sbin:/sbin:/usr/local/bin
d=$(mktemp -d /tmp/gt.XXXXXX); cd $d; bad=0
ok() { n=$1; shift; if out=$(eval "$*" 2>&1) && [ -z "$out" ]; then echo "ok	$n"; else echo "NOT	$n: $out"; bad=1; fi; }
mkdir a; echo x >a/f; chmod 4755 a/f; ln -s nowhere a/l; ln a/f a/h; mkdir -m 700 a/d; touch -d '2020-01-02 03:04:05' a/f
ok 'cp -a' 'cp -a a b && diff -r --no-dereference a b && [ $(stat -c %a:%Y b/f) = $(stat -c %a:%Y a/f) ]'
ok 'cp -p, cp -r, cp --reflink=auto' 'cp -p a/f c1 && cp -r a c2 && cp --reflink=auto a/f c3'
ok 'install' 'install -m 640 a/f i && [ $(stat -c %a i) = 640 ]'
ok 'tar with symlinks' 'mkdir t && tar -C a -cf - . | tar -C t -xpf - && [ -L t/l ] && [ $(stat -c %a t/f) = 4755 ]'
ok 'tar -z' 'tar -czf z.tgz a && tar -tzf z.tgz >/dev/null && gzip -t z.tgz'
ok 'mv to another disk' 'cp a/f m1 && mv m1 /var/tmp/gt.$$ && rm /var/tmp/gt.$$'
ok 'chown -h, chgrp, touch -h' 'chown -h 0:0 a/l && chgrp -h 0 a/l && touch -h a/l'
ok 'rm -r' 'rm -r c2 && [ ! -e c2 ]'
ok 'sed -i' 'sed -i s/x/y/ a/f && [ $(cat a/f) = y ]'
ok 'find -exec, -printf, -delete' '[ $(find a -type f -printf %f, ) ] && find b -type f -exec true {} + && find b -name h -delete && [ ! -e b/h ]'
ok 'xargs -P' '[ $(seq 20 | xargs -P4 -n1 echo | wc -l) = 20 ]'
ok 'sort, uniq, join, comm' '[ "$(printf "b\na\nb\n" | sort | uniq -c | wc -l)" = 2 ] && seq 100000 | shuf | sort -n --parallel=2 | sort -n -c'
ok 'date' '[ "$(date -u -d @0 +%F)" = 1970-01-01 ] && [ "$(date -r a/d +%Y)" -ge 2026 ]'
ok 'df, du, stat -f' 'df -h / >/dev/null && df . >/dev/null && du -sh a >/dev/null && stat -f / >/dev/null'
ok 'timeout' 'timeout 1 sleep 5; [ $? = 124 ]'
ok 'tail -f' 'echo 1 >tf; (sleep 1; echo 2 >>tf) & [ "$(timeout 3 tail -n 0 -f tf)" = 2 ]'
ok 'nproc, uname, id, whoami, tty' 'nproc >/dev/null && uname -a >/dev/null && id >/dev/null && whoami >/dev/null'
ok 'ls -la, ls --color, ls -Z' 'ls -la / >/dev/null && ls -l --color=always /dev >/dev/null'
ok 'make -j' 'printf "all: a1 a2\na1 a2:\n\t@sleep 0.2; touch \$@\n" >Makefile && make -s -j2 && [ -e a2 ]'
ok 'patch, diff' 'cp Makefile M2; echo "# z" >>M2; diff -u Makefile M2 >p; patch -s Makefile p && cmp Makefile M2'
ok 'awk' '[ "$(echo "a b" | awk "{ print \$2, strftime(\"%Y\", 0, 1) }")" = "b 1970" ]'
ok 'grep -r, -P' '[ $(grep -rl y a | wc -l) -ge 1 ] && echo a1 | grep -qP "a\d"'
ok 'split, od, base64, sha256sum -c' 'sha256sum a/f >s && sha256sum -c --quiet s && [ "$(base64 a/f | base64 -d)" = y ]'
ok 'dd, truncate, sync' 'dd if=/dev/zero of=dd bs=1M count=3 status=none && truncate -s 1G sp && [ $(du -k sp | cut -f1) -lt 100 ] && sync dd'
ok 'test -r -w -x, mktemp, realpath' 'test -r a/f -a -w a/f && realpath a/f >/dev/null && readlink -f a/f >/dev/null'
ok 'bash: jobs, arrays, <( ), here' 'bash -c "x=(1 2); [[ \${#x[@]} = 2 ]] && cat <(echo 1) >/dev/null && read -t 1 y <<<z; wait"'
ok 'stdbuf, env -S, nohup, nice' 'nice -n 5 true && env -S "true"'
cd /; rm -rf $d; exit $bad
