#!/usr/bin/env python3.12
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
"""Chamesle's base as mag packages, from a finished root (tools/liveroot.sh system).

    mkpkgs.py all ROOT REPO KEY      prepare, pack, register: what the image build runs, as root
    mkpkgs.py prepare ROOT KEY       the repo's line and key, and the /compat templates, into ROOT
    mkpkgs.py pack ROOT REPO KEY     the packages whose files changed into REPO/amd64, and its signed index
    mkpkgs.py register ROOT REPO     ROOT's package database says it has what REPO has

REPO is what https://chamesle.org/repo/noel serves. A package keeps its version while its files are the same.
One over 50 MB goes to REPO/assets instead, and the index points at the release it is an asset of (ASSETS in the
environment is another place). What is in a package follows from the root: the rules are in owner(), and a file nobody
claims is chamesle-tools'.
"""
import base64, fnmatch, hashlib, io, lzma, os, re, shutil, stat, subprocess, sys, tarfile, tempfile, time, zlib
from concurrent.futures import ProcessPoolExecutor

ARCH = 'amd64'
URL = 'https://chamesle.org/repo/noel'
LIMIT = 50 * 1000 * 1000        # in git GitHub grumbles from here and refuses twice that
ASSETS = os.environ.get('ASSETS', 'https://github.com/tortr-rs/noel/releases/download/repo')
DESC = {
    'noel': 'the kernel, its modules and graphics drivers',
    'noel-wine': "Noel's Wine, for Windows programs",
    'chamesle-libc': 'the C library and dynamic linker',
    'rifle': 'the system utils: net, doas, faraday, joey and more, beside GNU\'s commands',
    'mag': 'the system management: packages, and winchester, the init and services',
    'chamesle-tools': "FreeBSD's tools for the hardware, and its libraries",
    'noel-firmware': "firmware and drivers whose makers keep the source closed",
    'chamesle-base': "Chamesle's services, settings and loader files, and GNU's commands under their own names",
    'chamesle-dev': 'what a compiler wants of the base: its headers, and its libraries to link with',
    'carbine': 'the desktop',
}
# the names of rifle's and FreeBSD's tools that are GNU's now are chamesle-base's: it comes first, and what the other two
# let go of is there already. at no moment is there no sh
# the C library first, and one that has what GNU's programs call: an upgrade from before them goes in this order
DEPS = {'chamesle-base': ['chamesle-libc>=1.20261227-r3', 'noel', 'noel-wine', 'mag'] + sorted(l.split('#')[0].strip() for l in open(os.path.join(os.path.dirname(__file__), 'gnu.pkgs')) if l.split('#')[0].strip()),
        'chamesle-dev': ['chamesle-libc', 'chamesle-tools'], 'rifle': ['chamesle-base'], 'chamesle-tools': ['chamesle-base'],
        'carbine': [l.split('#')[0].strip() for l in open(os.path.join(os.path.dirname(__file__), 'carbine.pkgs'))
                    if l.split('#')[0].strip()]}

# the machine's own: made by the installer, the user or a running system. no package has them
OWN = '''etc/master.passwd etc/passwd etc/pwd.db etc/spwd.db etc/group etc/hostname etc/hostid etc/machine-id etc/hosts
etc/motd etc/motd.* etc/fstab etc/keymap etc/localtime etc/resolv.conf etc/wpa_supplicant.conf etc/winchester/enabled/*
etc/dinit.d/getty-ttyv0 etc/dinit.d/getty-ttyv0.* etc/ssh/ssh_host_* boot/loader.conf boot/efi/* boot/modules/* boot/noel.old/*
boot/noel/wine/* var/* dev/* proc/* run/* tmp/* mnt/* home/* root/* compat/* *.mag-new *.new usr/local/lib/* usr/local/share/*
usr/local/bin/* usr/local/sbin/* usr/share/chamesle/closed/*'''.split()

LIBC = {'lib/libc-chamesle.so', 'lib/libc.so.7', 'lib/libsys.so.7', 'lib/libthr.so.3', 'lib/libm.so.5', 'libexec/ld-elf.so.1'}
MAG = {'usr/bin/mag', 'usr/bin/svc', 'usr/bin/winchester', 'sbin/init', 'usr/sbin/service'}
BASE = '''etc/* boot/* usr/local/etc/* usr/libexec/chamesle/* usr/bin/chamesle-* usr/share/chamesle/* usr/share/licenses/chamesle/* sbin/shutdown
sbin/reboot sbin/halt sbin/poweroff'''.split()

SCRIPTS = {
    'noel': {
        'pre-upgrade': r'''#!/bin/sh
# the kernel that runs stays in the menu as noel.old. the new files come in by rename, so links are enough
n=/boot/noel o=/boot/noel.old mark=/var/db/noel-upgrading
[ -e $mark ] && exit 0          # an upgrade that was cut short: $n is half new
v=$(uname -v | tr ' ' '\n' | grep -E '^(noel-)?n[0-9]+-' | tr -d ':')
if [ -n "$v" ] && grep -qF "$v" $n/kernel; then
	rm -rf $o.tmp; mkdir -p $o.tmp/wine || exit 1
	for f in $n/*; do [ -f "$f" ] && { ln "$f" $o.tmp/ || exit 1; }; done
	rm -rf $o; mv $o.tmp $o || exit 1
fi
# what has no source is the package noel-firmware now. a system that had it here keeps it
mkdir -p /boot/modules
for f in $(cd $n && ls CLOSED 2>/dev/null); do [ ! -f $n/$f ] || [ -e /boot/modules/$f ] || cp -p $n/$f /boot/modules/ || exit 1; done
kldxref /boot/modules 2>/dev/null
mkdir -p /var/db; : >$mark; sync
'''.replace('CLOSED', ' '.join(open(os.path.join(os.path.dirname(__file__), 'closed.mods')).read().split())),
        'post-upgrade': r'''#!/bin/sh
touch /boot/noel/linker.hints     # as new as the modules it lists, or the kernel warns of each
sync; rm -f /var/db/noel-upgrading
# until the restart, modules still have to be the running kernel's
[ -S /run/winchester.sock ] && [ -d /boot/noel.old ] && [ "$(sysctl -n kern.bootfile)" = /boot/noel/kernel ] &&
	sysctl kern.module_path='/boot/noel.old;/boot/modules' >/dev/null
echo ":: the new kernel runs after a restart; the old one is noel.old in the menu"
'''},
    'chamesle-base': {
        'pre-upgrade': r'''#!/bin/sh
u=/boot/firmware/intel-ucode.bin        # it was in this package once: who has it keeps it
[ ! -f $u ] || ln -f $u $u.kept
''',
        'post-upgrade': r'''#!/bin/sh
u=/boot/firmware/intel-ucode.bin
[ ! -f $u.kept ] || { [ -f $u ] || mv $u.kept $u; rm -f $u.kept; }
# a system in /compat that is new since the last upgrade. one the user took out stays out
t=/usr/share/chamesle/compat seen=/var/db/chamesle-compat
for d in $t/*; do
	n=${d##*/}
	[ -d "$d" ] && ! grep -qx "$n" $seen 2>/dev/null || continue
	[ -e /compat/$n ] || { mkdir -p /compat; cp -R "$d" /compat/$n; }
	echo "$n" >>$seen
done
/usr/libexec/chamesle/boot-update
exit 0
'''},
}


def match(p, pats):
    return any(fnmatch.fnmatchcase(p, x) for x in pats)


def fail(*a):
    sys.exit('mkpkgs: ' + ' '.join(map(str, a)))


def taken(root):
    """the files of packages that are not ours"""
    s, db = set(), f'{root}/var/lib/mag'
    for n in os.listdir(db) if os.path.isdir(db) else []:
        if n not in DESC and os.path.isfile(f'{db}/{n}/files'):
            s.update(open(f'{db}/{n}/files').read().split('\n'))
    return s


def owner(root, p):
    if p == 'boot/noel/wine.tar': return 'noel-wine'
    if p.startswith(('boot/noel/', 'usr/share/licenses/noel/')): return 'noel'
    if p in LIBC: return 'chamesle-libc'
    if p in MAG: return 'mag'
    f = f'{root}/{p}'
    if p == 'bin/sh' or (os.path.islink(f) and os.readlink(f).startswith('/usr/local/bin/')): return 'chamesle-base'
    if p in ('usr/bin/rifle', 'usr/bin/doas') or (os.path.islink(f) and os.path.basename(os.readlink(f)) == 'rifle'): return 'rifle'
    return 'chamesle-base' if match(p, BASE) else 'chamesle-tools'


def rootof(root, name):
    """where a package's files are: carbine's and chamesle-dev's are not on the stick, tools/liveroot.sh puts them beside the root"""
    beside = lambda d: os.path.join(os.path.dirname(os.path.abspath(root)), d)
    if name == 'noel-firmware': return f'{root}/usr/share/chamesle/closed'
    if name == 'chamesle-dev': return beside('dev-root')
    return os.environ.get('CARBINE_ROOT', beside('carbine-root')) if name == 'carbine' else root


def files(root):
    """{package: [path]}, every file of the base in exactly one"""
    r, others = {n: [] for n in DESC}, taken(root)
    l = f'{root}/usr/share/chamesle/stick.files'
    for n in ('carbine', 'chamesle-dev'):
        c = rootof(root, n)
        r[n] = [os.path.relpath(f'{d}/{f}', c) for d, ds, fs in os.walk(c) for f in fs + [x for x in ds if os.path.islink(f'{d}/{x}')]]
    c = rootof(root, 'noel-firmware')
    theirs = taken(c)
    r['noel-firmware'] = [p for d in ('modules', 'firmware') for d, _, fs in os.walk(f'{c}/boot/{d}') for f in fs
                          if (p := os.path.relpath(f'{d}/{f}', c)) not in theirs and f != 'linker.hints']
    if os.path.exists(l): others.update(open(l).read().splitlines())      # the window's, part of carbine
    for d, ds, fs in os.walk(root, onerror=lambda e: fail(e)):
        rel = os.path.relpath(d, root)
        rel = '' if rel == '.' else rel + '/'
        ds[:] = sorted(x for x in ds if not match(rel + x + '/x', OWN) or os.path.islink(f'{d}/{x}'))
        for f in sorted(fs + [x for x in ds if os.path.islink(f'{d}/{x}')]):
            p = rel + f
            if match(p, OWN) or p in others: continue
            if not stat.S_ISREG(m := os.lstat(f'{root}/{p}').st_mode) and not stat.S_ISLNK(m): fail('what is', p)
            r[owner(root, p)].append(p)
    for n in r:
        r[n].sort(key=lambda p: (p == 'boot/noel/kernel', p))
        if not r[n]: fail(n, 'has no files')
    return r


def sha(f):
    with open(f, 'rb') as h: return hashlib.file_digest(h, 'sha256').hexdigest()


def digest(root, name, paths):
    h = hashlib.sha256(repr((DEPS.get(name), SCRIPTS.get(name))).encode())
    for p in paths:
        s = os.lstat(f'{root}/{p}')
        what = os.readlink(f'{root}/{p}') if stat.S_ISLNK(s.st_mode) else sha(f'{root}/{p}')
        h.update(repr((p, s.st_mode, s.st_uid, s.st_gid, what)).encode())
    return h.hexdigest()


def segment(entries):
    """a gzip member with a tar that does not end, so that the next one goes on"""
    b = io.BytesIO()
    t = tarfile.open(fileobj=b, mode='w', format=tarfile.USTAR_FORMAT)
    for name, data, mode in entries:
        i = tarfile.TarInfo(name)
        i.size, i.mode = len(data), mode
        t.addfile(i, io.BytesIO(data))
    b.truncate(t.offset)
    z = zlib.compressobj(9, wbits=31)
    return z.compress(b.getvalue()) + z.flush()


def sign(key, data):
    p = subprocess.run(['openssl', 'dgst', '-sha256', '-sign', key], input=data, stdout=subprocess.PIPE)
    if p.returncode: fail('openssl cannot sign with', key)
    return segment([(f'.SIGN.RSA256.{os.path.basename(key)}.pub', p.stdout, 0o644)])


class Xz:
    def __init__(self, f): self.f, self.h, self.z = f, hashlib.sha256(), lzma.LZMACompressor(preset=6)
    def put(self, b): self.h.update(b); self.f.write(b)
    def write(self, b): self.put(self.z.compress(b)); return len(b)
    def end(self): self.put(self.z.flush())


def pack(root, out, key, name, ver, paths, dig):
    data = tempfile.NamedTemporaryFile(dir=out, prefix='.data')
    x, size, dirs = Xz(data), 0, set()
    t = tarfile.open(fileobj=x, mode='w|', format=tarfile.GNU_FORMAT)

    def add(p):
        nonlocal size
        i = t.gettarinfo(f'{root}/{p}', p)
        if i.islnk(): i.type, i.linkname, i.size = tarfile.REGTYPE, '', os.lstat(f'{root}/{p}').st_size
        # mag goes by the names, and root's group is wheel here
        if i.uid == 0: i.uname = 'root'
        if i.gid == 0: i.gname = 'root'
        if i.isreg():
            size += i.size
            with open(f'{root}/{p}', 'rb') as h: t.addfile(i, h)
        else: t.addfile(i)

    for p in paths:
        up = p.split('/')[:-1]
        for k in range(1, len(up) + 1):
            d = '/'.join(up[:k])
            if d not in dirs: dirs.add(d); add(d)
        add(p)
    t.close(); x.end(); data.flush()
    info = [f'pkgname = {name}', f'pkgver = {ver}', f'pkgdesc = {DESC[name]}', 'url = https://chamesle.org', f'builddate = {int(time.time())}',
        f'size = {size}', f'arch = {ARCH}'] + [f'depend = {d}' for d in DEPS.get(name, [])] + [f'datahash = {x.h.hexdigest()}']
    ctl = segment([('.PKGINFO', ('\n'.join(info) + '\n').encode(), 0o644)] + [('.' + k, v.encode(), 0o755) for k, v in SCRIPTS.get(name, {}).items()])
    f = f'{out}/{name}-{ver}.apk'
    with open(f + '.part', 'wb') as h, open(data.name, 'rb') as d:
        h.write(sign(key, ctl)); h.write(ctl); shutil.copyfileobj(d, h, 1 << 20)
    n = os.path.getsize(f + '.part')
    os.rename(f + '.part', f)
    e = dict(C='Q2' + base64.b64encode(hashlib.sha256(ctl).digest()).decode(), P=name, V=ver, A=ARCH, S=n, I=size, T=DESC[name], U='https://chamesle.org', c=dig)
    if name in DEPS: e['D'] = ' '.join(DEPS[name])
    return {k: str(v) for k, v in e.items()}


def index(repo):
    """{package: its entry} of REPO's index"""
    f = f'{repo}/{ARCH}/APKINDEX.tar.gz'
    if not os.path.exists(f): return {}
    b, text = open(f, 'rb').read(), ''
    while b:
        z = zlib.decompressobj(31)
        d = z.decompress(b) + z.flush() + b'\0' * 1024
        b = z.unused_data
        for i in (t := tarfile.open(fileobj=io.BytesIO(d))):
            if i.name == 'APKINDEX': text = t.extractfile(i).read().decode()
    return {e['P']: e for e in (dict(l.split(':', 1) for l in x.split('\n')) for x in text.strip().split('\n\n') if x)}


def version(root, old):
    v = open(f'{root}/etc/chamesle-version').read().strip() + time.strftime('.%Y%m%d')
    if not old or re.sub(r'-r\d+$', '', old) != v: return v
    m = re.search(r'-r(\d+)$', old)
    return f'{v}-r{int(m[1]) + 1 if m else 1}'


def put(f, text, mode=0o644):
    os.makedirs(os.path.dirname(f), exist_ok=True)
    with open(f, 'w') as h: h.write(text)
    os.chmod(f, mode)


def prepare(root, key):
    pub = os.path.basename(key) + '.pub'
    put(f'{root}/etc/mag/keys/{pub}', open(key + '.pub').read())
    f = f'{root}/etc/mag/repos'
    t = open(f).read()
    if URL not in t: put(f, URL + '\n' + t)
    to = f'{root}/usr/share/chamesle/compat'
    shutil.rmtree(to, ignore_errors=True)
    seen = []
    for n in sorted(os.listdir(f'{root}/compat')) if os.path.isdir(f'{root}/compat') else []:
        if os.path.isdir(f'{root}/compat/{n}/etc/mag'):
            shutil.copytree(f'{root}/compat/{n}/etc/mag', f'{to}/{n}/etc/mag', symlinks=True)
            seen.append(n)
    put(f'{root}/var/db/chamesle-compat', ''.join(n + '\n' for n in seen))


def do_pack(root, repo, key):
    out, big = f'{repo}/{ARCH}', f'{repo}/assets'
    os.makedirs(out, exist_ok=True); os.makedirs(big, exist_ok=True)
    for x in os.listdir(out):       # of a run that was cut short
        if x.startswith('.data') or x.endswith('.part'): os.unlink(f'{out}/{x}')
    own, have, new, jobs = files(root), index(repo), {}, {}
    apk = lambda e: f'{e["P"]}-{e["V"]}.apk'
    with ProcessPoolExecutor(4) as ex:
        for n, paths in own.items():
            dig, o = digest(rootof(root, n), n, paths), have.get(n)
            if o and o.get('c') == dig and any(os.path.exists(f'{d}/{apk(o)}') for d in (out, big)): new[n] = dict(o, T=DESC[n])
            else: jobs[n] = ex.submit(pack, rootof(root, n), out, key, n, version(root, o and o['V']), paths, dig)
        for n, j in jobs.items(): new[n] = j.result()
    keep = {out: {'APKINDEX.tar.gz'}, big: set()}
    for n, e in new.items():
        e.pop('F', None)
        d = big if int(e['S']) >= LIMIT else out
        if d == big: e['F'] = f'{ASSETS}/{apk(e)}'
        a = f'{big if d == out else out}/{apk(e)}'
        if os.path.exists(a): os.rename(a, f'{d}/{apk(e)}')
        keep[d].add(apk(e))
    for n in DESC: print(f'{n:15} {new[n]["V"]:18} {int(new[n]["S"]) / 1e6:6.1f} MB {len(own[n]):5} files', 'asset ' * ('F' in new[n]) + 'as it was' * (n not in jobs))
    text = '\n'.join(''.join(f'{k}:{v}\n' for k, v in new[n].items()) for n in DESC) + '\n'
    ix = segment([('DESCRIPTION', time.strftime('chamesle noel %Y%m%d').encode(), 0o644), ('APKINDEX', text.encode(), 0o644)])
    f = f'{out}/APKINDEX.tar.gz'
    with open(f + '.part', 'wb') as h: h.write(sign(key, ix) + ix)
    os.rename(f + '.part', f)
    who = os.stat(repo)
    for d in (out, big):
        for x in os.listdir(d):
            if x not in keep[d]: os.unlink(f'{d}/{x}')
            elif not os.geteuid(): os.chown(f'{d}/{x}', who.st_uid, who.st_gid)
        if not os.geteuid(): os.chown(d, who.st_uid, who.st_gid)


def register(root, repo):
    have, own = index(repo), files(root)
    del own['carbine'], own['chamesle-dev']      # in the repo, not on the stick
    for n, paths in own.items():
        if n not in have: fail(n, 'is not in', repo)
        if have[n].get('c') != digest(rootof(root, n), n, paths): fail(f"{n}: the root's files are not the package's, pack first")
    for n, paths in own.items():
        d = f'{rootof(root, n)}/var/lib/mag/{n}'
        shutil.rmtree(d, ignore_errors=True)
        put(f'{d}/version', have[n]['V'] + '\n')
        put(f'{d}/files', ''.join(p + '\n' for p in sorted(paths)))
        put(f'{d}/deps', ''.join(x + '\n' for x in DEPS.get(n, [])))
        put(f'{d}/provides', '\n')
        put(f'{d}/explicit', '')
        put(f'{d}/etcsums', ''.join(f'{sha(f"{root}/{p}")} {p}\n' for p in sorted(paths)
            if p.startswith(('etc/', 'usr/local/etc/')) and not os.path.islink(f'{root}/{p}')))
        for k, v in SCRIPTS.get(n, {}).items(): put(f'{d}/{k}', v, 0o755)
    print(f'{len(own)} packages registered in {root}')


def main(a):
    if len(a) == 4 and a[0] == 'all': prepare(a[1], a[3]); do_pack(*a[1:]); register(a[1], a[2])
    elif len(a) == 3 and a[0] == 'prepare': prepare(*a[1:])
    elif len(a) == 4 and a[0] == 'pack': do_pack(*a[1:])
    elif len(a) == 3 and a[0] == 'register': register(*a[1:])
    else: sys.exit(__doc__)


if __name__ == '__main__': main(sys.argv[1:])
