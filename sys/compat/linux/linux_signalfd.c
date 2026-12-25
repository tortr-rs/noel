/*
 * signalfd(2): a file that hands out the reader's blocked signals.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/event.h>
#include <sys/fcntl.h>
#include <sys/file.h>
#include <sys/filedesc.h>
#include <sys/filio.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/mutex.h>
#include <sys/poll.h>
#include <sys/proc.h>
#include <sys/queue.h>
#include <sys/selinfo.h>
#include <sys/signalvar.h>
#include <sys/stat.h>
#include <sys/syscallsubr.h>
#include <sys/uio.h>
#include <sys/user.h>

#include <compat/linux/linux.h>
#include <compat/linux/linux_signalfd.h>

struct l_signalfd_siginfo {
	uint32_t ssi_signo;
	int32_t	ssi_errno;
	int32_t	ssi_code;
	uint32_t ssi_pid;
	uint32_t ssi_uid;
	int32_t	ssi_fd;
	uint32_t ssi_tid;
	uint32_t ssi_band;
	uint32_t ssi_overrun;
	uint32_t ssi_trapno;
	int32_t	ssi_status;
	int32_t	ssi_int;
	uint64_t ssi_ptr;
	uint64_t ssi_utime;
	uint64_t ssi_stime;
	uint64_t ssi_addr;
	uint8_t	ssi_pad[48];
};
CTASSERT(sizeof(struct l_signalfd_siginfo) == 128);

struct sigfd {
	LIST_ENTRY(sigfd) sf_link;
	struct mtx sf_mtx;
	struct selinfo sf_sel;
	sigset_t sf_mask;
};

/* a knote belongs to a kqueue, whose process is the one that reads */
struct sigfd_kn {
	struct sigfd *sk_sf;
	struct proc *sk_p;
};

static LIST_HEAD(, sigfd) sigfds = LIST_HEAD_INITIALIZER(sigfds);
static struct mtx sigfds_mtx;
MTX_SYSINIT(sigfds, &sigfds_mtx, "signalfds", MTX_DEF);
static MALLOC_DEFINE(M_SIGFD, "signalfd", "Linux signalfd");

/* tdsendsignal() has queued sig for p, which is locked */
static void
sigfd_queued(struct proc *p, int sig)
{
	struct sigfd *sf;

	mtx_lock(&sigfds_mtx);
	LIST_FOREACH(sf, &sigfds, sf_link) {
		mtx_lock(&sf->sf_mtx);
		if (SIGISMEMBER(sf->sf_mask, sig)) {
			KNOTE_LOCKED(&sf->sf_sel.si_note, 0);
			selwakeup(&sf->sf_sel);
		}
		mtx_unlock(&sf->sf_mtx);
	}
	mtx_unlock(&sigfds_mtx);
}

/* a signal that comes while this looks wakes whoever waits again */
static bool
sigfd_pending(struct sigfd *sf, struct proc *p)
{
	sigset_t set = p->p_siglist;

	if (curproc == p)
		SIGSETOR(set, curthread->td_siglist);
	SIGSETAND(set, sf->sf_mask);
	return (SIGNOTEMPTY(set));
}

static int
sigfd_read(struct file *fp, struct uio *uio, struct ucred *cred, int flags,
    struct thread *td)
{
	struct sigfd *sf = fp->f_data;
	struct l_signalfd_siginfo o;
	struct timespec zero = { 0, 0 };
	siginfo_t *si;
	ksiginfo_t ksi;
	sigset_t set;
	int error, got;

	if (uio->uio_resid < sizeof(o))
		return (EINVAL);
	mtx_lock(&sf->sf_mtx);
	set = sf->sf_mask;
	mtx_unlock(&sf->sf_mtx);
	for (got = 0, error = 0; uio->uio_resid >= sizeof(o); got++) {
		error = kern_sigtimedwait(td, set, &ksi, got != 0 ||
		    (fp->f_flag & FNONBLOCK) != 0 ? &zero : NULL);
		if (error != 0)
			break;
		si = &ksi.ksi_info;
		bzero(&o, sizeof(o));
		o.ssi_signo = bsd_to_linux_signal(si->si_signo);
		o.ssi_errno = si->si_errno;
		o.ssi_pid = si->si_pid;
		o.ssi_uid = si->si_uid;
		o.ssi_int = si->si_value.sival_int;
		o.ssi_ptr = (uintptr_t)si->si_value.sival_ptr;
		o.ssi_addr = (uintptr_t)si->si_addr;
		switch (si->si_code) {
		case SI_QUEUE:
			o.ssi_code = -1;
			break;
		case SI_TIMER:
			o.ssi_code = -2;
			o.ssi_overrun = si->si_overrun;
			break;
		case SI_LWP:
			o.ssi_code = -6;
			break;
		case SI_USER: case SI_NOINFO:
			break;
		default:
			o.ssi_code = si->si_code;
		}
		if (si->si_signo == SIGCHLD)
			o.ssi_status = si->si_code == CLD_EXITED ?
			    si->si_status : bsd_to_linux_signal(si->si_status);
		if ((error = uiomove(&o, sizeof(o), uio)) != 0)
			return (error);
	}
	return (got != 0 ? 0 : error);
}

static int
sigfd_ioctl(struct file *fp, u_long cmd, void *data, struct ucred *cred,
    struct thread *td)
{
	return (cmd == FIONBIO || cmd == FIOASYNC ? 0 : ENOTTY);
}

static int
sigfd_poll(struct file *fp, int events, struct ucred *cred, struct thread *td)
{
	struct sigfd *sf = fp->f_data;
	int revents = 0;

	mtx_lock(&sf->sf_mtx);
	if (sigfd_pending(sf, td->td_proc))
		revents = events & (POLLIN | POLLRDNORM);
	else
		selrecord(td, &sf->sf_sel);
	mtx_unlock(&sf->sf_mtx);
	return (revents);
}

static void
sigfd_kdetach(struct knote *kn)
{
	struct sigfd_kn *sk = kn->kn_hook;

	knlist_remove(&sk->sk_sf->sf_sel.si_note, kn, 0);
	free(sk, M_SIGFD);
}

static int
sigfd_kevent(struct knote *kn, long hint)
{
	struct sigfd_kn *sk = kn->kn_hook;

	if (!sigfd_pending(sk->sk_sf, sk->sk_p))
		return (0);
	kn->kn_data = sizeof(struct l_signalfd_siginfo);
	return (1);
}

static const struct filterops sigfd_filtops = {
	.f_isfd = 1,
	.f_detach = sigfd_kdetach,
	.f_event = sigfd_kevent,
	.f_copy = knote_triv_copy,
};

static int
sigfd_kqfilter(struct file *fp, struct knote *kn)
{
	struct sigfd *sf = fp->f_data;
	struct sigfd_kn *sk;

	if (kn->kn_filter != EVFILT_READ)
		return (EINVAL);
	sk = malloc(sizeof(*sk), M_SIGFD, M_WAITOK);
	sk->sk_sf = sf;
	sk->sk_p = curproc;
	kn->kn_fop = &sigfd_filtops;
	kn->kn_hook = sk;
	knlist_add(&sf->sf_sel.si_note, kn, 0);
	return (0);
}

static int
sigfd_stat(struct file *fp, struct stat *sb, struct ucred *cred)
{
	bzero(sb, sizeof(*sb));
	sb->st_mode = S_IRUSR | S_IWUSR;
	return (0);
}

static int
sigfd_close(struct file *fp, struct thread *td)
{
	struct sigfd *sf = fp->f_data;

	mtx_lock(&sigfds_mtx);
	LIST_REMOVE(sf, sf_link);
	if (LIST_EMPTY(&sigfds))
		signal_queued_hook = NULL;
	mtx_unlock(&sigfds_mtx);
	seldrain(&sf->sf_sel);
	knlist_destroy(&sf->sf_sel.si_note);
	mtx_destroy(&sf->sf_mtx);
	free(sf, M_SIGFD);
	return (0);
}

static int
sigfd_fill_kinfo(struct file *fp, struct kinfo_file *kif, struct filedesc *fdp)
{
	kif->kf_type = KF_TYPE_UNKNOWN;
	return (0);
}

static const struct fileops sigfdops = {
	.fo_read = sigfd_read,
	.fo_write = invfo_rdwr,
	.fo_truncate = invfo_truncate,
	.fo_ioctl = sigfd_ioctl,
	.fo_poll = sigfd_poll,
	.fo_kqfilter = sigfd_kqfilter,
	.fo_stat = sigfd_stat,
	.fo_close = sigfd_close,
	.fo_chmod = invfo_chmod,
	.fo_chown = invfo_chown,
	.fo_sendfile = invfo_sendfile,
	.fo_fill_kinfo = sigfd_fill_kinfo,
	.fo_cmp = file_kcmp_generic,
	.fo_flags = DFLAG_PASSABLE,
};

int
linux_signalfd_common(struct thread *td, int fd, const sigset_t *set, int flags)
{
	struct sigfd *sf;
	struct file *fp;
	int error;

	if (fd != -1) {		/* another mask for one that is there */
		if ((error = fget(td, fd, &cap_no_rights, &fp)) != 0)
			return (error);
		if (fp->f_ops != &sigfdops) {
			fdrop(fp, td);
			return (EINVAL);
		}
		sf = fp->f_data;
		mtx_lock(&sf->sf_mtx);
		sf->sf_mask = *set;
		KNOTE_LOCKED(&sf->sf_sel.si_note, 0);
		selwakeup(&sf->sf_sel);
		mtx_unlock(&sf->sf_mtx);
		fdrop(fp, td);
		td->td_retval[0] = fd;
		return (0);
	}
	if ((error = falloc(td, &fp, &fd, flags & O_CLOEXEC)) != 0)
		return (error);
	sf = malloc(sizeof(*sf), M_SIGFD, M_WAITOK | M_ZERO);
	mtx_init(&sf->sf_mtx, "signalfd", NULL, MTX_DEF);
	knlist_init_mtx(&sf->sf_sel.si_note, &sf->sf_mtx);
	sf->sf_mask = *set;
	finit(fp, FREAD | (flags & O_NONBLOCK ? FNONBLOCK : 0), DTYPE_NONE, sf,
	    &sigfdops);
	mtx_lock(&sigfds_mtx);
	LIST_INSERT_HEAD(&sigfds, sf, sf_link);
	signal_queued_hook = sigfd_queued;
	mtx_unlock(&sigfds_mtx);
	fdrop(fp, td);
	td->td_retval[0] = fd;
	return (0);
}
