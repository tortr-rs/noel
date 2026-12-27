#!/usr/bin/env python3.12
"""nognu.py ROOT [WINE.TAR]: stops the build when something of the GNU project is in ROOT or in Wine's archive.

packages by name, libraries and programs by name, and every ELF and PE file by what GNU's code and GCC's runtime
leave in it. A licence of the GPL family alone is no reason: Wine and the ext4 tools have one and are not GNU's.
What mag installed for tools/window.pkgs alone is not looked at: the libraries of the installer's window are FreeBSD's
packages, and GLib and what it needs cannot be had without.
"""
import fnmatch, io, os, sys, tarfile

PKGS = """gettext* libidn* libunistring* libiconv readline* gmp mpfr mpc gcc* binutils* bash* coreutils gnulib* gawk gsed gtar
gmake* grep gnugrep findutils diffutils patch gnutls* nettle libtasn1 libgcrypt libgpg-error gnupg* glibc* less nano emacs*
wget* screen texinfo help2man autoconf* automake* libtool* m4 bison* gdb* gdbm* ncurses libcdio* parted* libmicrohttpd grub*
mpdecimal-gnu gperf cpio inetutils gzip tar sed ed which time groff guile* autogen autoopts""".split()
FILES = """libintl.* libasprintf.* libidn* libunistring* libiconv.so* libreadline.* libhistory.* libgmp.* libmpfr.* libmpc.* libstdc++*
libgomp* libgfortran* libquadmath* libopts* libgnutls* libnettle* libhogweed* libgcrypt* libtasn1* gettext* ngettext envsubst
idn idn2 indexinfo""".split()
# text of GNU's programs, and what GCC's C++ library and compiler leave
MARKS = [b'www.gnu.org/software', b'bug-gnu', b'@gnu.org', b'__gnu_cxx', b'GCC: (GNU)', b'AutoOpts']
# HighPoint's RAID drivers: their maker's own object files, which it compiled with GCC. no code of GNU's
# amdgpu_*_bin.ko: AMD's firmware, which runs on the card and not here
KNOWN = {'boot/noel/hptmv.ko', 'boot/noel/hptnr.ko', 'boot/noel/hptrr.ko', 'boot/noel/hpt27xx.ko'}
bad = []


def look(name, read):
    b = os.path.basename(name)
    if any(fnmatch.fnmatchcase(b, x) for x in FILES): bad.append((name, 'by its name')); return
    if name in KNOWN or fnmatch.fnmatchcase(name, 'boot/modules/amdgpu_*_bin.ko'): return
    d = read(4)
    if d[:4] != b'\x7fELF' and d[:2] != b'MZ': return
    d += read()
    for m in MARKS:
        if m in d: bad.append((name, m.decode())); return


root = sys.argv[1]
db = f'{root}/var/lib/mag'


def lines(f):
    return open(f).read().splitlines() if os.path.isfile(f) else []


def needed(*lists):
    seen, todo = set(), [w for f in lists for l in lines(f'{os.path.dirname(__file__)}/{f}') for w in l.split('#')[0].split()]
    while todo:
        p = todo.pop()
        if p not in seen:
            seen.add(p)
            todo += lines(f'{db}/{p}/deps')
    return seen


theirs = needed('window.pkgs') - needed('base.pkgs')
skip = {f for p in theirs for f in lines(f'{db}/{p}/files')}
for p in sorted(os.listdir(db)):
    if p not in theirs and any(fnmatch.fnmatchcase(p, x) for x in PKGS): bad.append((p, 'a package of GNU'))
for d, ds, fs in os.walk(root):
    ds[:] = [x for x in ds if not os.path.ismount(f'{d}/{x}') and os.path.relpath(f'{d}/{x}', root) not in ('var/cache', 'usr/share/zoneinfo')]
    for f in fs:
        p = f'{d}/{f}'
        if os.path.isfile(p) and not os.path.islink(p) and not f == 'wine.tar' and os.path.relpath(p, root) not in skip:
            with open(p, 'rb') as h: look(os.path.relpath(p, root), h.read)
if len(sys.argv) > 2:
    with tarfile.open(sys.argv[2]) as t:
        for m in t:
            if m.isfile(): look('wine.tar:' + m.name, t.extractfile(m).read)
for n, w in bad: print(f'nognu: {n}: {w}', file=sys.stderr)
print(f'nognu: {len(bad)} found' if bad else 'nognu: nothing of GNU in it')
sys.exit(bool(bad))
