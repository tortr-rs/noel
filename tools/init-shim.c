/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 The Chamesle Project */
/*
 * For check images: PID 1 with the console on 0, 1 and 2, then exec
 * mag as init, still PID 1, so whatever it says early is seen.
 */
static long
sys(long n, long a, long b, long c)
{
	long r;

	__asm__ volatile ("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory");
	return (r);
}

/* fork, exec path with one argument, wait */
static void
run(const char *path, const char *arg)
{
	char *argv[] = { (char *)path, (char *)arg, 0 }, *envp[] = { 0 };
	int st;

	if (sys(2, 0, 0, 0) == 0) {				/* fork */
		sys(59, (long)path, (long)argv, (long)envp);
		sys(1, 127, 0, 0);
	}
	sys(7, -1, (long)&st, 0);				/* wait4, no rusage */
}

void
_start(void)
{
	static char *argv[] = { "init", 0 };
	static char *envp[] = { 0 };
	long fd = sys(5, (long)"/dev/console", 2, 0);		/* open, O_RDWR */

	sys(90, fd, 0, 0);					/* dup2 */
	sys(90, fd, 1, 0);
	sys(90, fd, 2, 0);
	run("/usr/bin/mag", "--version");
	run("/bin/echo", "init-shim: rifle runs");
	sys(4, 1, (long)"init-shim: exec /usr/bin/mag as init\n", 37);
	sys(59, (long)"/usr/bin/mag", (long)argv, (long)envp);	/* execve */
	sys(4, 1, (long)"init-shim: exec failed\n", 23);
	for (;;)
		;
}
