/* the Linux side: ./linux w|k FILE, waits for or wakes the word at the start of FILE.  No libc. */
#define	NR_open		2
#define	NR_mmap		9
#define	NR_futex	202
#define	NR_exit		60

static long
sys(long n, long a, long b, long c, long d, long e, long f)
{
	register long r10 __asm__("r10") = d, r8 __asm__("r8") = e, r9 __asm__("r9") = f;
	long r;

	__asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c),
	    "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
	return (r);
}

__attribute__((used)) void
start(long *sp)
{
	char **av = (char **)(sp + 1);
	long to[2] = { 3, 0 }, r;
	volatile int *p;

	r = sys(NR_open, (long)av[2], 2, 0, 0, 0, 0);
	p = (void *)sys(NR_mmap, 0, 4096, 3, 1, r, 0);
	if (av[1][0] == 'w')	/* 0: woken */
		r = sys(NR_futex, (long)p, 0, 0, (long)to, 0, 0);
	else			/* 1: woke one */
		r = sys(NR_futex, (long)p, 1, 1, 0, 0, 0) == 1 ? 0 : 1;
	sys(NR_exit, r != 0, 0, 0, 0, 0, 0);
}

__asm__(".globl _start\n_start: mov %rsp, %rdi\n and $-16, %rsp\n call start\n");
