/*
 * the Linux side, no libc: ./linux w|k FILE waits for or wakes the word at the start of FILE,
 * ./linux j|p waits for a thread to end, with a shared or a private wait
 */
#define	NR_open		2
#define	NR_mmap		9
#define	NR_futex	202
#define	NR_exit		60
#define	NR_exit_group	231
#define	CLONE_THREAD	0x250f00	/* VM FS FILES SIGHAND THREAD SYSVSEM CHILD_CLEARTID */

static long
sys(long n, long a, long b, long c, long d, long e, long f)
{
	register long r10 __asm__("r10") = d, r8 __asm__("r8") = e, r9 __asm__("r9") = f;
	long r;

	__asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c),
	    "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
	return (r);
}

/* 0: the end of a thread that sleeps a second wakes who waits for it */
static int
join(int op)
{
	static char stack[4096] __attribute__((aligned(16)));
	static volatile int tid = 1;
	static long second[2] = { 1, 0 };
	long to[2] = { 3, 0 }, r;
	register long r10 __asm__("r10") = (long)&tid;

	__asm__ volatile("syscall\n test %%eax, %%eax\n jnz 1f\n"
	    "mov $35, %%eax\n mov %4, %%rdi\n xor %%esi, %%esi\n syscall\n"
	    "mov $60, %%eax\n xor %%edi, %%edi\n syscall\n 1:"
	    : "=a"(r) : "a"(56L), "D"(CLONE_THREAD), "S"(stack + sizeof(stack)), "b"(second),
	    "d"(0L), "r"(r10) : "rcx", "r11", "memory");
	if (r < 0)
		return (1);
	return (sys(NR_futex, (long)&tid, op, 1, (long)to, 0, 0) != 0 || tid != 0);
}

__attribute__((used)) void
start(long *sp)
{
	char **av = (char **)(sp + 1);
	long to[2] = { 3, 0 }, r;
	volatile int *p;

	if (av[1][0] == 'j' || av[1][0] == 'p')
		sys(NR_exit_group, join(av[1][0] == 'p' ? 128 : 0), 0, 0, 0, 0, 0);
	r = sys(NR_open, (long)av[2], 2, 0, 0, 0, 0);
	p = (void *)sys(NR_mmap, 0, 4096, 3, 1, r, 0);
	if (av[1][0] == 'w')	/* 0: woken */
		r = sys(NR_futex, (long)p, 0, 0, (long)to, 0, 0);
	else			/* 1: woke one */
		r = sys(NR_futex, (long)p, 1, 1, 0, 0, 0) == 1 ? 0 : 1;
	sys(NR_exit, r != 0, 0, 0, 0, 0, 0);
}

__asm__(".globl _start\n_start: mov %rsp, %rdi\n and $-16, %rsp\n call start\n");
