/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 The Chamesle Project */
/*
 * Update a Chamesle stick without writing it whole: Noel boots with the ESP
 * as its root and this as init. It mounts the UFS root, copies the files
 * the ESP carries in /update over theirs, puts /update/mag.cfg in place of
 * /boot/mag.cfg, takes away the kernel and loader.rc that made the loader
 * pick the ESP (so the next boot is a normal one) and reboots.
 *
 * What changes is /update/update.sh, run with the stick's rifle; the UFS root
 * is at /mnt then.
 */

#define	SYS_read	3
#define	SYS_unlink	10
#define	SYS_write	4
#define	SYS_open	5
#define	SYS_close	6
#define	SYS_unmount	22
#define	SYS_sync	36
#define	SYS_reboot	55
#define	SYS_fsync	95
#define	SYS_nmount	378
#define	SYS_fork	2
#define	SYS_wait4	7
#define	SYS_execve	59
#define	SYS_exit	1

#define	O_RDONLY	0
#define	O_WRONLY	1
#define	O_RDWR		2
#define	O_CREAT		0x200
#define	O_TRUNC		0x400
#define	RB_AUTOBOOT	0
#define	MNT_FORCE	0x80000		/* a root put away uncleanly mounts too */
#define	MNT_UPDATE	0x10000

struct iovec { const void *base; unsigned long len; };

static char buf[1 << 16];
static int failed;

static long
sys(long n, long a, long b, long c)
{
	long r;
	char cf;

	__asm__ volatile ("syscall; setc %1" : "=a"(r), "=r"(cf)
	    : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "r8", "r9", "r10", "memory");
	return (cf ? -r : r);
}

static unsigned long
len(const char *s)
{
	unsigned long n;

	for (n = 0; s[n]; n++)
		;
	return (n);
}

static void
say(const char *a, const char *b)
{
	sys(SYS_write, 1, (long)a, len(a));
	sys(SYS_write, 1, (long)b, len(b));
	sys(SYS_write, 1, (long)"\n", 1);
}

static void
copy(const char *from, const char *to)
{
	long in, out, n;

	if ((in = sys(SYS_open, (long)from, O_RDONLY, 0)) < 0) {
		say("update: no ", from);
		failed = 1;
		return;
	}
	if ((out = sys(SYS_open, (long)to, O_WRONLY | O_CREAT | O_TRUNC, 0755)) < 0) {
		say("update: cannot write ", to);
		failed = 1;
		sys(SYS_close, in, 0, 0);
		return;
	}
	while ((n = sys(SYS_read, in, (long)buf, sizeof(buf))) > 0)
		if (sys(SYS_write, out, (long)buf, n) != n) {
			say("update: short write on ", to);
			failed = 1;
			break;
		}
	sys(SYS_fsync, out, 0, 0);
	sys(SYS_close, out, 0, 0);
	sys(SYS_close, in, 0, 0);
	if (!failed)
		say("update: ", to);
}

void
_start(void)
{
	struct iovec iov[] = {
		{ "fstype", 7 }, { "ufs", 4 },
		{ "fspath", 7 }, { "/mnt", 5 },
		{ "from", 5 }, { "/dev/gpt/noelroot", 18 },
	};
	long fd = sys(SYS_open, (long)"/dev/console", O_RDWR, 0), e;
	char num[4];

	sys(90, fd, 1, 0);		/* dup2 */
	sys(90, fd, 2, 0);
	struct iovec rw[] = {
		{ "fstype", 7 }, { "msdosfs", 8 },
		{ "fspath", 7 }, { "/", 2 },
		{ "rw", 3 }, { "", 1 },
	};

	/* the kernel mounted the ESP read-only: it gets a new mag.cfg below */
	if ((e = sys(SYS_nmount, (long)rw, 6, MNT_UPDATE)) < 0) {
		num[0] = '0' + -e / 10; num[1] = '0' + -e % 10; num[2] = 0;
		say("update: cannot make the ESP writable, nothing changed; errno ", num);
		for (;;)
			;
	}
	say("update: ", "mounting /dev/gpt/noelroot");
	if ((e = sys(SYS_nmount, (long)iov, 6, MNT_FORCE)) < 0) {
		num[0] = '0' + -e / 10; num[1] = '0' + -e % 10; num[2] = 0;
		say("update: cannot mount the root, nothing changed; errno ", num);
		for (;;)
			;
	}
	/* the rest is a rifle sh script, run with the stick's own rifle */
	{
		static char *argv[] = { "sh", "/update/update.sh", 0 };
		static char *envp[] = { "PATH=/mnt/bin", 0 };
		int st = 0;

		if (sys(SYS_fork, 0, 0, 0) == 0) {
			sys(SYS_execve, (long)"/mnt/bin/rifle", (long)argv, (long)envp);
			sys(SYS_exit, 127, 0, 0);
		}
		sys(SYS_wait4, -1, (long)&st, 0);
		if (st != 0) {
			say("update: ", "update.sh failed");
			failed = 1;
		}
	}
	sys(SYS_unmount, (long)"/mnt", 0, 0);
	if (failed) {
		say("update: ", "something failed (above); mag.cfg left as it is");
		for (;;)
			;
	}
	copy("/update/mag.cfg", "/boot/mag.cfg");
	sys(SYS_unlink, (long)"/boot/kernel/kernel", 0, 0);
	sys(SYS_unlink, (long)"/boot/loader.rc", 0, 0);
	sys(SYS_sync, 0, 0, 0);
	say("update: ", "done, rebooting into Chamesle");
	sys(SYS_reboot, RB_AUTOBOOT, 0, 0);
	for (;;)
		;
}
