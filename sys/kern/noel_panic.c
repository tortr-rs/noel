/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The Chamesle project
 */

/* the crash screen. the other processors are stopped: no memory is allocated, no lock is waited for */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/cons.h>
#include <sys/kdb.h>
#include <sys/kernel.h>
#include <sys/linker.h>
#include <sys/noel.h>
#include <sys/proc.h>
#include <sys/stack.h>
#include <sys/sysctl.h>

#include <machine/trap.h>

#define	LABEL	"   %-15s"
#define	WIDTH	58
#define	FRAMES	8

extern int debugger_on_panic;
extern struct kdb_dbbe *kdb_dbbe;

static u_int trap_type;
static uintptr_t trap_pc, trap_va;
static bool shown, dumped;

static const struct { const char *in, *say; } words[] = {
	{ "kdb_sysctl_panic", "Somebody asked for this crash with sysctl debug.kdb.panic." },
	{ "mount root", "The disk or partition with the system could not be used." },
	{ "no init", "The first program of the system, init, is missing or does not run." },
	{ "Going nowhere without my init", "The first program of the system, init, ended." },
	{ "kmem_malloc", "The kernel ran out of memory." },
	{ "out of swap", "The computer ran out of memory." },
	{ "ufs_", "The kernel found an error in a file system." },
	{ "ffs_", "The kernel found an error in a file system." },
	{ "zfs", "The kernel found an error in a file system." },
	{ "NMI", "The hardware reported a serious error." },
	{ "achine check", "The hardware reported a serious error." },
	{ "double fault", "The kernel ran out of stack, or its state was damaged." },
	{ "general protection", "The kernel did something the processor does not allow." },
	{ "watchdog", "The kernel did not respond for too long." },
	{ "spin lock", "A part of the kernel waited too long for another." },
};

/* before the messages of a trap in the kernel */
void
noel_trap(u_int type, uintptr_t pc, uintptr_t va)
{

	if (KERNEL_PANICKED()) {
		cn_quiet = 0;
		return;
	}
	trap_type = type;
	trap_pc = pc;
	trap_va = va;
}

static void
field(const char *label, const char *text)
{
	int n;

	while (*text != '\0') {
		cnvprintf(NV_YELLOW, LABEL, label);
		n = strlen(text);
		if (n > WIDTH)
			for (n = WIDTH; n > WIDTH / 2 && text[n] != ' '; n--)
				;
		cnvprintf(NV_WHITE, "%.*s\n", n, text);
		for (text += n; *text == ' '; text++)
			;
		label = "";
	}
}

struct module {
	uintptr_t	pc;
	const char	*name;
};

static int
in_module(linker_file_t lf, void *arg)
{
	struct module *m = arg;

	if (lf == linker_kernel_file || m->pc < (uintptr_t)lf->address ||
	    m->pc >= (uintptr_t)lf->address + lf->size)
		return (0);
	m->name = lf->filename;
	return (1);
}

/* a line of the backtrace for pc; the first driver seen goes to *drv */
static void
frame(uintptr_t pc, const char *label, const char **drv)
{
	struct module m = { pc, NULL };
	char buf[128], sym[64];
	long off;

	linker_file_foreach(in_module, &m);
	if (linker_ddb_search_symbol_name((caddr_t)pc, sym, sizeof(sym), &off) != 0)
		snprintf(buf, sizeof(buf), "%#jx", (uintmax_t)pc);
	else
		snprintf(buf, sizeof(buf), "%.32s+%#lx", sym, off);
	if (m.name != NULL) {
		snprintf(sym, sizeof(sym), " (%.18s)", m.name);
		strlcat(buf, sym, sizeof(buf));
		if (*drv == NULL && strncmp(m.name, "linuxkpi", 8) != 0)
			*drv = m.name;
	}
	if (label != NULL)
		cnvprintf(NV_YELLOW, LABEL, label);
	if (label != NULL)
		cnvprintf(NV_GREY, "%s\n", buf);
}

/* the first frame that is not the crash's own */
static int
first_frame(struct stack *st)
{
	char sym[32];
	long off;
	int i;

	for (i = 0; i < st->depth; i++) {
		if (linker_ddb_search_symbol_name((caddr_t)st->pcs[i], sym, sizeof(sym),
		    &off) != 0)
			continue;
		if (strcmp(sym, trap_pc != 0 ? "calltrap" : "panic") == 0)
			return (i + 1);
	}
	return (0);
}

void
noel_panic(const char *msg)
{
	static struct stack st;
	static char buf[320];
	struct thread *td = curthread;
	const char *drv = NULL, *say;
	int first, i, n;

	if (debugger_on_panic && kdb_dbbe != NULL)
		return;
	shown = true;
	cn_quiet = 1;

	cnvputs(NV_GREY, "\033[H\033[2J\n  ");
	cnvputs(NV_ALARM, " Noel has stopped ");
	cnvprintf(NV_GREY, "  %s %s\n\n", ostype, osrelease);

	say = "The kernel found an error it cannot go on from.";
	if (trap_pc != 0 && trap_type == T_PAGEFLT)
		say = "The kernel used memory that it must not use, or that is not there.";
	else
		for (i = 0; i < nitems(words); i++)
			if (strstr(msg, words[i].in) != NULL) {
				say = words[i].say;
				break;
			}
	field("What happened", say);
	if (trap_pc != 0 && trap_type == T_PAGEFLT) {
		snprintf(buf, sizeof(buf), "%s at address %#jx", msg, (uintmax_t)trap_va);
		msg = buf;
	}
	field("Message", msg);

	stack_zero(&st);
	stack_save(&st);
	first = first_frame(&st);
	if (trap_pc != 0)
		frame(trap_pc, NULL, &drv);
	for (i = first; i < st.depth; i++)
		frame(st.pcs[i], NULL, &drv);
	if (drv == NULL)
		drv = noel_attaching;
	if (drv != NULL)
		field("Driver", drv);
	if (cold || td == &thread0)
		snprintf(buf, sizeof(buf), "the start of the kernel");
	else if (td->td_proc->p_flag & P_KPROC)
		snprintf(buf, sizeof(buf), "the kernel's own %s", td->td_name);
	else
		snprintf(buf, sizeof(buf), "%s (process %d)%s", td->td_proc->p_comm,
		    td->td_proc->p_pid, td->td_intr_nesting_level > 0 ?
		    ", in an interrupt" : "");
	field("Running", buf);

	n = 0;
	if (trap_pc != 0)
		frame(trap_pc, n++ == 0 ? "Backtrace" : "", &drv);
	for (i = first; i < st.depth && n < FRAMES; i++)
		frame(st.pcs[i], n++ == 0 ? "Backtrace" : "", &drv);
	cnvputs(NV_GREY, "\n");
}

/* -1: a dump begins */
void
noel_panic_dump(int error)
{
	char buf[48];

	if (!shown || !cn_quiet)
		return;
	cnvputs(NV_GREY, "\r\033[K");
	dumped = true;
	switch (error) {
	case -1:
		cnvprintf(NV_YELLOW, LABEL, "Memory dump");
		cnvputs(NV_WHITE, "being saved, please wait");
		return;
	case 0:
		field("Memory dump", "saved, for whoever looks for the cause");
		return;
	case ENXIO:
		field("Memory dump", "not saved: no disk is set up for it");
		return;
	default:
		snprintf(buf, sizeof(buf), "not saved: error %d", error);
		field("Memory dump", buf);
	}
}

/* seconds until the restart; -1: it waits for a key */
void
noel_panic_wait(int s)
{

	if (!shown || !cn_quiet)
		return;
	if (!dumped)
		noel_panic_dump(ENXIO);
	cnvputs(NV_GREY, "\r\033[K");
	cnvprintf(NV_YELLOW, LABEL, "What to do");
	if (s >= 0)
		cnvprintf(NV_WHITE, "Restarts in %d second%s. Any key stops that.", s,
		    s == 1 ? "" : "s");
	else
		cnvputs(NV_WHITE, "Press a key to restart, or switch the computer off.");
}
