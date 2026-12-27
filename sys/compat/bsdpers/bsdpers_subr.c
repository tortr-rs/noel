/*
 * code the OpenBSD and NetBSD personalities share.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/capsicum.h>
#include <sys/dirent.h>
#include <sys/fcntl.h>
#include <sys/file.h>
#include <sys/filedesc.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/mbuf.h>
#include <sys/mutex.h>
#include <sys/namei.h>
#include <sys/proc.h>
#include <sys/ptrace.h>
#include <sys/racct.h>
#include <sys/reboot.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/time.h>
#include <sys/sched.h>
#include <sys/socket.h>
#include <sys/socketvar.h>
#include <sys/syscallsubr.h>
#include <sys/sysctl.h>
#include <sys/sysent.h>
#include <sys/sysproto.h>
#include <sys/_termios.h>
#include <sys/ttycom.h>
#include <sys/umtx.h>
#include <sys/umtxvar.h>
#include <sys/vnode.h>

#include <vm/vm.h>
#include <vm/pmap.h>
#include <vm/vm_map.h>
#include <vm/vm_param.h>

#include <netinet/in.h>

#include <machine/cpu.h>
#ifdef __amd64__
#include <machine/fpu.h>
#else
#include <machine/npx.h>
#endif
#include <machine/md_var.h>
#include <machine/pcb.h>
#include <machine/psl.h>
#include <machine/segments.h>

#include <compat/bsdpers/bsdpers.h>

MALLOC_DEFINE(M_BSDPERS, "bsdpers", "OpenBSD and NetBSD personalities");

int
bsdp_flags(const struct bsdp_flag *t, int f)
{
	const struct bsdp_flag *e;
	int o = f;

	for (e = t; e->from != 0; e++)
		o &= ~e->from;
	for (e = t; e->from != 0; e++)
		if ((f & e->from) == e->from)
			o |= e->to;
	return (o);
}

int
bsdp_unflags(const struct bsdp_flag *t, int f)
{
	const struct bsdp_flag *e;
	int o = f;

	for (e = t; e->from != 0; e++)
		o &= ~e->to;
	for (e = t; e->from != 0; e++)
		if (e->to != 0 && (f & e->to) == e->to)
			o |= e->from;
	return (o);
}

SYSCTL_NODE(_compat, OID_AUTO, bsdpers, CTLFLAG_RW | CTLFLAG_MPSAFE, 0,
    "OpenBSD and NetBSD personalities");
int bsdp_debug;
SYSCTL_INT(_compat_bsdpers, OID_AUTO, debug, CTLFLAG_RWTUN, &bsdp_debug, 0,
    "name each call that is not there");

void
bsdp_retval(struct thread *td, int error)
{
	if (bsdp_debug > 1)
		printf("%s[%d]: sys %d = %#lx err %d\n", td->td_proc->p_comm,
		    td->td_proc->p_pid, td->td_sa.code, (long)td->td_retval[0],
		    error);
	cpu_set_syscall_retval(td, error);
#ifdef __amd64__
	/* they keep %r8-%r10 across a syscall; the fast return zeroes them */
	if (error != EJUSTRETURN) {
		td->td_frame->tf_r10 = td->td_frame->tf_rcx;
		set_pcb_flags(td->td_pcb, PCB_FULL_IRET);
	}
#endif
}

void
bsdp_fork_retval(struct thread *td)
{
	x86_set_fork_retval(td);
#ifdef __amd64__
	td->td_frame->tf_r10 = td->td_frame->tf_rcx;
#endif
}

int
bsdp_enosys(struct thread *td, void *a)
{
	if (bsdp_debug)
		printf("%s[%d]: %s syscall %d not there\n", td->td_proc->p_comm,
		    td->td_proc->p_pid, td->td_proc->p_sysent->sv_name,
		    td->td_sa.code);
	return (ENOSYS);
}

int
bsdp_yes(struct thread *td, void *a)
{
	td->td_retval[0] = 0;
	return (0);
}

void
bsdp_fill(struct sysent *t, int n)
{
	int i;

	for (i = 0; i < n; i++)
		if (t[i].sy_call == NULL) {
			t[i].sy_call = (sy_call_t *)bsdp_enosys;
			t[i].sy_auevent = AUE_NULL;
			t[i].sy_thrcnt = SY_THR_STATIC;
		}
}

/* fxsave image, 512 bytes, at uaddr */
int
bsdp_fpu_save(struct thread *td, void *uaddr)
{
#ifdef __amd64__
	fpugetregs(td);
#else
	npxgetregs(td);
#endif
	return (copyout(get_pcb_user_save_td(td), uaddr, 512));
}

void
bsdp_fpu_drop(struct thread *td)
{
#ifdef __amd64__
	fpstate_drop(td);
#endif
}

int
bsdp_fpu_restore(struct thread *td, const void *uaddr)
{
#ifdef __amd64__
	struct savefpu *sv;
#else
	union savefpu *sv;
#endif
	int error;

	sv = fpu_save_area_alloc();
	bzero(sv, sizeof(*sv));
	if ((error = copyin(uaddr, sv, 512)) == 0) {
#ifdef __amd64__
		sv->sv_env.en_mxcsr &= cpu_mxcsr_mask;
		error = fpusetregs(td, sv, NULL, 0);
#else
		if (cpu_fxsr)
			sv->sv_xmm.sv_env.en_mxcsr &= cpu_mxcsr_mask;
		error = npxsetregs(td, sv, NULL, 0);
#endif
	}
	fpu_save_area_free(sv);
	return (error);
}

int
bsdp_regs_ok(struct thread *td, register_t rflags, register_t cs)
{
	if (!EFL_SECURE(rflags, BSDP_FLAGS(td->td_frame)))
		return (EINVAL);
	if (!CS_SECURE(cs))
		return (EINVAL);
	return (0);
}

/* a new thread of td's process, returning to td's pc with rax 0 */
int
bsdp_thread_new(struct thread *td, void *tls, register_t stack,
    struct thread **newtdp)
{
	struct thread *newtd;
	struct proc *p = td->td_proc;
	int error;

#ifdef RACCT
	if (racct_enable) {
		PROC_LOCK(p);
		error = racct_add(p, RACCT_NTHR, 1);
		PROC_UNLOCK(p);
		if (error != 0)
			return (EPROCLIM);
	}
#endif
	if ((error = kern_thr_alloc(p, 0, &newtd)) != 0) {
#ifdef RACCT
		if (racct_enable) {
			PROC_LOCK(p);
			racct_sub(p, RACCT_NTHR, 1);
			PROC_UNLOCK(p);
		}
#endif
		return (error);
	}
	bzero(&newtd->td_startzero,
	    __rangeof(struct thread, td_startzero, td_endzero));
	bcopy(&td->td_startcopy, &newtd->td_startcopy,
	    __rangeof(struct thread, td_startcopy, td_endcopy));
	newtd->td_proc = p;
	thread_cow_get(newtd, td);
	cpu_copy_thread(newtd, td);
	if (tls != NULL)
		cpu_set_user_tls(newtd, tls, 0);
	if (stack != 0)
		BSDP_SP(newtd->td_frame) = stack;
#ifdef __amd64__
	newtd->td_frame->tf_r10 = newtd->td_frame->tf_rcx;
#endif
	BSDP_AX(newtd->td_frame) = 0;
	BSDP_DX(newtd->td_frame) = 0;
	BSDP_FLAGS(newtd->td_frame) &= ~PSL_C;
	*newtdp = newtd;
	return (0);
}

void
bsdp_thread_run(struct thread *td, struct thread *newtd)
{
	struct proc *p = td->td_proc;

	PROC_LOCK(p);
	p->p_flag |= P_HADTHREADS;
	thread_link(newtd, p);
	bcopy(p->p_comm, newtd->td_name, sizeof(newtd->td_name));
	thread_lock(td);
	sched_fork_thread(td, newtd);
	thread_unlock(td);
	if (P_SHOULDSTOP(p))
		ast_sched(newtd, TDA_SUSPEND);
	if (p->p_ptevents & PTRACE_LWP)
		newtd->td_dbgflags |= TDB_BORN;
	PROC_UNLOCK(p);
	tidhash_add(newtd);
	thread_lock(newtd);
	TD_SET_CAN_RUN(newtd);
	sched_add(newtd, SRQ_BORING);
}

int
bsdp_umtx_wait(struct thread *td, void *addr, u_int val,
    const struct timespec *ts, bool priv)
{
	struct umtx_abs_timeout timo;
	struct umtx_q *uq = td->td_umtxq;
	int32_t uval;
	int error;

	error = umtx_key_get(addr, TYPE_SIMPLE_WAIT,
	    priv ? THREAD_SHARE : AUTO_SHARE, &uq->uq_key);
	if (error != 0)
		return (error);
	if (ts != NULL)
		umtx_abs_timeout_init(&timo, CLOCK_MONOTONIC, 0, ts);
	umtxq_lock(&uq->uq_key);
	umtxq_busy(&uq->uq_key);
	uq->uq_bitset = ~0u;
	umtxq_insert(uq);
	umtxq_unlock(&uq->uq_key);
	if (fueword32(addr, &uval) != 0)
		error = EFAULT;
	else if ((u_int)uval != val)
		error = EAGAIN;
	umtxq_lock(&uq->uq_key);
	umtxq_unbusy(&uq->uq_key);
	if (error == 0) {
		error = umtxq_sleep(uq, "bsdfutx", ts != NULL ? &timo : NULL);
		if ((uq->uq_flags & UQF_UMTXQ) == 0)
			error = 0;
		else
			umtxq_remove(uq);
	} else if ((uq->uq_flags & UQF_UMTXQ) != 0)
		umtxq_remove(uq);
	umtxq_unlock(&uq->uq_key);
	umtx_key_release(&uq->uq_key);
	if (error == ERESTART)
		error = EINTR;
	return (error);
}

int
bsdp_umtx_wake(struct thread *td, void *addr, int n, bool priv)
{
	return (kern_umtx_wake(td, addr, n, priv));
}

/* af6: the caller's AF_INET6, 24 on OpenBSD and NetBSD, 28 here */
int
bsdp_sa_in(struct sockaddr **sap, const void *uaddr, socklen_t len, int af6)
{
	int error;

	if ((error = getsockaddr(sap, uaddr, len)) != 0)
		return (error);
	if ((*sap)->sa_family == af6)
		(*sap)->sa_family = AF_INET6;
	return (0);
}

void
bsdp_sa_out(void *uaddr, int af6)
{
	if (uaddr != NULL && fubyte((char *)uaddr + 1) == AF_INET6)
		(void)subyte((char *)uaddr + 1, af6);
}

int
bsdp_isatty(struct thread *td, int fd)
{
	struct file *fp;
	struct termios tio;
	int error, t;

	if ((error = fget(td, fd, &cap_ioctl_rights, &fp)) != 0)
		return (error);
	t = fo_ioctl(fp, TIOCGETA, &tio, td->td_ucred, td) == 0;
	fdrop(fp, td);
	td->td_retval[0] = t;
	return (0);
}

int
bsdp_getpath(struct thread *td, int fd, char *ubuf, size_t len)
{
	struct file *fp;
	char *path, *freepath;
	int error;

	if ((error = fget(td, fd, &cap_fstat_rights, &fp)) != 0)
		return (error);
	if (fp->f_type != DTYPE_VNODE) {
		fdrop(fp, td);
		return (EBADF);
	}
	error = vn_fullpath(fp->f_vnode, &path, &freepath);
	fdrop(fp, td);
	if (error != 0)
		return (error);
	if (strlen(path) + 1 > len)
		error = ERANGE;
	else
		error = copyout(path, ubuf, strlen(path) + 1);
	free(freepath, M_TEMP);
	return (error);
}

/* read native dirents, conv rewrites each into the caller's format */
int
bsdp_dents(struct thread *td, int fd, char *ubuf, size_t len,
    int (*conv)(char *, size_t, const struct dirent *))
{
	struct dirent *d;
	char *kbuf, *out, *p;
	off_t base;
	ssize_t resid;
	size_t n, left;
	int error, w;

	len = MIN(len, 65536);
	kbuf = malloc(len, M_TEMP, M_WAITOK);
	out = malloc(len, M_TEMP, M_WAITOK | M_ZERO);
	error = kern_getdirentries(td, fd, kbuf, len, &base, &resid,
	    UIO_SYSSPACE);
	if (error != 0)
		goto done;
	n = len - resid;
	left = len;
	w = 0;
	for (p = kbuf; p < kbuf + n; p += d->d_reclen) {
		d = (struct dirent *)p;
		if (d->d_reclen == 0)
			break;
		if (d->d_fileno == 0)
			continue;
		if ((error = conv(out + w, left, d)) < 0) {
			error = 0;
			break;
		}
		w += error;
		left -= error;
		error = 0;
	}
	if (w == 0 && n != 0) {
		error = EINVAL;
		goto done;
	}
	error = copyout(out, ubuf, w);
	td->td_retval[0] = w;
done:
	free(kbuf, M_TEMP);
	free(out, M_TEMP);
	return (error);
}

/* control data for sendmsg, as the kernel's static sockargs does it */
int
bsdp_control(struct mbuf **mp, const void *buf, socklen_t len)
{
	struct mbuf *m;
	int error;

	if (len > MCLBYTES)
		return (EMSGSIZE);
	m = m_get2(len, M_WAITOK, MT_CONTROL, 0);
	m->m_len = len;
	if ((error = copyin(buf, mtod(m, void *), len)) != 0) {
		m_free(m);
		return (error);
	}
	*mp = m;
	return (0);
}

/* a read+exec page of the new image holding code, for a signal trampoline */
int
bsdp_map_code(struct proc *p, const void *code, size_t len, vm_offset_t *addrp)
{
	vm_map_t map = &p->p_vmspace->vm_map;
	vm_offset_t addr;
	int error;

	addr = vm_map_min(map);
	if (vm_map_find(map, NULL, 0, &addr, PAGE_SIZE, vm_map_max(map),
	    VMFS_ANY_SPACE, VM_PROT_READ | VM_PROT_WRITE,
	    VM_PROT_READ | VM_PROT_WRITE | VM_PROT_EXECUTE, 0) != KERN_SUCCESS)
		return (ENOMEM);
	if ((error = copyout(code, (void *)addr, len)) != 0)
		return (error);
	if (vm_map_protect(map, addr, addr + PAGE_SIZE,
	    VM_PROT_READ | VM_PROT_EXECUTE, 0, VM_MAP_PROTECT_SET_PROT) !=
	    KERN_SUCCESS)
		return (EFAULT);
	*addrp = addr;
	return (0);
}

/*
 * pathconf with the caller's _PC_ numbers: map[name] is ours, or
 * BSDP_PC_ONE for a question whose answer is always 1 here.
 */
int
bsdp_pathconf(struct thread *td, const short *map, int nmap, const char *path,
    int fd, int name, int nofollow)
{
	long v;
	int error, n;

	if (name < 1 || name >= nmap || map[name] == 0)
		return (EINVAL);
	n = map[name];
	if (n == BSDP_PC_ONE) {
		td->td_retval[0] = 1;
		return (0);
	}
	if (path != NULL)
		error = kern_pathconf(td, path, UIO_USERSPACE, n,
		    nofollow ? NOFOLLOW : FOLLOW, &v);
	else
		error = kern_fpathconf(td, fd, n, &v);
	if (error == 0)
		td->td_retval[0] = v;
	return (error);
}

/* not there, and the caller copes: no debug noise */
int
bsdp_quiet(struct thread *td, void *a)
{
	return (ENOSYS);
}

/* lookups of absolute paths try root first, as /compat/linux does */
int
bsdp_altroot(struct thread *td, const char *root)
{
	struct nameidata nd;

	pwd_altroot_clear(td);
	NDINIT(&nd, LOOKUP, FOLLOW, UIO_SYSSPACE, root);
	if (namei(&nd) != 0)
		return (0);
	NDFREE_PNBUF(&nd);
	(void)pwd_altroot(td, nd.ni_vp);
	vrele(nd.ni_vp);
	return (0);
}

char bsdp_obsd_root[MAXPATHLEN] = "/compat/openbsd";
SYSCTL_STRING(_compat_bsdpers, OID_AUTO, openbsd_root, CTLFLAG_RWTUN,
    bsdp_obsd_root, sizeof(bsdp_obsd_root), "OpenBSD programs' root");
char bsdp_nbsd_root[MAXPATHLEN] = "/compat/netbsd";
SYSCTL_STRING(_compat_bsdpers, OID_AUTO, netbsd_root, CTLFLAG_RWTUN,
    bsdp_nbsd_root, sizeof(bsdp_nbsd_root), "NetBSD programs' root");
char bsdp_dfly_root[MAXPATHLEN] = "/compat/dragonfly";
SYSCTL_STRING(_compat_bsdpers, OID_AUTO, dragonfly_root, CTLFLAG_RWTUN,
    bsdp_dfly_root, sizeof(bsdp_dfly_root), "DragonFly programs' root");

/*
 * time as OpenBSD and NetBSD have it: a 64-bit time_t on every arch.
 * the same bytes as ours on amd64; on i386 ours is 32-bit.
 */
int
bsdp_ts_in(const void *u, struct timespec *ts)
{
	struct bsdp_ts o;
	int error;

	if ((error = copyin(u, &o, sizeof(o))) != 0)
		return (error);
	ts->tv_sec = o.tv_sec;
	ts->tv_nsec = o.tv_nsec;
	return (0);
}

void
bsdp_ts_conv(struct bsdp_ts *o, const struct timespec *ts)
{
	o->tv_sec = ts->tv_sec;
	o->tv_nsec = ts->tv_nsec;
}

int
bsdp_ts_out(const struct timespec *ts, void *u)
{
	struct bsdp_ts o;

	bzero(&o, sizeof(o));
	bsdp_ts_conv(&o, ts);
	return (copyout(&o, u, sizeof(o)));
}

/* tv_usec is an int on NetBSD: the upper half may be padding */
int
bsdp_tv_in(const void *u, struct timeval *tv)
{
	struct bsdp_tv o;
	int error;

	if ((error = copyin(u, &o, sizeof(o))) != 0)
		return (error);
	tv->tv_sec = o.tv_sec;
	tv->tv_usec = (int)o.tv_usec;
	return (0);
}

static void
bsdp_tv_conv(struct bsdp_tv *o, const struct timeval *tv)
{
	o->tv_sec = tv->tv_sec;
	o->tv_usec = tv->tv_usec;
}

int
bsdp_tv_out(const struct timeval *tv, void *u)
{
	struct bsdp_tv o;

	bzero(&o, sizeof(o));
	bsdp_tv_conv(&o, tv);
	return (copyout(&o, u, sizeof(o)));
}

int
bsdp_ru_out(const struct rusage *ru, void *u)
{
	struct bsdp_rusage o;

	bzero(&o, sizeof(o));
	bsdp_tv_conv(&o.ru_utime, &ru->ru_utime);
	bsdp_tv_conv(&o.ru_stime, &ru->ru_stime);
	memcpy(o.ru_rest, &ru->ru_maxrss, sizeof(o.ru_rest));
	return (copyout(&o, u, sizeof(o)));
}

struct bsdp_tod_args { void *tp; void *tzp; };

int
bsdp_gettimeofday(struct thread *td, struct bsdp_tod_args *a)
{
	struct timeval tv;
	struct timezone tz = { 0 };
	int error = 0;

	if (a->tp != NULL) {
		microtime(&tv);
		error = bsdp_tv_out(&tv, a->tp);
	}
	if (error == 0 && a->tzp != NULL)
		error = copyout(&tz, a->tzp, sizeof(tz));
	return (error);
}

int
bsdp_settimeofday(struct thread *td, struct bsdp_tod_args *a)
{
	struct timeval tv;
	int error;

	if (a->tp == NULL)
		return (0);
	if ((error = bsdp_tv_in(a->tp, &tv)) != 0)
		return (error);
	return (kern_settimeofday(td, &tv, NULL));
}

struct bsdp_adjtime_args { void *delta; void *olddelta; };

int
bsdp_adjtime(struct thread *td, struct bsdp_adjtime_args *a)
{
	struct timeval d, od;
	int error;

	if (a->delta != NULL && (error = bsdp_tv_in(a->delta, &d)) != 0)
		return (error);
	error = kern_adjtime(td, a->delta != NULL ? &d : NULL, &od);
	if (error == 0 && a->olddelta != NULL)
		error = bsdp_tv_out(&od, a->olddelta);
	return (error);
}

struct bsdp_getitimer_args { long which; struct bsdp_itv *itv; };
struct bsdp_setitimer_args { long which; struct bsdp_itv *itv; struct bsdp_itv *oitv; };

static int
bsdp_itv_out(const struct itimerval *itv, struct bsdp_itv *u)
{
	struct bsdp_itv o;

	bzero(&o, sizeof(o));
	bsdp_tv_conv(&o.it_interval, &itv->it_interval);
	bsdp_tv_conv(&o.it_value, &itv->it_value);
	return (copyout(&o, u, sizeof(o)));
}

int
bsdp_getitimer(struct thread *td, struct bsdp_getitimer_args *a)
{
	struct itimerval itv;
	int error;

	if ((error = kern_getitimer(td, a->which, &itv)) != 0)
		return (error);
	return (bsdp_itv_out(&itv, a->itv));
}

int
bsdp_setitimer(struct thread *td, struct bsdp_setitimer_args *a)
{
	struct itimerval itv, oitv;
	int error;

	if (a->itv == NULL) {
		struct bsdp_getitimer_args b = { a->which, a->oitv };

		return (bsdp_getitimer(td, &b));
	}
	if ((error = bsdp_tv_in(&a->itv->it_interval, &itv.it_interval)) != 0 ||
	    (error = bsdp_tv_in(&a->itv->it_value, &itv.it_value)) != 0)
		return (error);
	if ((error = kern_setitimer(td, a->which, &itv, &oitv)) != 0)
		return (error);
	return (a->oitv != NULL ? bsdp_itv_out(&oitv, a->oitv) : 0);
}

struct bsdp_select_args { long nd; fd_set *in; fd_set *ou; fd_set *ex; void *tv; };

int
bsdp_select(struct thread *td, struct bsdp_select_args *a)
{
	struct timeval tv;
	int error;

	if (a->tv != NULL && (error = bsdp_tv_in(a->tv, &tv)) != 0)
		return (error);
	return (kern_select(td, a->nd, a->in, a->ou, a->ex,
	    a->tv != NULL ? &tv : NULL, 32));
}

static int
bsdp_tvs_in(const struct bsdp_tv *u, struct timeval *tv)
{
	int error;

	if (u == NULL)
		return (0);
	if ((error = bsdp_tv_in(&u[0], &tv[0])) != 0)
		return (error);
	return (bsdp_tv_in(&u[1], &tv[1]));
}

struct bsdp_utimes_args { char *path; struct bsdp_tv *tptr; };
struct bsdp_futimes_args { long fd; struct bsdp_tv *tptr; };

int
bsdp_utimes(struct thread *td, struct bsdp_utimes_args *a)
{
	struct timeval tv[2];
	int error;

	if ((error = bsdp_tvs_in(a->tptr, tv)) != 0)
		return (error);
	return (kern_utimesat(td, AT_FDCWD, a->path, UIO_USERSPACE,
	    a->tptr != NULL ? tv : NULL, UIO_SYSSPACE));
}

int
bsdp_lutimes(struct thread *td, struct bsdp_utimes_args *a)
{
	struct timeval tv[2];
	int error;

	if ((error = bsdp_tvs_in(a->tptr, tv)) != 0)
		return (error);
	return (kern_lutimes(td, a->path, UIO_USERSPACE,
	    a->tptr != NULL ? tv : NULL, UIO_SYSSPACE));
}

int
bsdp_futimes(struct thread *td, struct bsdp_futimes_args *a)
{
	struct timeval tv[2];
	int error;

	if ((error = bsdp_tvs_in(a->tptr, tv)) != 0)
		return (error);
	return (kern_futimes(td, a->fd, a->tptr != NULL ? tv : NULL,
	    UIO_SYSSPACE));
}

struct bsdp_nanosleep_args { void *rqtp; void *rmtp; };

int
bsdp_nanosleep(struct thread *td, struct bsdp_nanosleep_args *a)
{
	struct timespec rq, rm;
	int error;

	if ((error = bsdp_ts_in(a->rqtp, &rq)) != 0)
		return (error);
	error = kern_clock_nanosleep(td, CLOCK_REALTIME, 0, &rq, &rm);
	if (error == EINTR && a->rmtp != NULL) {
		int e2 = bsdp_ts_out(&rm, a->rmtp);

		if (e2 != 0)
			error = e2;
	}
	return (error);
}

struct bsdp_getrusage_args { long who; void *ru; };

int
bsdp_getrusage(struct thread *td, struct bsdp_getrusage_args *a)
{
	struct rusage ru;
	int error;

	if ((error = kern_getrusage(td, a->who, &ru)) != 0)
		return (error);
	return (bsdp_ru_out(&ru, a->ru));
}

/* the user TLS base: %fs on amd64, %gs on i386 */
register_t
bsdp_tls(struct thread *td)
{
#ifdef __amd64__
	update_pcb_bases(td->td_pcb);
	return (td->td_pcb->pcb_fsbase);
#else
	struct segment_descriptor *sd = &td->td_pcb->pcb_gsd;

	return (sd->sd_lobase | (sd->sd_hibase << 24));
#endif
}

/* their RB_POWERDOWN is 0x1000 (OpenBSD) or 0x800 (NetBSD); ours is 0x4000 */
struct bsdp_reboot_args { long opt; };

static int
bsdp_reboot(struct thread *td, int opt, int powerdown)
{
	struct reboot_args b;

	b.opt = opt & (RB_NOSYNC | RB_HALT | RB_RDONLY | RB_DUMP);
	if (opt & powerdown)
		b.opt |= RB_HALT | RB_POWEROFF;
	return (sys_reboot(td, &b));
}

int
bsdp_obsd_reboot(struct thread *td, struct bsdp_reboot_args *a)
{
	return (bsdp_reboot(td, a->opt, 0x1000));
}

int
bsdp_nbsd_reboot(struct thread *td, struct bsdp_reboot_args *a)
{
	return (bsdp_reboot(td, a->opt, 0x800));
}
