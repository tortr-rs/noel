/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The Chamesle project
 */

/* the start screen: a few lines of ours in place of the messages, which go on to the log and to serial lines */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/ctype.h>
#include <sys/pciio.h>
#include <sys/bus.h>
#include <sys/conf.h>
#include <sys/cons.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/msgbuf.h>
#include <sys/mutex.h>
#include <sys/noel.h>
#include <sys/kthread.h>
#include <sys/proc.h>
#include <sys/reboot.h>
#include <sys/sched.h>
#include <sys/sbuf.h>
#include <sys/smp.h>
#include <sys/socket.h>
#include <sys/tty.h>
#include <sys/unistd.h>
#include <sys/vmmeter.h>

#include <vm/vm.h>
#include <vm/vm_param.h>

#include <machine/clock.h>
#include <machine/cpufunc.h>
#include <machine/md_var.h>

#include <geom/geom.h>
#include <geom/geom_int.h>

#include <net/if.h>
#include <net/if_types.h>
#include <net/if_var.h>
#include <net/vnet.h>

#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>
#include <dev/vt/vt.h>

#define	START_WAIT	30	/* s to reach init */
#define	LOGIN_WAIT	60	/* s from there to a login */
#define	LABEL		"   %-12s"

const char *noel_attaching;

static u_int start_seq;
static bool start_armed;	/* a hang shows by itself */
static bool start_ticks;	/* timers run */
static int start_inited;	/* seconds since init began, from 1 */

void
noel_start_cons(void)
{
	int on = 1;

	TUNABLE_INT_FETCH("kern.start_quiet", &on);
	cn_quiet = on && (boothowto & (RB_VERBOSE | RB_SINGLE | RB_ASKNAME |
	    RB_KDB | RB_PAUSE)) == 0;
	if (msgbufp != NULL)
		start_seq = msgbufp->msg_wseq;
}

static void
replay(const char *match)
{
	char buf[64], line[160];
	u_int seq = start_seq;
	int i, len = 0, left = msgbufp->msg_size, n;

	while (left > 0 && (n = msgbuf_peekbytes(msgbufp, buf, sizeof(buf), &seq)) > 0) {
		left -= n;
		for (i = 0; i < n; i++) {
			if (buf[i] != '\n')
				line[len++] = buf[i];
			if (buf[i] != '\n' && len < sizeof(line) - 2)
				continue;
			line[len] = '\0';
			if (match == NULL || strstr(line, match) != NULL)
				cnvprintf(match ? NV_GREY : 0, "%s%s%s", match ? "     " : "",
				    line[0] == '<' && line[1] != '\0' && line[2] == '>' ?
				    line + 3 : line, buf[i] == '\n' || match ? "\n" : "");
			len = 0;
		}
	}
}

/* messages on the screen from here on, the ones so far first */
void
noel_start_show(const char *why)
{

	noel_pic_end();
	if (!atomic_cmpset_int(&cn_quiet, 1, 0))
		return;
	cn_mute = 0;
	cnvputs(NV_GREY, "\r\033[K\n");
	replay(NULL);
	cnvprintf(NV_YELLOW, "\n   %s The messages so far are above.\n\n", why);
}

void
noel_start_failed(const char *dev, int error)
{
	static char seen[256];
	char name[32];

	if (!cn_quiet || KERNEL_PANICKED())
		return;
	/* once each: every module that is loaded makes the bus try again */
	snprintf(name, sizeof(name), " %s ", dev);
	if (strstr(seen, name) != NULL)
		return;
	strlcat(seen, name, sizeof(seen));
	cnvputs(NV_YELLOW, "\r\033[K");
	cnvprintf(NV_YELLOW, LABEL "%s did not start (error %d)\n", "Driver", dev, error);
	replay(dev);
}

/* called with cnputs_mtx held, for what the screen does not get: one line says where the start is */
void
noel_start_text(const char *p, size_t n)
{
	static char line[64];
	static int len;
	char *q;

	for (; n > 0; n--, p++) {
		if (*p != '\n') {
			if (len < sizeof(line) - 1 && *p >= ' ')
				line[len++] = *p;
			continue;
		}
		line[len] = '\0';
		len = 0;
		if (KERNEL_PANICKED() || start_inited)
			continue;
		if (start_armed) {
			if ((q = strstr(line, "waiting for: ")) != NULL)
				strcpy(q + 11, q + 12);
			else if ((q = strchr(line, ':')) == NULL || q == line ||
			    !isdigit(q[-1]) || memchr(line, ' ', q - line) != NULL)
				continue;
			else
				*q = '\0';
		}
		cnvputs(NV_GREY, "\r\033[K");
		cnvprintf(NV_GREY, LABEL "%s", "Starting", line);
	}
}

static void
field(const char *label, const char *text)
{

	if (!cn_quiet)
		return;
	cnvputs(NV_GREY, "\r\033[K");
	cnvprintf(NV_GREY, LABEL, label);
	cnvprintf(NV_WHITE, "%s\n", text);
}

static void
start_banner(void *arg __unused)
{
	static const struct { const char *r, *g, *b, *g2, *r2; } arch[] = {
		{ "    ____________" },
		{ "  /", "  __________", "", "", "  \\" },
		{ " /", "  /", "  ______", "  \\", "  \\" },
		{ "|", "  |", "  /      \\", "  |", "  |" },
		{ "|", "  |", " |        |", " |", "  |" },
		{ "|__", "|_", "|        |", "_|", "__|" },
	};
	char *title;
	int i;

	if (!cn_quiet)
		return;
	title = kern_getenv("loader_menu_title");
	cnvputs(NV_GREY, "\033[H\033[2J\n");
	for (i = 0; i < nitems(arch); i++) {
		cnvputs(NV_RED, "   ");
		cnvputs(NV_RED, arch[i].r);
		if (arch[i].g != NULL) {
			cnvputs(NV_GREEN, arch[i].g);
			cnvputs(NV_BLUE, arch[i].b);
			cnvputs(NV_GREEN, arch[i].g2);
			cnvputs(NV_RED, arch[i].r2);
		}
		if (i == 2)
			cnvprintf(NV_WHITE, "       %s", title ? title : "Chamesle");
		if (i == 3)
			cnvprintf(NV_GREY, "      %s %s", ostype, osrelease);
		cnvputs(NV_GREY, "\n");
	}
	cnvputs(NV_GREY, "\n");
	freeenv(title);
}
SYSINIT(noel_banner, SI_SUB_COPYRIGHT, SI_ORDER_FIRST, start_banner, NULL);

/* a thread and not a callout: no timer ticks while the drivers start */
static void
start_timer(void *arg __unused)
{
	struct tty *tp;
	uint64_t t;
	int n, s;

	for (n = s = 0; cn_quiet || noel_pic; ) {
		if (start_ticks)
			pause("start", hz / 12);
		else
			/* shortcut: without a TSC a hang in a driver shows only its name */
			for (t = rdtsc(); !start_ticks &&
			    (tsc_freq == 0 || rdtsc() - t < tsc_freq / 12);)
				kern_yield(PRI_UNCHANGED);
		if (noel_pic)
			noel_pic_tick();
		if (++n < 12)
			continue;
		n = 0;
		s++;
		if (start_inited) {
			/* a session on the first screen: the login is there */
			tp = vt_consdev.vd_windows[0]->vw_terminal->tm_tty;
			if (tp != NULL && tp->t_session != NULL)
				cn_quiet = 0;
			if (++start_inited > LOGIN_WAIT)
				noel_start_show("There is no login yet.");
		} else if (s >= START_WAIT)
			noel_start_show("The start takes longer than it should.");
	}
	kthread_exit();
}

static void
start_ticking(void *arg __unused)
{

	start_ticks = true;
}
SYSINIT(noel_ticking, SI_SUB_CLOCKS, SI_ORDER_ANY, start_ticking, NULL);

static void
start_watch(void *arg __unused)
{
	char buf[80], cpu[64];
	const char *p;
	quad_t mb;
	struct thread *td;
	int n;

	if (!cn_quiet)
		return;
	for (p = cpu_model, n = 0; *p != '\0' && n < sizeof(cpu) - 1; p++) {
		if (strncasecmp(p, "(R)", 3) == 0)
			p += 2;
		else if (strncasecmp(p, "(TM)", 4) == 0)
			p += 3;
		else if (strncmp(p, " @ ", 3) == 0)
			break;
		else if (*p != ' ' || (n > 0 && cpu[n - 1] != ' '))
			cpu[n++] = *p;
	}
	cpu[n] = '\0';
	if (n > 4 && strcmp(cpu + n - 4, " CPU") == 0)
		cpu[n - 4] = '\0';
	n = snprintf(buf, sizeof(buf), "%.40s, %d core%s", cpu, mp_ncores,
	    mp_ncores == 1 ? "" : "s");
	if (mp_ncpus > mp_ncores)
		snprintf(buf + n, sizeof(buf) - n, ", %d threads", mp_ncpus);
	field("Processor", buf);
	mb = ptoa((quad_t)physmem) >> 20;
	if (mb < 4096)
		snprintf(buf, sizeof(buf), "%jd MB", (intmax_t)mb);
	else
		snprintf(buf, sizeof(buf), "%jd GB", (intmax_t)(mb + 1023) >> 10);
	field("Memory", buf);

	if (kthread_add(start_timer, NULL, NULL, &td, RFSTOPPED, 0, "start") != 0) {
		noel_start_show("No thread to watch the start.");
		return;
	}
	/* on any processor: the thread that starts the drivers moves too */
	thread_lock(td);
	sched_prio(td, PUSER);
	sched_add(td, SRQ_BORING);
	start_armed = true;
}
SYSINIT(noel_watch, SI_SUB_CONFIGURE, SI_ORDER_FIRST, start_watch, NULL);

static int
net_name(if_t ifp, void *arg)
{

	if (if_gettype(ifp) == IFT_ETHER)
		sbuf_printf(arg, "%s%s", sbuf_len(arg) ? ", " : "", if_name(ifp));
	return (0);
}

static void
start_devices(void *arg __unused)
{
	char buf[70];
	const char *v;
	struct epoch_tracker et;
	struct pci_devinfo *d;
	struct sbuf sb;
	int wifi = 0;

	if (!cn_quiet)
		return;
	sbuf_new(&sb, buf, sizeof(buf), SBUF_FIXEDLEN);
	bus_topo_lock();
	STAILQ_FOREACH(d, &pci_devq, pci_links) {
		if (d->cfg.baseclass == PCIC_NETWORK && d->cfg.subclass == PCIS_NETWORK_OTHER)
			wifi++;
		if (d->cfg.baseclass != PCIC_DISPLAY)
			continue;
		v = d->cfg.vendor == 0x8086 ? "Intel" : d->cfg.vendor == 0x1002 ? "AMD" :
		    d->cfg.vendor == 0x10de ? "NVIDIA" : NULL;
		if (v != NULL)
			sbuf_printf(&sb, "%s%s", sbuf_len(&sb) ? " and " : "", v);
	}
	bus_topo_unlock();
	if (vt_consdev.vd_flags & VDF_TEXTMODE)
		sbuf_printf(&sb, "%stext screen", sbuf_len(&sb) ? ", " : "");
	else
		sbuf_printf(&sb, "%s%u x %u", sbuf_len(&sb) ? ", " : "",
		    vt_consdev.vd_width, vt_consdev.vd_height);
	sbuf_finish(&sb);
	field("Graphics", buf);

	sbuf_new(&sb, buf, sizeof(buf), SBUF_FIXEDLEN);
	CURVNET_SET(vnet0);
	NET_EPOCH_ENTER(et);
	if_foreach(net_name, &sb);
	NET_EPOCH_EXIT(et);
	CURVNET_RESTORE();
	if (wifi)
		sbuf_printf(&sb, "%sWi-Fi", sbuf_len(&sb) ? ", " : "");
	if (sbuf_len(&sb) == 0)
		sbuf_cat(&sb, "no card found yet");
	sbuf_finish(&sb);
	field("Network", buf);
}
SYSINIT(noel_devices, SI_SUB_INT_CONFIG_HOOKS, SI_ORDER_ANY, start_devices, NULL);

void
noel_start_root(void)
{
	char buf[66];
	struct g_class *mp;
	struct g_geom *gp;
	struct g_provider *pp;
	struct sbuf sb;
	uintmax_t mb;

	if (!cn_quiet)
		return;
	sbuf_new(&sb, buf, sizeof(buf), SBUF_FIXEDLEN);
	g_topology_lock();
	LIST_FOREACH(mp, &g_classes, class) {
		if (strcmp(mp->name, "DISK") != 0)
			continue;
		LIST_FOREACH(gp, &mp->geom, geom) {
			pp = LIST_FIRST(&gp->provider);
			if (pp == NULL || pp->mediasize <= 0)
				continue;
			mb = pp->mediasize / 1000000;
			sbuf_printf(&sb, "%s%s %ju %s", sbuf_len(&sb) ? ", " : "", pp->name,
			    mb < 10000 ? mb : (mb + 500) / 1000, mb < 10000 ? "MB" : "GB");
		}
	}
	g_topology_unlock();
	if (sbuf_len(&sb) == 0)
		sbuf_cat(&sb, "none");
	sbuf_finish(&sb);
	field("Disks", buf);
	field("Starting", "the system");
}

/* init runs. the messages stay off the screen until the login is on it */
void
noel_start_done(void)
{

	if (!cn_quiet)
		return;
	cnvputs(NV_GREY, "\n");
	start_inited = 1;
}
