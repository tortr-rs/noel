/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 The Chamesle Project */
/*
 * Noel smoke test: runs as PID 1 in QEMU, checks the kernel, powers off.
 * Raw syscalls, no libc. Never run it on a real machine.
 */

typedef unsigned long size_t;
typedef long ssize_t;

#define	SYS_write		4
#define	SYS_open		5
#define	SYS_close		6
#define	SYS_reboot		55
#define	SYS_dup2		90
#define	SYS___sysctl		202
#define	SYS_nmount		378
#define	SYS___sysctlbyname	570
#define	SYS_chamesle_faraday	700
#define	SYS_chamesle_foobar	701
#define	SYS_chamesle_origin	702

#define	O_RDWR		0x0002
#define	O_CREAT		0x0200
#define	RB_POWEROFF	0x4000
#define	EPERM		1
#define	EINVAL		22

#define	FOOBAR_MAGIC	0x666f6f62U

struct iovec {
	void	*iov_base;
	size_t	 iov_len;
};

static int failed;

/* FreeBSD: carry set means rax is an errno; return it negated. */
static long
sys(long n, long a, long b, long c, long d, long e, long f)
{
	register long r10 __asm__("r10") = d;
	register long r8 __asm__("r8") = e;
	register long r9 __asm__("r9") = f;
	long ret;
	char cf;

	__asm__ volatile ("syscall; setc %1"
	    : "=a"(ret), "=r"(cf), "+r"(r10), "+r"(r8), "+r"(r9)
	    : "a"(n), "D"(a), "S"(b), "d"(c)
	    : "rcx", "r11", "memory");
	return (cf ? -ret : ret);
}

static size_t
len(const char *s)
{
	size_t n;

	for (n = 0; s[n] != '\0'; n++)
		;
	return (n);
}

static int
has(const char *s, const char *sub)
{
	size_t i, n;

	n = len(sub);
	for (; *s != '\0'; s++) {
		for (i = 0; i < n && s[i] == sub[i]; i++)
			;
		if (i == n)
			return (1);
	}
	return (0);
}

static void
put(const char *s)
{
	sys(SYS_write, 1, (long)s, len(s), 0, 0, 0);
}

static void
putnum(long v)
{
	char buf[24], *p;
	int neg;

	p = buf + sizeof(buf) - 1;
	*p = '\0';
	neg = v < 0;
	if (neg)
		v = -v;
	do
		*--p = '0' + v % 10;
	while ((v /= 10) != 0);
	if (neg)
		*--p = '-';
	put(p);
}

static void
check(const char *what, long got, long want)
{
	put(got == want ? "ok   " : "FAIL ");
	put(what);
	put(" = ");
	putnum(got);
	if (got != want) {
		put(", want ");
		putnum(want);
		failed = 1;
	}
	put("\n");
}

static void
putsysctl(int a, int b)
{
	char buf[256];
	int mib[2] = { a, b };
	size_t n = sizeof(buf) - 1;

	if (sys(SYS___sysctl, (long)mib, 2, (long)buf, (long)&n, 0, 0) < 0)
		return;
	buf[n] = '\0';
	put(buf);
}

static long
setint(const char *name, int v)
{
	return (sys(SYS___sysctlbyname, (long)name, len(name), 0, 0, (long)&v,
	    sizeof(v)));
}

static long
mount_tmpfs(const char *path)
{
	struct iovec iov[] = {
		{ "fstype", 7 }, { "tmpfs", 6 },
		{ "fspath", 7 }, { (void *)path, 0 },
	};

	iov[3].iov_len = len(path) + 1;
	return (sys(SYS_nmount, (long)iov, 4, 0, 0, 0, 0));
}

void
_start(void)
{
	char buf[512];
	long fd, n;

	fd = sys(SYS_open, (long)"/dev/console", O_RDWR, 0, 0, 0, 0);
	sys(SYS_dup2, fd, 1, 0, 0, 0, 0);
	sys(SYS_dup2, fd, 2, 0, 0, 0, 0);

	put("\n== noel smoke: ");
	putsysctl(1, 1);	/* kern.ostype */
	put(" ");
	putsysctl(1, 2);	/* kern.osrelease */
	put("\n");
	putsysctl(1, 4);	/* kern.version */

	check("faraday status", sys(SYS_chamesle_faraday, 2, 0, 0, 0, 0, 0), 0);
	check("faraday on", sys(SYS_chamesle_faraday, 1, 0, 0, 0, 0, 0), 1);
	check("faraday status", sys(SYS_chamesle_faraday, 2, 0, 0, 0, 0, 0), 1);
	check("faraday off", sys(SYS_chamesle_faraday, 0, 0, 0, 0, 0, 0), 0);
	check("faraday bad mode", sys(SYS_chamesle_faraday, 9, 0, 0, 0, 0, 0),
	    -EINVAL);

	/* foobar: refusals, then a dry run. Never armed without dryrun. */
	check("foobar bad magic", sys(SYS_chamesle_foobar, 1, 0, 0, 0, 0, 0),
	    -EINVAL);
	check("foobar unarmed", sys(SYS_chamesle_foobar, FOOBAR_MAGIC, 0, 0, 0,
	    0, 0), -EPERM);
	check("set foobar_dryrun", setint("kern.chamesle.foobar_dryrun", 1), 0);
	if (!failed) {
		check("arm foobar", setint("kern.chamesle.foobar_armed", 1), 0);
		check("foobar dry run", sys(SYS_chamesle_foobar, FOOBAR_MAGIC,
		    0, 0, 0, 0, 0), 0);
		check("foobar disarmed itself", sys(SYS_chamesle_foobar,
		    FOOBAR_MAGIC, 0, 0, 0, 0, 0), -EPERM);
	}

	check("mount tmpfs /tmp", mount_tmpfs("/tmp"), 0);
	fd = sys(SYS_open, (long)"/tmp/hello", O_RDWR | O_CREAT, 0644, 0, 0, 0);
	check("create /tmp/hello", fd >= 0, 1);
	n = sys(SYS_chamesle_origin, fd, (long)buf, sizeof(buf), 0, 0, 0);
	check("origin length > 0", n > 0, 1);
	if (n > 0) {
		put(buf);
		check("origin lineage is init", has(buf, "lineage=1:init"), 1);
	}
	sys(SYS_close, fd, 0, 0, 0, 0, 0);

	put(failed ? "== NOEL SMOKE FAIL\n" : "== NOEL SMOKE OK\n");
	sys(SYS_reboot, RB_POWEROFF, 0, 0, 0, 0, 0);
	for (;;)
		;
}
