/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 The Chamesle Project */
/*
 * A static Linux program for the image: Linux's syscall numbers, and the
 * GNU ABI note by which Noel's Linuxulator knows it. Proves linux64 works.
 */
__asm__(".section .note.ABI-tag,\"a\"\n.align 4\n"
    ".long 4, 16, 1\n.asciz \"GNU\"\n.long 0, 3, 2, 0\n.text\n");

static long
lsys(long n, long a, long b, long c)
{
	long r;

	__asm__ volatile ("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c) : "rcx", "r11", "memory");
	return (r);
}

void
_start(void)
{
	static const char msg[] = "hello from a Linux binary\n";
	struct { char s[6][65]; } u;
	int i;

	lsys(1, 1, (long)msg, sizeof(msg) - 1);		/* write */
	if (lsys(63, (long)&u, 0, 0) == 0) {		/* uname, as Linux has it */
		for (i = 0; u.s[0][i]; i++)
			;
		lsys(1, 1, (long)"linux uname: ", 13);
		lsys(1, 1, (long)u.s[0], i);
		lsys(1, 1, (long)"\n", 1);
	}
	lsys(60, 0, 0, 0);				/* exit */
}
