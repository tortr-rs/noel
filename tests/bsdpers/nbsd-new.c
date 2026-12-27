/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 The Chamesle Project */
/*
 * NetBSD calls rescue does not reach: posix_spawn, epoll, memfd_create.
 * raw syscalls, no libc; built with NetBSD's ident note so Noel brands it.
 */
typedef unsigned long size_t;
typedef long ssize_t;

__asm__(
"	.section .note.netbsd.ident,\"a\",@note\n"
"	.p2align 2\n"
"	.long 7, 4, 1\n"
"	.asciz \"NetBSD\"\n"
"	.p2align 2\n"
"	.long 1100000000\n"
"	.text\n"
"	.globl _start\n"
"_start:\n"
#ifdef __i386__
"	mov %esp, %eax\n"
"	and $-16, %esp\n"
"	sub $12, %esp\n"
"	push %eax\n"
#else
"	mov %rsp, %rdi\n"
"	and $-16, %rsp\n"
#endif
"	call cmain\n"
"	hlt\n");

static long
sys(long n, long a, long b, long c, long d, long e, long f)
{
#ifdef __i386__
	/* the kernel reads the arguments off the stack, after a return slot */
	long v[7] = { 0, a, b, c, d, e, f };
	long r;
	char cf;

	__asm__ volatile("movl %%esp, %%esi; movl %3, %%esp; int $0x80; "
	    "movl %%esi, %%esp; setc %1" : "=a"(r), "=q"(cf) : "a"(n), "r"(v)
	    : "esi", "edx", "memory");
	return cf ? -r : r;
#else
	long r;
	char cf;
	register long r10 __asm__("r10") = d;
	register long r8 __asm__("r8") = e;
	register long r9 __asm__("r9") = f;

	__asm__ volatile("syscall; setc %1" : "=a"(r), "=r"(cf)
	    : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9)
	    : "rcx", "r11", "memory");
	return cf ? -r : r;
#endif
}

#define	SYS_exit	1
#define	SYS_write	4
#define	SYS_close	6
#define	SYS_read	3
#define	SYS_wait4	449
#define	SYS_pipe2	453
#define	SYS_posix_spawn	474
#define	SYS_memfd	500
#define	SYS_epoll_create1 502
#define	SYS_epoll_ctl	503
#define	SYS_epoll_pwait2 504
#define	SYS_lseek	199

static size_t
len(const char *s)
{
	size_t n = 0;

	while (s[n])
		n++;
	return n;
}

static void
say(const char *s)
{
	sys(SYS_write, 1, (long)s, len(s), 0, 0, 0);
}

static void
num(const char *what, long v)
{
	char b[24];
	int i = sizeof(b) - 1;
	int neg = v < 0;

	if (neg)
		v = -v;
	b[i] = 0;
	do
		b[--i] = "0123456789"[v % 10];
	while ((v /= 10) != 0);
	if (neg)
		b[--i] = '-';
	say(what);
	say(b + i);
	say(" ");
}

static void
check(const char *name, int ok)
{
	say(ok ? "== ok   " : "== FAIL ");
	say(name);
	say("\n");
}

struct fae { int action, fildes; union { struct { char *path; int oflag; unsigned mode; } open; int newfildes; } u; };
struct fa { unsigned size, len; struct fae *fae; };
struct epev { unsigned events; unsigned long long data; };

void
cmain(long *sp)
{
	char **envp = (char **)(sp + 1 + sp[0] + 1);
	char *argv[] = { "echo", "spawned", 0 };
	char *bad[] = { "nope", 0 };
	int pid = 0, st = 0, p[2], ep, mfd;
	long r;
	char buf[16];
	struct fae fe[2];
	struct fa fa = { 2, 2, fe };
	struct epev ev, out[4];

	r = sys(SYS_posix_spawn, (long)&pid, (long)"/nbsd/rescue/echo", 0, 0,
	    (long)argv, (long)envp);
	sys(SYS_wait4, pid, (long)&st, 0, 0, 0, 0);
	check("nbsd-posix_spawn", r == 0 && pid > 0 && st == 0);

	r = sys(SYS_posix_spawn, (long)&pid, (long)"/does/not/exist", 0, 0,
	    (long)bad, (long)envp);
	check("nbsd-posix_spawn-enoent", r == 2);

	/* file actions: the child's stdout is the pipe */
	sys(SYS_pipe2, (long)p, 0, 0, 0, 0, 0);
	fe[0].action = 1; fe[0].fildes = p[1]; fe[0].u.newfildes = 1;
	fe[1].action = 2; fe[1].fildes = p[0];
	r = sys(SYS_posix_spawn, (long)&pid, (long)"/nbsd/rescue/echo",
	    (long)&fa, 0, (long)argv, (long)envp);
	sys(SYS_close, p[1], 0, 0, 0, 0, 0);
	sys(SYS_wait4, pid, (long)&st, 0, 0, 0, 0);
	buf[0] = 0;
	r = sys(SYS_read, p[0], (long)buf, sizeof(buf), 0, 0, 0);
	check("nbsd-posix_spawn-fa", r == 8 && buf[0] == 's' && buf[6] == 'd');

	ep = sys(SYS_epoll_create1, 0, 0, 0, 0, 0, 0);
	sys(SYS_pipe2, (long)p, 0, 0, 0, 0, 0);
	ev.events = 1; ev.data = 0x1234567890ULL;
	r = sys(SYS_epoll_ctl, ep, 1, p[0], (long)&ev, 0, 0);
	sys(SYS_write, p[1], (long)"x", 1, 0, 0, 0);
	r = sys(SYS_epoll_pwait2, ep, (long)out, 4, 0, 0, 0);
	check("nbsd-epoll", ep >= 0 && r == 1 && (out[0].events & 1) &&
	    out[0].data == 0x1234567890ULL);

	mfd = sys(SYS_memfd, (long)"t", 1, 0, 0, 0, 0);
	r = sys(SYS_write, mfd, (long)"memfd", 5, 0, 0, 0);
	sys(SYS_lseek, mfd, 0, 0, 0, 0, 0);
	buf[0] = 0;
	r = sys(SYS_read, mfd, (long)buf, 5, 0, 0, 0);
	check("nbsd-memfd", mfd >= 0 && r == 5 && buf[0] == 'm' && buf[4] == 'd');

	sys(SYS_exit, 0, 0, 0, 0, 0, 0);
}
