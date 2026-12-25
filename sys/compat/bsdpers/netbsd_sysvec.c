/*
 * NetBSD personality for Noel, amd64.
 * numbers from NetBSD's sys/sys/syscall.h, structs from its headers.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/capsicum.h>
#include <sys/dirent.h>
#include <sys/event.h>
#include <sys/eventhandler.h>
#include <sys/exec.h>
#include <sys/fcntl.h>
#include <sys/file.h>
#include <sys/filedesc.h>
#include <sys/namei.h>
#include <sys/imgact.h>
#include <sys/imgact_elf.h>
#include <sys/kernel.h>
#include <sys/linker.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/mbuf.h>
#include <sys/mman.h>
#include <sys/module.h>
#include <sys/mount.h>
#include <sys/mutex.h>
#include <sys/proc.h>
#include <sys/ptrace.h>
#include <sys/random.h>
#include <sys/refcount.h>
#include <sys/sched.h>
#include <sys/reg.h>
#include <sys/resourcevar.h>
#include <sys/signalvar.h>
#include <sys/socket.h>
#include <sys/socketvar.h>
#include <sys/stat.h>
#include <sys/syscallsubr.h>
#include <sys/sysctl.h>
#include <sys/sysent.h>
#include <sys/sysproto.h>
#include <sys/umtxvar.h>
#include <sys/unistd.h>
#include <sys/vnode.h>
#include <sys/wait.h>

#include <vm/vm.h>
#include <vm/pmap.h>
#include <vm/vm_map.h>
#include <vm/vm_param.h>

#include <machine/cpu.h>
#include <machine/elf.h>
#include <machine/fpu.h>
#include <machine/md_var.h>
#include <machine/pcb.h>
#include <machine/psl.h>
#include <machine/segments.h>

#include <compat/bsdpers/bsdpers.h>
#include <compat/bsdpers/netbsd_syscall.h>

MALLOC_DECLARE(M_BSDPERS);

#define	NBSD_AF_INET6		24
#define	NBSD_UTIME_NOW		((1 << 30) - 1)
#define	NBSD_UTIME_OMIT		((1 << 30) - 2)
#define	NBSD_LWP_DETACHED	0x40
#define	NBSD_LWP_SUSPENDED	0x80

#define	NBSD_UC_SIGMASK		0x01
#define	NBSD_UC_STACK		0x02
#define	NBSD_UC_CPU		0x04
#define	NBSD_UC_FPU		0x08
#define	NBSD_UC_SETSTACK	0x00010000
#define	NBSD_UC_CLRSTACK	0x00020000
#define	NBSD_UC_TLSBASE		0x00080000

#ifdef __amd64__
enum {
	R_RDI, R_RSI, R_RDX, R_RCX, R_R8, R_R9, R_R10, R_R11, R_R12, R_R13,
	R_R14, R_R15, R_RBP, R_RBX, R_RAX, R_GS, R_FS, R_ES, R_DS, R_TRAPNO,
	R_ERR, R_RIP, R_CS, R_RFLAGS, R_RSP, R_SS, R_NGREG
};
#define	R_AX	R_RAX
#define	R_FL	R_RFLAGS
typedef uint64_t nbsd_greg_t;
#else
enum {
	R_GS, R_FS, R_ES, R_DS, R_EDI, R_ESI, R_EBP, R_ESP, R_EBX, R_EDX,
	R_ECX, R_EAX, R_TRAPNO, R_ERR, R_EIP, R_CS, R_EFL, R_UESP, R_SS, R_NGREG
};
#define	R_AX	R_EAX
#define	R_FL	R_EFL
typedef uint32_t nbsd_greg_t;
#endif
#define	NBSD_UC_FXSAVE	0x00000020

struct nbsd_sigset { uint32_t bits[4]; };

struct nbsd_stat {
	uint64_t st_dev;
	uint32_t st_mode;
	uint64_t st_ino;
	uint32_t st_nlink;
	uint32_t st_uid;
	uint32_t st_gid;
	uint64_t st_rdev;
	struct bsdp_ts st_atim, st_mtim, st_ctim, st_birthtim;
	int64_t	st_size;
	int64_t	st_blocks;
	uint32_t st_blksize;
	uint32_t st_flags;
	uint32_t st_gen;
	uint32_t st_spare[2];
};

struct nbsd_statvfs {
	u_long	f_flag;
	u_long	f_bsize;
	u_long	f_frsize;
	u_long	f_iosize;
	uint64_t f_blocks, f_bfree, f_bavail, f_bresvd;
	uint64_t f_files, f_ffree, f_favail, f_fresvd;
	uint64_t f_syncreads, f_syncwrites, f_asyncreads, f_asyncwrites;
	int32_t	f_fsidx[2];
	u_long	f_fsid;
	u_long	f_namemax;
	uint32_t f_owner;
	uint64_t f_spare[4];
	char	f_fstypename[32];
	char	f_mntonname[1024];
	char	f_mntfromname[1024];
	char	f_mntfromlabel[1024];
};

struct nbsd_sigaction {
	void	*ns_handler;
	struct nbsd_sigset ns_mask;
	int	ns_flags;
};

struct nbsd_kevent {
	uintptr_t ident;
	uint32_t filter;
	uint32_t flags;
	uint32_t fflags;
	int64_t	data;
	void	*udata;
	uint64_t ext[4];
};
#ifdef __amd64__
CTASSERT(sizeof(struct nbsd_kevent) == 72);
#endif

struct nbsd_siginfo {
	int	si_signo;
	int	si_code;
	int	si_errno;
	union {
		struct {
			int	pid;
			uint32_t uid;
			union sigval value;
		} rt;
		struct {
			int	pid;
			uint32_t uid;
			int	status;
			uint32_t utime;
			uint32_t stime;
		} child;
		struct {
			void	*addr;
			int	trap;
			int	trap2;
			int	trap3;
		} fault;
		char	pad[BSDP_SI_SIZE - (sizeof(void *) == 8 ? 16 : 12)];
	} u;
};
CTASSERT(sizeof(struct nbsd_siginfo) == BSDP_SI_SIZE);

struct nbsd_ucontext {
	uint32_t uc_flags;
	void	*uc_link;
	struct nbsd_sigset uc_sigmask;
	struct {
		void	*ss_sp;
		size_t	ss_size;
		int	ss_flags;
	} uc_stack;
#ifdef __amd64__
	struct {
		uint64_t gregs[R_NGREG];
		uint64_t tlsbase;
		char	fpregs[512];
	} uc_mcontext;
#else
	struct {
		uint32_t gregs[R_NGREG];
		char	fpregs[644];
		uint32_t tlsbase;
	} uc_mcontext;
#endif
	long	uc_pad[4];
};
#ifdef __amd64__
CTASSERT(sizeof(struct nbsd_ucontext) == 816);
#else
CTASSERT(sizeof(struct nbsd_ucontext) == 776);
#endif

struct nbsd_sigframe {
#ifdef __amd64__
	uint64_t ra;
#else
	int	ra;
	int	signum;
	void	*sip;
	void	*ucp;
#endif
	struct nbsd_siginfo si;
	struct nbsd_ucontext uc;
};

/* per process: the signal trampoline libc gave us and the lwps */
#define	NL_DETACHED	0x01
#define	NL_ZOMBIE	0x02
#define	NL_UNPARKED	0x04
#define	NL_WAKEUP	0x08

struct nbsd_lwp {
	LIST_ENTRY(nbsd_lwp) link;
	lwpid_t	id;
	int	flags;
};

struct nbsd_proc {
	struct mtx lock;
	void	*tramp;
	vm_offset_t ctl;
	int	nctl;
	vm_offset_t spawncode;
	struct nbsd_spawn *spawn;
	LIST_HEAD(, nbsd_lwp) lwps;
};

#define	NP(p)	((struct nbsd_proc *)(p)->p_emuldata)

static struct sysentvec nbsd_sysvec;

static struct nbsd_proc *
nbsd_proc_new(void)
{
	struct nbsd_proc *np;

	np = malloc(sizeof(*np), M_BSDPERS, M_WAITOK | M_ZERO);
	mtx_init(&np->lock, "nbsdproc", NULL, MTX_DEF);
	LIST_INIT(&np->lwps);
	return (np);
}

static void
nbsd_proc_free(struct proc *p)
{
	struct nbsd_proc *np = NP(p);
	struct nbsd_lwp *l;

	if (np == NULL)
		return;
	p->p_emuldata = NULL;
	while ((l = LIST_FIRST(&np->lwps)) != NULL) {
		LIST_REMOVE(l, link);
		free(l, M_BSDPERS);
	}
	mtx_destroy(&np->lock);
	free(np, M_BSDPERS);
}

static struct nbsd_lwp *
nbsd_lwp(struct nbsd_proc *np, lwpid_t id, bool create)
{
	struct nbsd_lwp *l;

	mtx_assert(&np->lock, MA_OWNED);
	LIST_FOREACH(l, &np->lwps, link)
		if (l->id == id)
			return (l);
	if (!create)
		return (NULL);
	l = malloc(sizeof(*l), M_BSDPERS, M_NOWAIT | M_ZERO);
	if (l == NULL)
		return (NULL);
	l->id = id;
	LIST_INSERT_HEAD(&np->lwps, l, link);
	return (l);
}

/* ---- translations ---- */

static const struct bsdp_flag nbsd_oflags[] = {
	{ 0x00010000, O_DSYNC },
	{ 0x00020000, 0 },		/* O_RSYNC */
	{ 0x00040000, 0 },		/* O_ALT_IO */
	{ 0x00080000, O_DIRECT },
	{ 0x00200000, O_DIRECTORY },
	{ 0x00400000, O_CLOEXEC },
	{ 0x00800000, O_SEARCH },
	{ 0x01000000, 0 },		/* O_NOSIGPIPE */
	{ 0x02000000, 0 },		/* O_REGULAR */
	{ 0, 0 }
};

static const struct bsdp_flag nbsd_mapflags[] = {
	{ 0x0020, 0 }, { 0x0040, 0 }, { 0x0080, 0 },
	{ 0x0400, 0 },		/* MAP_TRYFIXED, MAP_STACK here */
	{ 0x0800, 0 },		/* MAP_WIRED */
	{ 0x2000, MAP_STACK },
	{ 0, 0 }
};

static const struct bsdp_flag nbsd_sockflags[] = {
	{ 0x40000000, 0 },		/* SOCK_NOSIGPIPE */
	{ 0, 0 }
};

static const struct bsdp_flag nbsd_waitflags[] = {
	{ 0x00000010, WCONTINUED },
	{ 0x00000020, WEXITED },
	{ 0x00010000, WNOWAIT },
	{ 0x00000040, WTRAPPED },
	{ 0x00000004, 0 },		/* WALTSIG */
	{ 0x00000008, 0 },		/* WALLSIG */
	{ 0x00020000, 0 },		/* WNOZOMBIE */
	{ 0, 0 }
};

/* their realtime signals are 33-63, ours 65-95; their 32 is SIGPWR */
static int
nbsd_sig(int s)
{
	if (s >= 33 && s <= 63)
		return (s + 32);
	if (s == 32)
		return (-1);
	return (s);
}

static int
nbsd_unsig(int s)
{
	if (s >= 65 && s <= 95)
		return (s - 32);
	if (s > 31)
		return (-1);
	return (s);
}

static void
nbsd_set_in(const struct nbsd_sigset *n, sigset_t *s)
{
	int i;

	SIGEMPTYSET(*s);
	s->__bits[0] = n->bits[0] & 0x7fffffff;
	for (i = 33; i <= 63; i++)
		if (n->bits[(i - 1) >> 5] & (1u << ((i - 1) & 31)))
			SIGADDSET(*s, i + 32);
}

static void
nbsd_set_out(const sigset_t *s, struct nbsd_sigset *n)
{
	int i;

	bzero(n, sizeof(*n));
	n->bits[0] = s->__bits[0] & 0x7fffffff;
	for (i = 65; i <= 95; i++)
		if (SIGISMEMBER(*s, i))
			n->bits[(i - 33) >> 5] |= 1u << ((i - 33) & 31);
}

static int
nbsd_clock(int c)
{
	switch (c) {
	case 0:	return (CLOCK_REALTIME);
	case 1:	return (CLOCK_VIRTUAL);
	case 2:	return (CLOCK_PROF);
	case 3:	return (CLOCK_MONOTONIC);
	case 0x20000000: return (CLOCK_THREAD_CPUTIME_ID);
	case 0x40000000: return (CLOCK_PROCESS_CPUTIME_ID);
	}
	return (-1);
}


static int
nbsd_domain(int d)
{
	return (d == NBSD_AF_INET6 ? AF_INET6 : d);
}

/* ---- process ids: rdx carries the second value, as on NetBSD ---- */

static int
nbsd_getpid(struct thread *td, void *a)
{
	td->td_retval[0] = td->td_proc->p_pid;
	td->td_retval[1] = kern_getppid(td);
	return (0);
}

static int
nbsd_getuid(struct thread *td, void *a)
{
	td->td_retval[0] = td->td_ucred->cr_ruid;
	td->td_retval[1] = td->td_ucred->cr_uid;
	return (0);
}

static int
nbsd_getgid(struct thread *td, void *a)
{
	td->td_retval[0] = td->td_ucred->cr_rgid;
	td->td_retval[1] = td->td_ucred->cr_gid;
	return (0);
}

/* ---- files ---- */

struct nbsd_open_args { char *path; long flags; long mode; };
struct nbsd_openat_args { long fd; char *path; long flags; long mode; };

static int
nbsd_open(struct thread *td, struct nbsd_open_args *a)
{
	return (kern_openat(td, AT_FDCWD, a->path, UIO_USERSPACE,
	    bsdp_flags(nbsd_oflags, a->flags), a->mode));
}

static int
nbsd_openat(struct thread *td, struct nbsd_openat_args *a)
{
	return (kern_openat(td, a->fd, a->path, UIO_USERSPACE,
	    bsdp_flags(nbsd_oflags, a->flags), a->mode));
}

static int
nbsd_copystat(const struct stat *sb, struct nbsd_stat *ub)
{
	struct nbsd_stat o;

	bzero(&o, sizeof(o));
	o.st_dev = sb->st_dev;
	o.st_mode = sb->st_mode;
	o.st_ino = sb->st_ino;
	o.st_nlink = sb->st_nlink;
	o.st_uid = sb->st_uid;
	o.st_gid = sb->st_gid;
	o.st_rdev = sb->st_rdev;
	bsdp_ts_conv(&o.st_atim, &sb->st_atim);
	bsdp_ts_conv(&o.st_mtim, &sb->st_mtim);
	bsdp_ts_conv(&o.st_ctim, &sb->st_ctim);
	bsdp_ts_conv(&o.st_birthtim, &sb->st_birthtim);
	o.st_size = sb->st_size;
	o.st_blocks = sb->st_blocks;
	o.st_blksize = sb->st_blksize;
	o.st_flags = sb->st_flags;
	o.st_gen = sb->st_gen;
	return (copyout(&o, ub, sizeof(o)));
}

struct nbsd_fstat_args { long fd; struct nbsd_stat *sb; };
struct nbsd_stat_args { char *path; struct nbsd_stat *sb; };
struct nbsd_fstatat_args { long fd; char *path; struct nbsd_stat *sb; long flag; };

static int
nbsd_fstat(struct thread *td, struct nbsd_fstat_args *a)
{
	struct stat sb;
	int error;

	if ((error = kern_fstat(td, a->fd, &sb)) != 0)
		return (error);
	return (nbsd_copystat(&sb, a->sb));
}

static int
nbsd_stat(struct thread *td, struct nbsd_stat_args *a)
{
	struct stat sb;
	int error;

	if ((error = kern_statat(td, 0, AT_FDCWD, a->path, UIO_USERSPACE,
	    &sb)) != 0)
		return (error);
	return (nbsd_copystat(&sb, a->sb));
}

static int
nbsd_lstat(struct thread *td, struct nbsd_stat_args *a)
{
	struct stat sb;
	int error;

	if ((error = kern_statat(td, AT_SYMLINK_NOFOLLOW, AT_FDCWD, a->path,
	    UIO_USERSPACE, &sb)) != 0)
		return (error);
	return (nbsd_copystat(&sb, a->sb));
}

static int
nbsd_fstatat(struct thread *td, struct nbsd_fstatat_args *a)
{
	struct stat sb;
	int error;

	if ((error = kern_statat(td, a->flag, a->fd, a->path, UIO_USERSPACE,
	    &sb)) != 0)
		return (error);
	return (nbsd_copystat(&sb, a->sb));
}

static int
nbsd_copyvfs(const struct statfs *sf, struct nbsd_statvfs *ub)
{
	struct nbsd_statvfs *o;
	int error;

	o = malloc(sizeof(*o), M_TEMP, M_WAITOK | M_ZERO);
	o->f_flag = sf->f_flags & 0xffffffef;
	o->f_bsize = sf->f_bsize;
	o->f_frsize = sf->f_bsize;
	o->f_iosize = sf->f_iosize;
	o->f_blocks = sf->f_blocks;
	o->f_bfree = sf->f_bfree;
	o->f_bavail = sf->f_bavail;
	o->f_bresvd = sf->f_bfree - sf->f_bavail;
	o->f_files = sf->f_files;
	o->f_ffree = sf->f_ffree;
	o->f_favail = sf->f_ffree;
	o->f_syncreads = sf->f_syncreads;
	o->f_syncwrites = sf->f_syncwrites;
	o->f_asyncreads = sf->f_asyncreads;
	o->f_asyncwrites = sf->f_asyncwrites;
	o->f_fsidx[0] = sf->f_fsid.val[0];
	o->f_fsidx[1] = sf->f_fsid.val[1];
	o->f_fsid = (uint32_t)sf->f_fsid.val[0];
	o->f_namemax = sf->f_namemax;
	o->f_owner = sf->f_owner;
	strlcpy(o->f_fstypename, sf->f_fstypename, sizeof(o->f_fstypename));
	strlcpy(o->f_mntonname, sf->f_mntonname, sizeof(o->f_mntonname));
	strlcpy(o->f_mntfromname, sf->f_mntfromname, sizeof(o->f_mntfromname));
	error = copyout(o, ub, sizeof(*o));
	free(o, M_TEMP);
	return (error);
}

struct nbsd_statvfs_args { char *path; struct nbsd_statvfs *buf; long flags; };
struct nbsd_fstatvfs_args { long fd; struct nbsd_statvfs *buf; long flags; };
struct nbsd_getvfsstat_args { struct nbsd_statvfs *buf; size_t bufsize; long flags; };

static int
nbsd_statvfs(struct thread *td, struct nbsd_statvfs_args *a)
{
	struct statfs *sf;
	int error;

	sf = malloc(sizeof(*sf), M_STATFS, M_WAITOK);
	if ((error = kern_statfs(td, a->path, UIO_USERSPACE, sf)) == 0)
		error = nbsd_copyvfs(sf, a->buf);
	free(sf, M_STATFS);
	return (error);
}

static int
nbsd_fstatvfs(struct thread *td, struct nbsd_fstatvfs_args *a)
{
	struct statfs *sf;
	int error;

	sf = malloc(sizeof(*sf), M_STATFS, M_WAITOK);
	if ((error = kern_fstatfs(td, a->fd, sf)) == 0)
		error = nbsd_copyvfs(sf, a->buf);
	free(sf, M_STATFS);
	return (error);
}

static int
nbsd_getvfsstat(struct thread *td, struct nbsd_getvfsstat_args *a)
{
	struct statfs *buf, *sp;
	size_t count, i, max;
	int error;

	max = a->bufsize / sizeof(struct nbsd_statvfs);
	buf = NULL;
	error = kern_getfsstat(td, &buf, max * sizeof(struct statfs), &count,
	    UIO_SYSSPACE, a->flags);
	if (error == 0 && a->buf != NULL)
		for (i = 0, sp = buf; i < count && i < max && error == 0;
		    i++, sp++)
			error = nbsd_copyvfs(sp, &a->buf[i]);
	if (error == 0)
		td->td_retval[0] = count;
	free(buf, M_STATFS);
	return (error);
}

/* their dirent: fileno, reclen, namlen, type, then the name */
static int
nbsd_dirent(char *out, size_t left, const struct dirent *d)
{
	size_t reclen = roundup2(13 + d->d_namlen + 1, 8);
	uint16_t v;

	if (reclen > left)
		return (-1);
	memset(out, 0, reclen);
	memcpy(out, &d->d_fileno, 8);
	v = reclen;
	memcpy(out + 8, &v, 2);
	v = d->d_namlen;
	memcpy(out + 10, &v, 2);
	out[12] = d->d_type;
	memcpy(out + 13, d->d_name, d->d_namlen);
	return (reclen);
}

struct nbsd_getdents_args { long fd; char *buf; size_t len; };

static int
nbsd_getdents(struct thread *td, struct nbsd_getdents_args *a)
{
	return (bsdp_dents(td, a->fd, a->buf, a->len, nbsd_dirent));
}

static int
nbsd_times(const struct timespec *uts, struct timespec *ts)
{
	int error, i;

	if (uts == NULL)
		return (0);
	if ((error = bsdp_ts_in(&((const struct bsdp_ts *)uts)[0], &ts[0])) != 0 ||
	    (error = bsdp_ts_in(&((const struct bsdp_ts *)uts)[1], &ts[1])) != 0)
		return (error);
	for (i = 0; i < 2; i++)
		if (ts[i].tv_nsec == NBSD_UTIME_NOW)
			ts[i].tv_nsec = UTIME_NOW;
		else if (ts[i].tv_nsec == NBSD_UTIME_OMIT)
			ts[i].tv_nsec = UTIME_OMIT;
	return (0);
}

struct nbsd_utimensat_args { long fd; char *path; struct timespec *times; long flag; };
struct nbsd_futimens_args { long fd; struct timespec *times; };

static int
nbsd_utimensat(struct thread *td, struct nbsd_utimensat_args *a)
{
	struct timespec ts[2];
	int error;

	if ((error = nbsd_times(a->times, ts)) != 0)
		return (error);
	return (kern_utimensat(td, a->fd, a->path, UIO_USERSPACE,
	    a->times != NULL ? ts : NULL, UIO_SYSSPACE, a->flag));
}

static int
nbsd_futimens(struct thread *td, struct nbsd_futimens_args *a)
{
	struct timespec ts[2];
	int error;

	if ((error = nbsd_times(a->times, ts)) != 0)
		return (error);
	return (kern_futimens(td, a->fd, a->times != NULL ? ts : NULL,
	    UIO_SYSSPACE));
}

struct nbsd_mknod_args { char *path; long mode; dev_t dev; };
struct nbsd_mknodat_args { long fd; char *path; long mode; long pad; dev_t dev; };

static int
nbsd_mknod(struct thread *td, struct nbsd_mknod_args *a)
{
	return (kern_mknodat(td, AT_FDCWD, a->path, UIO_USERSPACE, a->mode,
	    a->dev));
}

static int
nbsd_mknodat(struct thread *td, struct nbsd_mknodat_args *a)
{
	return (kern_mknodat(td, a->fd, a->path, UIO_USERSPACE, a->mode,
	    a->dev));
}

struct nbsd_unlinkat_args { long fd; char *path; long flag; };

static int
nbsd_unlinkat(struct thread *td, struct nbsd_unlinkat_args *a)
{
	if (a->flag & AT_REMOVEDIR)
		return (kern_frmdirat(td, a->fd, a->path, FD_NONE,
		    UIO_USERSPACE, 0));
	return (kern_funlinkat(td, a->fd, a->path, FD_NONE, UIO_USERSPACE,
	    0, 0));
}

struct nbsd_fcntl_args { long fd; long cmd; intptr_t arg; };

static int
nbsd_maxfd(struct thread *td)
{
	struct filedesc *fdp = td->td_proc->p_fd;

	FILEDESC_SLOCK(fdp);
	td->td_retval[0] = fdlastfile(fdp);
	FILEDESC_SUNLOCK(fdp);
	return (0);
}

static int
nbsd_fcntl(struct thread *td, struct nbsd_fcntl_args *a)
{
	int error;

	switch (a->cmd) {
	case F_GETFL:
		if ((error = kern_fcntl_freebsd(td, a->fd, F_GETFL, 0)) == 0)
			td->td_retval[0] = bsdp_unflags(nbsd_oflags,
			    td->td_retval[0]);
		return (error);
	case F_SETFL:
		return (kern_fcntl_freebsd(td, a->fd, F_SETFL,
		    bsdp_flags(nbsd_oflags, a->arg)));
	case 7:
		return (kern_fcntl_freebsd(td, a->fd, F_OGETLK, a->arg));
	case 8:
		return (kern_fcntl_freebsd(td, a->fd, F_OSETLK, a->arg));
	case 9:
		return (kern_fcntl_freebsd(td, a->fd, F_OSETLKW, a->arg));
	case 10:		/* F_CLOSEM */
		return (kern_close_range(td, 0, a->fd, ~0U));
	case 11:		/* F_MAXFD */
		return (nbsd_maxfd(td));
	case 12:		/* F_DUPFD_CLOEXEC */
		return (kern_fcntl_freebsd(td, a->fd, F_DUPFD_CLOEXEC, a->arg));
	case 13:		/* F_GETNOSIGPIPE */
		td->td_retval[0] = 0;
		return (0);
	case 14:		/* F_SETNOSIGPIPE */
		return (0);
	case 15:		/* F_GETPATH */
		return (bsdp_getpath(td, a->fd, (char *)a->arg, MAXPATHLEN));
	}
	if (a->cmd > 15)
		return (EINVAL);
	return (kern_fcntl_freebsd(td, a->fd, a->cmd, a->arg));
}

struct nbsd_pipe2_args { int *fdp; long flags; };

static int
nbsd_pipe(struct thread *td, void *a)
{
	int fds[2], error;

	if ((error = kern_pipe(td, fds, 0, NULL, NULL)) != 0)
		return (error);
	td->td_retval[0] = fds[0];
	td->td_retval[1] = fds[1];
	return (0);
}

static int
nbsd_pipe2(struct thread *td, struct nbsd_pipe2_args *a)
{
	int fds[2], error, f;

	f = bsdp_flags(nbsd_oflags, a->flags);
	if (f & ~(O_CLOEXEC | O_NONBLOCK))
		return (EINVAL);
	if ((error = kern_pipe(td, fds, f, NULL, NULL)) != 0)
		return (error);
	if ((error = copyout(fds, a->fdp, sizeof(fds))) != 0) {
		kern_close(td, fds[0]);
		kern_close(td, fds[1]);
	}
	return (error);
}

struct nbsd_dup3_args { long from; long to; long flags; };

static int
nbsd_dup3(struct thread *td, struct nbsd_dup3_args *a)
{
	int f = bsdp_flags(nbsd_oflags, a->flags);

	if ((f & ~O_CLOEXEC) != 0)
		return (EINVAL);
	if (a->from == a->to) {
		td->td_retval[0] = a->to;
		return (0);
	}
	return (kern_dup(td, FDDUP_FIXED, f & O_CLOEXEC ? FDDUP_FLAG_CLOEXEC :
	    0, a->from, a->to));
}

/* ---- calls with a PAD before a 64-bit argument ---- */

struct nbsd_mmap_args { void *addr; size_t len; long prot; long flags; long fd; long pad; off_t pos; };
struct nbsd_lseek_args { long fd; long pad; off_t off; long whence; };
struct nbsd_truncate_args { char *path; long pad; off_t len; };
struct nbsd_ftruncate_args { long fd; long pad; off_t len; };
struct nbsd_pread_args { long fd; void *buf; size_t n; long pad; off_t off; };
struct nbsd_preadv_args { long fd; struct iovec *iov; long cnt; long pad; off_t off; };
struct nbsd_fadvise_args { long fd; long pad; off_t off; off_t len; long advice; };

static int
nbsd_mmap(struct thread *td, struct nbsd_mmap_args *a)
{
	struct mmap_req mr = {
		.mr_hint = (vm_offset_t)a->addr,
		.mr_len = a->len,
		.mr_prot = a->prot,
		.mr_flags = bsdp_flags(nbsd_mapflags, a->flags) & ~0xff000000,
		.mr_fd = a->fd,
		.mr_pos = a->pos,
	};

	return (kern_mmap(td, &mr));
}

struct nbsd_minherit_args { void *addr; size_t len; long how; };

static int
nbsd_minherit(struct thread *td, struct nbsd_minherit_args *a)
{
	struct minherit_args b = { .addr = a->addr, .len = a->len,
	    .inherit = a->how == 4 ? INHERIT_ZERO : a->how };

	if (a->how == 3)	/* MAP_INHERIT_DONATE_COPY, nobody has it */
		return (EINVAL);
	return (sys_minherit(td, &b));
}

static int
nbsd_lseek(struct thread *td, struct nbsd_lseek_args *a)
{
	return (kern_lseek(td, a->fd, a->off, a->whence));
}

static int
nbsd_truncate(struct thread *td, struct nbsd_truncate_args *a)
{
	return (kern_truncate(td, a->path, UIO_USERSPACE, a->len));
}

static int
nbsd_ftruncate(struct thread *td, struct nbsd_ftruncate_args *a)
{
	return (kern_ftruncate(td, a->fd, a->len));
}

static int
nbsd_pread(struct thread *td, struct nbsd_pread_args *a)
{
	return (kern_pread(td, a->fd, a->buf, a->n, a->off));
}

static int
nbsd_pwrite(struct thread *td, struct nbsd_pread_args *a)
{
	return (kern_pwrite(td, a->fd, a->buf, a->n, a->off));
}

static int
nbsd_preadv(struct thread *td, struct nbsd_preadv_args *a)
{
	struct preadv_args b = { .fd = a->fd, .iovp = a->iov,
	    .iovcnt = a->cnt, .offset = a->off };

	return (sys_preadv(td, &b));
}

static int
nbsd_pwritev(struct thread *td, struct nbsd_preadv_args *a)
{
	struct pwritev_args b = { .fd = a->fd, .iovp = a->iov,
	    .iovcnt = a->cnt, .offset = a->off };

	return (sys_pwritev(td, &b));
}

static int
nbsd_fadvise(struct thread *td, struct nbsd_fadvise_args *a)
{
	td->td_retval[0] = kern_posix_fadvise(td, a->fd, a->off, a->len,
	    a->advice);
	return (0);
}

/* ---- time ---- */

struct nbsd_clock_args { long clock; struct timespec *ts; };

static int
nbsd_clock_gettime(struct thread *td, struct nbsd_clock_args *a)
{
	struct timespec ts;
	int c, error;

	if ((c = nbsd_clock(a->clock)) < 0)
		return (EINVAL);
	if ((error = kern_clock_gettime(td, c, &ts)) != 0)
		return (error);
	return (bsdp_ts_out(&ts, a->ts));
}

static int
nbsd_clock_getres(struct thread *td, struct nbsd_clock_args *a)
{
	struct timespec ts;
	int c, error;

	if ((c = nbsd_clock(a->clock)) < 0)
		return (EINVAL);
	if ((error = kern_clock_getres(td, c, &ts)) != 0)
		return (error);
	return (a->ts != NULL ? bsdp_ts_out(&ts, a->ts) : 0);
}

static int
nbsd_clock_settime(struct thread *td, struct nbsd_clock_args *a)
{
	struct timespec ts;
	int c, error;

	if ((c = nbsd_clock(a->clock)) < 0)
		return (EINVAL);
	if ((error = bsdp_ts_in(a->ts, &ts)) != 0)
		return (error);
	return (kern_clock_settime(td, c, &ts));
}

struct nbsd_clock_nanosleep_args { long clock; long flags; struct timespec *rqtp; struct timespec *rmtp; };

static int
nbsd_clock_nanosleep(struct thread *td, struct nbsd_clock_nanosleep_args *a)
{
	struct timespec rq, rm;
	int c, error;

	if ((c = nbsd_clock(a->clock)) < 0)
		return (EINVAL);
	if ((error = bsdp_ts_in(a->rqtp, &rq)) != 0)
		return (error);
	error = kern_clock_nanosleep(td, c, a->flags, &rq, &rm);
	if (error == EINTR && a->rmtp != NULL && (a->flags & TIMER_ABSTIME) == 0)
		(void)bsdp_ts_out(&rm, a->rmtp);
	/* NOERR: the error is the return value */
	td->td_retval[0] = error;
	return (0);
}

struct nbsd_pselect_args { long nd; fd_set *in; fd_set *ou; fd_set *ex; struct timespec *ts; struct nbsd_sigset *mask; };

static int
nbsd_pselect(struct thread *td, struct nbsd_pselect_args *a)
{
	struct timespec ts;
	struct timeval tv, *tvp = NULL;
	struct nbsd_sigset m;
	sigset_t set, *setp = NULL;
	int error;

	if (a->ts != NULL) {
		if ((error = bsdp_ts_in(a->ts, &ts)) != 0)
			return (error);
		TIMESPEC_TO_TIMEVAL(&tv, &ts);
		tvp = &tv;
	}
	if (a->mask != NULL) {
		if ((error = copyin(a->mask, &m, sizeof(m))) != 0)
			return (error);
		nbsd_set_in(&m, &set);
		setp = &set;
	}
	return (kern_pselect(td, a->nd, a->in, a->ou, a->ex, tvp, setp, 32));
}

struct nbsd_pollts_args { struct pollfd *fds; long nfds; struct timespec *ts; struct nbsd_sigset *mask; };

static int
nbsd_pollts(struct thread *td, struct nbsd_pollts_args *a)
{
	struct timespec ts, *tsp = NULL;
	struct nbsd_sigset m;
	sigset_t set, *setp = NULL;
	int error;

	if (a->ts != NULL) {
		if ((error = bsdp_ts_in(a->ts, &ts)) != 0)
			return (error);
		tsp = &ts;
	}
	if (a->mask != NULL) {
		if ((error = copyin(a->mask, &m, sizeof(m))) != 0)
			return (error);
		nbsd_set_in(&m, &set);
		setp = &set;
	}
	return (kern_poll(td, a->fds, a->nfds, tsp, setp));
}

/* ---- wait ---- */

struct nbsd_wait4_args { long pid; int *status; long options; struct rusage *rusage; };

static int
nbsd_status(int st)
{
	if (st == 0x13)
		return (0xffff);
	if (WIFSIGNALED(st) || WIFSTOPPED(st)) {
		int s = WIFSTOPPED(st) ? WSTOPSIG(st) : WTERMSIG(st);
		int n = nbsd_unsig(s);

		if (n > 0 && n != s)
			st = WIFSTOPPED(st) ? (n << 8) | 0177 :
			    (st & ~0177) | n;
	}
	return (st);
}

static int
nbsd_wait4(struct thread *td, struct nbsd_wait4_args *a)
{
	struct rusage ru;
	int error, st;

	error = kern_wait(td, a->pid, &st, bsdp_flags(nbsd_waitflags,
	    a->options), a->rusage != NULL ? &ru : NULL);
	if (error != 0)
		return (error);
	st = nbsd_status(st);
	if (a->status != NULL && td->td_retval[0] != 0 &&
	    (error = copyout(&st, a->status, sizeof(st))) != 0)
		return (error);
	return (a->rusage != NULL ? bsdp_ru_out(&ru, a->rusage) : 0);
}

static int
nbsd_idtype(int t, idtype_t *o)
{
	switch (t) {
	case 0: *o = P_ALL; break;
	case 1: *o = P_PID; break;
	case 2: *o = P_PPID; break;
	case 3: *o = P_PGID; break;
	case 4: *o = P_SID; break;
	case 6: *o = P_UID; break;
	case 7: *o = P_GID; break;
	default: return (EINVAL);
	}
	return (0);
}

static int	nbsd_siginfo(const siginfo_t *, struct nbsd_siginfo *);

struct nbsd_wait6_args { long idtype; u_long id; int *status; long options; struct __wrusage *wru; struct nbsd_siginfo *info; };

static int
nbsd_wait6(struct thread *td, struct nbsd_wait6_args *a)
{
	struct __wrusage wru;
	struct nbsd_siginfo o;
	siginfo_t si;
	idtype_t t;
	int error, st;

	if ((error = nbsd_idtype(a->idtype, &t)) != 0)
		return (error);
	bzero(&si, sizeof(si));
	error = kern_wait6(td, t, (uint32_t)a->id, &st, bsdp_flags(nbsd_waitflags,
	    a->options), a->wru != NULL ? &wru : NULL, &si);
	if (error != 0)
		return (error);
	st = nbsd_status(st);
	if (a->status != NULL && td->td_retval[0] != 0 &&
	    (error = copyout(&st, a->status, sizeof(st))) != 0)
		return (error);
	if (a->wru != NULL && ((error = bsdp_ru_out(&wru.wru_self, a->wru)) != 0 ||
	    (error = bsdp_ru_out(&wru.wru_children,
	    (char *)a->wru + sizeof(struct bsdp_rusage))) != 0))
		return (error);
	if (a->info != NULL) {
		nbsd_siginfo(&si, &o);
		error = copyout(&o, a->info, sizeof(o));
	}
	return (error);
}

/* ---- sysctl ---- */

struct nbsd_sysctl_args { int *name; long namelen; void *old; size_t *oldlenp; void *new; size_t newlen; };

static int
nbsd_sysctl(struct thread *td, struct nbsd_sysctl_args *a)
{
	int name[CTL_MAXNAME], error;
	size_t j;

	if (a->namelen > CTL_MAXNAME || a->namelen < 2)
		return (EINVAL);
	if ((error = copyin(a->name, name, a->namelen * sizeof(int))) != 0)
		return (error);
	if (bsdp_debug > 1)
		printf("sysctl %d.%d.%d len %d\n", name[0], name[1],
		    a->namelen > 2 ? name[2] : -1, (int)a->namelen);
	if (name[0] == CTL_KERN && name[1] == KERN_BOOTTIME && a->namelen == 2) {
		struct timeval bt;

		getboottime(&bt);
		j = sizeof(struct bsdp_tv);
		if (a->old != NULL && (error = bsdp_tv_out(&bt, a->old)) != 0)
			return (error);
		return (a->oldlenp != NULL ?
		    copyout(&j, a->oldlenp, sizeof(j)) : 0);
	}
	switch (name[0]) {
	case CTL_KERN:
		switch (name[1]) {
		case KERN_OSTYPE: case KERN_OSRELEASE: case KERN_OSREV:
		case KERN_VERSION: case KERN_MAXPROC: case KERN_MAXFILES:
		case KERN_ARGMAX: case KERN_HOSTNAME: case KERN_BOOTTIME:
		case KERN_NISDOMAINNAME: case KERN_SECURELVL:
			break;
		case 81:	/* KERN_ARND */
			name[1] = KERN_ARND;
			break;
		default:
			return (EOPNOTSUPP);
		}
		break;
	case CTL_HW:
		switch (name[1]) {
		case HW_MACHINE: case HW_MODEL: case HW_NCPU:
		case HW_BYTEORDER: case HW_PAGESIZE:
			break;
		case 10:	/* HW_MACHINE_ARCH */
			name[1] = HW_MACHINE_ARCH;
			break;
		case 13:	/* HW_PHYSMEM64 */
			name[1] = HW_PHYSMEM;
			break;
		case 14:	/* HW_USERMEM64 */
			name[1] = HW_USERMEM;
			break;
		case 16:	/* HW_NCPUONLINE */
			name[1] = HW_NCPU;
			break;
		default:
			return (EOPNOTSUPP);
		}
		break;
	case CTL_USER:
		break;
	case CTL_VM:
		if (name[1] == 17 || name[1] == 18) {	/* VM_GUARD_SIZE, VM_THREAD_GUARD_SIZE */
			u_int g = PAGE_SIZE;

			if (a->old != NULL &&
			    (error = copyout(&g, a->old, sizeof(g))) != 0)
				return (error);
			j = sizeof(g);
			return (a->oldlenp != NULL ?
			    copyout(&j, a->oldlenp, sizeof(j)) : 0);
		}
		return (EOPNOTSUPP);
	default:
		return (EOPNOTSUPP);
	}
	return (userland_sysctl(td, name, a->namelen, a->old, a->oldlenp, 0,
	    a->new, a->newlen, &j, 0));
}

/* ---- signals ---- */

static int
nbsd_sicode(int c)
{
	switch (c) {
	case SI_USER:	return (0);
	case SI_QUEUE:	return (-1);
	case SI_TIMER:	return (-2);
	case SI_ASYNCIO: return (-3);
	case SI_MESGQ:	return (-4);
	case SI_LWP:	return (-5);
	case SI_NOINFO:	return (32767);
	}
	return (c);
}

static int
nbsd_siginfo(const siginfo_t *si, struct nbsd_siginfo *o)
{
	bzero(o, sizeof(*o));
	o->si_signo = nbsd_unsig(si->si_signo);
	o->si_code = nbsd_sicode(si->si_code);
	o->si_errno = si->si_errno;
	switch (si->si_signo) {
	case SIGILL: case SIGFPE: case SIGSEGV: case SIGBUS: case SIGTRAP:
		o->u.fault.addr = si->si_addr;
		o->u.fault.trap = si->si_trapno;
		break;
	case SIGCHLD:
		o->u.child.pid = si->si_pid;
		o->u.child.uid = si->si_uid;
		o->u.child.status = si->si_status;
		break;
	default:
		o->u.rt.pid = si->si_pid;
		o->u.rt.uid = si->si_uid;
		o->u.rt.value = si->si_value;
	}
	return (0);
}

struct nbsd_sigaction_args { long sig; struct nbsd_sigaction *nsa; struct nbsd_sigaction *osa; void *tramp; long vers; };

static int
nbsd_sigaction(struct thread *td, struct nbsd_sigaction_args *a)
{
	struct nbsd_proc *np = NP(td->td_proc);
	struct nbsd_sigaction o;
	struct sigaction nsa, osa;
	int error, sig;

	if ((sig = nbsd_sig(a->sig)) <= 0)
		return (EINVAL);
	if (a->nsa != NULL) {
		if ((error = copyin(a->nsa, &o, sizeof(o))) != 0)
			return (error);
		if (o.ns_handler != SIG_DFL && o.ns_handler != SIG_IGN) {
			if (a->vers < 2 || a->tramp == NULL)
				return (EINVAL);
			mtx_lock(&np->lock);
			np->tramp = a->tramp;
			mtx_unlock(&np->lock);
		}
		bzero(&nsa, sizeof(nsa));
		nsa.sa_handler = o.ns_handler;
		nsa.sa_flags = o.ns_flags;
		nbsd_set_in(&o.ns_mask, &nsa.sa_mask);
	}
	error = kern_sigaction(td, sig, a->nsa != NULL ? &nsa : NULL,
	    a->osa != NULL ? &osa : NULL, 0);
	if (error != 0 || a->osa == NULL)
		return (error);
	bzero(&o, sizeof(o));
	o.ns_handler = osa.sa_handler;
	o.ns_flags = osa.sa_flags;
	nbsd_set_out(&osa.sa_mask, &o.ns_mask);
	return (copyout(&o, a->osa, sizeof(o)));
}

struct nbsd_sigprocmask_args { long how; struct nbsd_sigset *set; struct nbsd_sigset *oset; };

static int
nbsd_sigprocmask(struct thread *td, struct nbsd_sigprocmask_args *a)
{
	struct nbsd_sigset m;
	sigset_t set, oset;
	int error;

	if (a->set != NULL) {
		if ((error = copyin(a->set, &m, sizeof(m))) != 0)
			return (error);
		nbsd_set_in(&m, &set);
	}
	error = kern_sigprocmask(td, a->how, a->set != NULL ? &set : NULL,
	    &oset, 0);
	if (error != 0 || a->oset == NULL)
		return (error);
	nbsd_set_out(&oset, &m);
	return (copyout(&m, a->oset, sizeof(m)));
}

struct nbsd_setp_args { struct nbsd_sigset *set; };

static int
nbsd_sigsuspend(struct thread *td, struct nbsd_setp_args *a)
{
	struct nbsd_sigset m;
	sigset_t set;
	int error;

	if ((error = copyin(a->set, &m, sizeof(m))) != 0)
		return (error);
	nbsd_set_in(&m, &set);
	return (kern_sigsuspend(td, set));
}

static int
nbsd_sigpending(struct thread *td, struct nbsd_setp_args *a)
{
	struct proc *p = td->td_proc;
	struct nbsd_sigset m;
	sigset_t set;

	PROC_LOCK(p);
	set = p->p_siglist;
	SIGSETOR(set, td->td_siglist);
	PROC_UNLOCK(p);
	nbsd_set_out(&set, &m);
	return (copyout(&m, a->set, sizeof(m)));
}

struct nbsd_sigtimedwait_args { struct nbsd_sigset *set; struct nbsd_siginfo *info; struct timespec *timeout; };

static int
nbsd_sigtimedwait(struct thread *td, struct nbsd_sigtimedwait_args *a)
{
	struct nbsd_sigset m;
	struct nbsd_siginfo o;
	struct timespec ts, *tsp = NULL;
	ksiginfo_t ksi;
	sigset_t set;
	int error;

	if ((error = copyin(a->set, &m, sizeof(m))) != 0)
		return (error);
	nbsd_set_in(&m, &set);
	if (a->timeout != NULL) {
		if ((error = bsdp_ts_in(a->timeout, &ts)) != 0)
			return (error);
		tsp = &ts;
	}
	if ((error = kern_sigtimedwait(td, set, &ksi, tsp)) != 0)
		return (error);
	if (a->info != NULL) {
		nbsd_siginfo(&ksi.ksi_info, &o);
		if ((error = copyout(&o, a->info, sizeof(o))) != 0)
			return (error);
	}
	td->td_retval[0] = nbsd_unsig(ksi.ksi_signo);
	return (0);
}

struct nbsd_kill_args { long pid; long sig; };

static int
nbsd_kill(struct thread *td, struct nbsd_kill_args *a)
{
	struct kill_args b = { .pid = a->pid, .signum = nbsd_sig(a->sig) };

	if (b.signum < 0)
		return (EINVAL);
	return (sys_kill(td, &b));
}

struct nbsd_lwp_kill_args { long target; long sig; };

static int
nbsd_lwp_kill(struct thread *td, struct nbsd_lwp_kill_args *a)
{
	struct thr_kill_args b = { .id = a->target, .sig = nbsd_sig(a->sig) };

	if (b.sig < 0)
		return (EINVAL);
	return (sys_thr_kill(td, &b));
}

#ifdef __amd64__
static void
nbsd_getmc(struct thread *td, struct nbsd_ucontext *uc)
{
	struct trapframe *tf = td->td_frame;
	nbsd_greg_t *g = uc->uc_mcontext.gregs;

	g[R_RDI] = tf->tf_rdi;
	g[R_RSI] = tf->tf_rsi;
	g[R_RDX] = tf->tf_rdx;
	g[R_RCX] = tf->tf_rcx;
	g[R_R8] = tf->tf_r8;
	g[R_R9] = tf->tf_r9;
	g[R_R10] = tf->tf_r10;
	g[R_R11] = tf->tf_r11;
	g[R_R12] = tf->tf_r12;
	g[R_R13] = tf->tf_r13;
	g[R_R14] = tf->tf_r14;
	g[R_R15] = tf->tf_r15;
	g[R_RBP] = tf->tf_rbp;
	g[R_RBX] = tf->tf_rbx;
	g[R_RAX] = tf->tf_rax;
	g[R_ES] = _udatasel;
	g[R_DS] = _udatasel;
	g[R_TRAPNO] = tf->tf_trapno;
	g[R_ERR] = tf->tf_err;
	g[R_RIP] = tf->tf_rip;
	g[R_CS] = _ucodesel;
	g[R_RFLAGS] = tf->tf_rflags;
	g[R_RSP] = tf->tf_rsp;
	g[R_SS] = _udatasel;
	update_pcb_bases(td->td_pcb);
	uc->uc_mcontext.tlsbase = td->td_pcb->pcb_fsbase;
	uc->uc_flags |= NBSD_UC_CPU | NBSD_UC_TLSBASE;
}

static int
nbsd_setmc(struct thread *td, const struct nbsd_ucontext *uc,
    const void *ufp)
{
	struct trapframe *tf = td->td_frame;
	const nbsd_greg_t *g = uc->uc_mcontext.gregs;
	int error;

	if (uc->uc_flags & NBSD_UC_CPU) {
		if ((error = bsdp_regs_ok(td, g[R_RFLAGS], _ucodesel)) != 0)
			return (error);
		tf->tf_rdi = g[R_RDI];
		tf->tf_rsi = g[R_RSI];
		tf->tf_rdx = g[R_RDX];
		tf->tf_rcx = g[R_RCX];
		tf->tf_r8 = g[R_R8];
		tf->tf_r9 = g[R_R9];
		tf->tf_r10 = g[R_R10];
		tf->tf_r11 = g[R_R11];
		tf->tf_r12 = g[R_R12];
		tf->tf_r13 = g[R_R13];
		tf->tf_r14 = g[R_R14];
		tf->tf_r15 = g[R_R15];
		tf->tf_rbp = g[R_RBP];
		tf->tf_rbx = g[R_RBX];
		tf->tf_rax = g[R_RAX];
		tf->tf_rip = g[R_RIP];
		tf->tf_rflags = g[R_RFLAGS];
		tf->tf_rsp = g[R_RSP];
		tf->tf_cs = _ucodesel;
		tf->tf_ss = _udatasel;
		tf->tf_ds = _udatasel;
		tf->tf_es = _udatasel;
		tf->tf_fs = _ufssel;
		tf->tf_gs = _ugssel;
		tf->tf_flags = TF_HASSEGS;
		set_pcb_flags(td->td_pcb, PCB_FULL_IRET);
	}
	if ((uc->uc_flags & NBSD_UC_FPU) && ufp != NULL &&
	    (error = bsdp_fpu_restore(td, ufp)) != 0)
		return (error);
	if (uc->uc_flags & NBSD_UC_TLSBASE)
		cpu_set_user_tls(td, (void *)uc->uc_mcontext.tlsbase, 0);
	return (0);
}

static void
nbsd_sendsig(sig_t catcher, ksiginfo_t *ksi, sigset_t *mask)
{
	struct nbsd_sigframe *fp, *f;
	struct thread *td = curthread;
	struct proc *p = td->td_proc;
	struct sigacts *psp = p->p_sigacts;
	struct trapframe *tf = td->td_frame;
	void *tramp;
	register_t sp;
	int sig = ksi->ksi_signo, oonstack;

	PROC_LOCK_ASSERT(p, MA_OWNED);
	mtx_assert(&psp->ps_mtx, MA_OWNED);
	oonstack = sigonstack(tf->tf_rsp);
	if ((td->td_pflags & TDP_ALTSTACK) != 0 && !oonstack &&
	    SIGISMEMBER(psp->ps_sigonstack, sig))
		sp = (register_t)td->td_sigstk.ss_sp + td->td_sigstk.ss_size;
	else
		sp = tf->tf_rsp - 128;
	mtx_unlock(&psp->ps_mtx);
	PROC_UNLOCK(p);

	tramp = NP(p) != NULL ? NP(p)->tramp : NULL;
	sp -= sizeof(struct nbsd_sigframe);
	fp = (struct nbsd_sigframe *)(((sp & ~15) - 8));
	f = malloc(sizeof(*f), M_TEMP, M_WAITOK | M_ZERO);
	f->ra = (uint64_t)tramp;
	nbsd_siginfo(&ksi->ksi_info, &f->si);
	f->si.si_signo = nbsd_unsig(sig);
	f->uc.uc_flags = NBSD_UC_SIGMASK | NBSD_UC_FPU |
	    (oonstack ? NBSD_UC_SETSTACK : NBSD_UC_CLRSTACK);
	nbsd_set_out(mask, &f->uc.uc_sigmask);
	nbsd_getmc(td, &f->uc);
	if (tramp == NULL || copyout(f, fp, sizeof(*f)) != 0 ||
	    bsdp_fpu_save(td, fp->uc.uc_mcontext.fpregs) != 0) {
		free(f, M_TEMP);
		PROC_LOCK(p);
		sigexit(td, SIGILL);
	}
	free(f, M_TEMP);
	bsdp_fpu_drop(td);

	tf->tf_rdi = nbsd_unsig(sig);
	tf->tf_rsi = (register_t)&fp->si;
	tf->tf_rdx = tf->tf_r15 = (register_t)&fp->uc;
	tf->tf_rip = (register_t)catcher;
	tf->tf_rsp = (register_t)fp;
	tf->tf_rflags &= ~(PSL_T | PSL_D);
	tf->tf_cs = _ucodesel;
	tf->tf_ss = _udatasel;
	tf->tf_ds = _udatasel;
	tf->tf_es = _udatasel;
	tf->tf_fs = _ufssel;
	tf->tf_gs = _ugssel;
	tf->tf_flags = TF_HASSEGS;
	set_pcb_flags(td->td_pcb, PCB_FULL_IRET);
	PROC_LOCK(p);
	mtx_lock(&psp->ps_mtx);
}
#else	/* __i386__ */

static void
nbsd_getmc(struct thread *td, struct nbsd_ucontext *uc)
{
	struct trapframe *tf = td->td_frame;
	nbsd_greg_t *g = uc->uc_mcontext.gregs;

	g[R_GS] = rgs();
	g[R_FS] = tf->tf_fs;
	g[R_ES] = tf->tf_es;
	g[R_DS] = tf->tf_ds;
	g[R_EDI] = tf->tf_edi;
	g[R_ESI] = tf->tf_esi;
	g[R_EBP] = tf->tf_ebp;
	g[R_ESP] = tf->tf_esp;
	g[R_EBX] = tf->tf_ebx;
	g[R_EDX] = tf->tf_edx;
	g[R_ECX] = tf->tf_ecx;
	g[R_EAX] = tf->tf_eax;
	g[R_TRAPNO] = tf->tf_trapno;
	g[R_ERR] = tf->tf_err;
	g[R_EIP] = tf->tf_eip;
	g[R_CS] = tf->tf_cs;
	g[R_EFL] = tf->tf_eflags;
	g[R_UESP] = tf->tf_esp;
	g[R_SS] = tf->tf_ss;
	uc->uc_mcontext.tlsbase = bsdp_tls(td);
	uc->uc_flags |= NBSD_UC_CPU | NBSD_UC_TLSBASE | NBSD_UC_FXSAVE;
}

static int
nbsd_setmc(struct thread *td, const struct nbsd_ucontext *uc,
    const void *ufp)
{
	struct trapframe *tf = td->td_frame;
	const nbsd_greg_t *g = uc->uc_mcontext.gregs;
	int error;

	if (uc->uc_flags & NBSD_UC_CPU) {
		if ((error = bsdp_regs_ok(td, g[R_EFL], g[R_CS])) != 0)
			return (error);
		tf->tf_fs = g[R_FS];
		tf->tf_es = g[R_ES];
		tf->tf_ds = g[R_DS];
		tf->tf_edi = g[R_EDI];
		tf->tf_esi = g[R_ESI];
		tf->tf_ebp = g[R_EBP];
		tf->tf_ebx = g[R_EBX];
		tf->tf_edx = g[R_EDX];
		tf->tf_ecx = g[R_ECX];
		tf->tf_eax = g[R_EAX];
		tf->tf_eip = g[R_EIP];
		tf->tf_cs = g[R_CS];
		tf->tf_eflags = g[R_EFL];
		tf->tf_esp = g[R_UESP];
		tf->tf_ss = g[R_SS];
	}
	if ((uc->uc_flags & NBSD_UC_FPU) && (uc->uc_flags & NBSD_UC_FXSAVE) &&
	    ufp != NULL && (error = bsdp_fpu_restore(td, ufp)) != 0)
		return (error);
	if (uc->uc_flags & NBSD_UC_TLSBASE)
		cpu_set_user_tls(td, (void *)uc->uc_mcontext.tlsbase, 0);
	return (0);
}

static void
nbsd_sendsig(sig_t catcher, ksiginfo_t *ksi, sigset_t *mask)
{
	struct nbsd_sigframe *fp, *f;
	struct thread *td = curthread;
	struct proc *p = td->td_proc;
	struct sigacts *psp = p->p_sigacts;
	struct trapframe *tf = td->td_frame;
	void *tramp;
	register_t sp;
	int sig = ksi->ksi_signo, oonstack;

	PROC_LOCK_ASSERT(p, MA_OWNED);
	mtx_assert(&psp->ps_mtx, MA_OWNED);
	oonstack = sigonstack(tf->tf_esp);
	if ((td->td_pflags & TDP_ALTSTACK) != 0 && !oonstack &&
	    SIGISMEMBER(psp->ps_sigonstack, sig))
		sp = (register_t)td->td_sigstk.ss_sp + td->td_sigstk.ss_size;
	else
		sp = tf->tf_esp;
	mtx_unlock(&psp->ps_mtx);
	PROC_UNLOCK(p);

	tramp = NP(p) != NULL ? NP(p)->tramp : NULL;
	fp = (struct nbsd_sigframe *)((sp - sizeof(*fp)) & ~15);
	f = malloc(sizeof(*f), M_TEMP, M_WAITOK | M_ZERO);
	f->ra = (register_t)tramp;
	f->signum = nbsd_unsig(sig);
	f->sip = &fp->si;
	f->ucp = &fp->uc;
	nbsd_siginfo(&ksi->ksi_info, &f->si);
	f->si.si_signo = nbsd_unsig(sig);
	f->uc.uc_flags = NBSD_UC_SIGMASK | NBSD_UC_FPU |
	    (oonstack ? NBSD_UC_SETSTACK : NBSD_UC_CLRSTACK);
	nbsd_set_out(mask, &f->uc.uc_sigmask);
	nbsd_getmc(td, &f->uc);
	if (tramp == NULL || copyout(f, fp, sizeof(*f)) != 0 ||
	    bsdp_fpu_save(td, fp->uc.uc_mcontext.fpregs) != 0) {
		free(f, M_TEMP);
		PROC_LOCK(p);
		sigexit(td, SIGILL);
	}
	free(f, M_TEMP);
	bsdp_fpu_drop(td);

	tf->tf_eip = (register_t)catcher;
	tf->tf_esp = (register_t)fp;
	tf->tf_eflags &= ~(PSL_T | PSL_VM | PSL_D);
	tf->tf_cs = _ucodesel;
	tf->tf_ds = _udatasel;
	tf->tf_es = _udatasel;
	tf->tf_fs = _udatasel;
	tf->tf_ss = _udatasel;
	PROC_LOCK(p);
	mtx_lock(&psp->ps_mtx);
}
#endif

struct nbsd_ucp_args { struct nbsd_ucontext *ucp; };

static int
nbsd_getcontext(struct thread *td, struct nbsd_ucp_args *a)
{
	struct nbsd_ucontext *uc;
	int error;

	uc = malloc(sizeof(*uc), M_TEMP, M_WAITOK | M_ZERO);
	uc->uc_flags = NBSD_UC_SIGMASK | NBSD_UC_FPU;
	nbsd_set_out(&td->td_sigmask, &uc->uc_sigmask);
	uc->uc_stack.ss_sp = td->td_sigstk.ss_sp;
	uc->uc_stack.ss_size = td->td_sigstk.ss_size;
	uc->uc_stack.ss_flags = td->td_sigstk.ss_flags;
	uc->uc_flags |= NBSD_UC_STACK;
	nbsd_getmc(td, uc);
	uc->uc_mcontext.gregs[R_AX] = 0;
	uc->uc_mcontext.gregs[R_FL] &= ~PSL_C;
	error = copyout(uc, a->ucp, sizeof(*uc));
	if (error == 0)
		error = bsdp_fpu_save(td, a->ucp->uc_mcontext.fpregs);
	free(uc, M_TEMP);
	return (error);
}

static int
nbsd_setcontext(struct thread *td, struct nbsd_ucp_args *a)
{
	struct nbsd_ucontext *uc;
	sigset_t set;
	int error;

	uc = malloc(sizeof(*uc), M_TEMP, M_WAITOK);
	if ((error = copyin(a->ucp, uc, sizeof(*uc))) != 0)
		goto out;
	if ((error = nbsd_setmc(td, uc, a->ucp->uc_mcontext.fpregs)) != 0)
		goto out;
	if (uc->uc_flags & NBSD_UC_SETSTACK)
		td->td_sigstk.ss_flags |= SS_ONSTACK;
	if (uc->uc_flags & NBSD_UC_CLRSTACK)
		td->td_sigstk.ss_flags &= ~SS_ONSTACK;
	if (uc->uc_flags & NBSD_UC_SIGMASK) {
		nbsd_set_in(&uc->uc_sigmask, &set);
		kern_sigprocmask(td, SIG_SETMASK, &set, NULL, 0);
	}
	error = EJUSTRETURN;
out:
	free(uc, M_TEMP);
	return (error);
}

/* ---- lwps ---- */

static int
nbsd_lwp_self(struct thread *td, void *a)
{
	td->td_retval[0] = td->td_tid;
	return (0);
}

static int
nbsd_lwp_getprivate(struct thread *td, void *a)
{
	td->td_retval[0] = bsdp_tls(td);
	return (0);
}

struct nbsd_ptr_args { void *ptr; };

static int
nbsd_lwp_setprivate(struct thread *td, struct nbsd_ptr_args *a)
{
	return (cpu_set_user_tls(td, a->ptr, 0));
}

struct nbsd_lwp_create_args { struct nbsd_ucontext *ucp; u_long flags; lwpid_t *new_lwp; };

static int
nbsd_lwp_create(struct thread *td, struct nbsd_lwp_create_args *a)
{
	struct nbsd_proc *np = NP(td->td_proc);
	struct nbsd_ucontext *uc;
	struct thread *newtd;
	struct nbsd_lwp *l;
	sigset_t set;
	lwpid_t id;
	int error;

	uc = malloc(sizeof(*uc), M_TEMP, M_WAITOK);
	if ((error = copyin(a->ucp, uc, sizeof(*uc))) != 0)
		goto out;
	if ((error = bsdp_thread_new(td, NULL, 0, &newtd)) != 0)
		goto out;
	error = nbsd_setmc(newtd, uc, (uc->uc_flags & NBSD_UC_FPU) ?
	    a->ucp->uc_mcontext.fpregs : NULL);
	if (error != 0) {
		/* not linked yet: give it back the way kern_thr_alloc made it */
		thread_free(newtd);
		goto out;
	}
	if (uc->uc_flags & NBSD_UC_SIGMASK) {
		nbsd_set_in(&uc->uc_sigmask, &set);
		SIG_CANTMASK(set);
		newtd->td_sigmask = set;
	}
	id = newtd->td_tid;
	mtx_lock(&np->lock);
	l = nbsd_lwp(np, id, true);
	if (l != NULL && (a->flags & NBSD_LWP_DETACHED))
		l->flags |= NL_DETACHED;
	mtx_unlock(&np->lock);
	if ((error = copyout(&id, a->new_lwp, sizeof(id))) != 0) {
		thread_free(newtd);
		goto out;
	}
	bsdp_thread_run(td, newtd);
out:
	free(uc, M_TEMP);
	return (error);
}

static int
nbsd_lwp_exit(struct thread *td, void *a)
{
	struct nbsd_proc *np = NP(td->td_proc);
	struct nbsd_lwp *l;

	mtx_lock(&np->lock);
	l = nbsd_lwp(np, td->td_tid, true);
	if (l != NULL) {
		if (l->flags & NL_DETACHED) {
			LIST_REMOVE(l, link);
			free(l, M_BSDPERS);
		} else
			l->flags |= NL_ZOMBIE;
	}
	wakeup(np);
	mtx_unlock(&np->lock);
	umtx_thread_exit(td);
	kern_thr_exit(td);
	exit1(td, 0, 0);
	return (0);
}

struct nbsd_lwp_wait_args { long wait_for; lwpid_t *departed; };

static int
nbsd_lwp_wait(struct thread *td, struct nbsd_lwp_wait_args *a)
{
	struct nbsd_proc *np = NP(td->td_proc);
	struct nbsd_lwp *l;
	struct thread *t;
	lwpid_t id;
	int error;

	if (a->wait_for == td->td_tid)
		return (EDEADLK);
	mtx_lock(&np->lock);
	for (;;) {
		LIST_FOREACH(l, &np->lwps, link)
			if ((l->flags & NL_ZOMBIE) &&
			    (a->wait_for == 0 || l->id == a->wait_for))
				break;
		if (l != NULL) {
			id = l->id;
			LIST_REMOVE(l, link);
			free(l, M_BSDPERS);
			mtx_unlock(&np->lock);
			return (a->departed != NULL ?
			    copyout(&id, a->departed, sizeof(id)) : 0);
		}
		if (a->wait_for != 0) {
			l = nbsd_lwp(np, a->wait_for, false);
			if (l != NULL && (l->flags & NL_DETACHED)) {
				mtx_unlock(&np->lock);
				return (EINVAL);
			}
			t = tdfind(a->wait_for, td->td_proc->p_pid);
			if (t == NULL) {
				mtx_unlock(&np->lock);
				return (ESRCH);
			}
			PROC_UNLOCK(td->td_proc);
		}
		error = msleep(np, &np->lock, PCATCH, "lwpwait", 0);
		if (error != 0) {
			mtx_unlock(&np->lock);
			return (EINTR);
		}
	}
}

struct nbsd_lwp_detach_args { long target; };

static int
nbsd_lwp_detach(struct thread *td, struct nbsd_lwp_detach_args *a)
{
	struct nbsd_proc *np = NP(td->td_proc);
	struct nbsd_lwp *l;

	mtx_lock(&np->lock);
	l = nbsd_lwp(np, a->target, true);
	if (l == NULL) {
		mtx_unlock(&np->lock);
		return (ENOMEM);
	}
	if (l->flags & NL_ZOMBIE) {
		LIST_REMOVE(l, link);
		free(l, M_BSDPERS);
	} else
		l->flags |= NL_DETACHED;
	mtx_unlock(&np->lock);
	return (0);
}

static int
nbsd_unpark1(struct thread *td, struct nbsd_proc *np, lwpid_t id, int flag)
{
	struct nbsd_lwp *l;
	struct thread *t;

	mtx_assert(&np->lock, MA_OWNED);
	if ((l = nbsd_lwp(np, id, false)) == NULL) {
		t = tdfind(id, td->td_proc->p_pid);
		if (t == NULL)
			return (ESRCH);
		PROC_UNLOCK(td->td_proc);
		if ((l = nbsd_lwp(np, id, true)) == NULL)
			return (ENOMEM);
	}
	l->flags |= flag;
	wakeup(l);
	return (0);
}

struct nbsd_lwp_park_args { long clock; long flags; struct timespec *ts; long unpark; void *hint; void *unparkhint; };

static int
nbsd_lwp_park(struct thread *td, struct nbsd_lwp_park_args *a)
{
	struct nbsd_proc *np = NP(td->td_proc);
	struct timespec ts, now;
	struct timeval tv;
	struct nbsd_lwp *l;
	int c, error, timo;

	timo = 0;
	if (a->ts != NULL) {
		if ((error = bsdp_ts_in(a->ts, &ts)) != 0)
			return (error);
		if (a->flags & TIMER_ABSTIME) {
			if ((c = nbsd_clock(a->clock)) < 0)
				return (EINVAL);
			kern_clock_gettime(td, c, &now);
			timespecsub(&ts, &now, &ts);
		}
		if (ts.tv_sec < 0 || (ts.tv_sec == 0 && ts.tv_nsec <= 0))
			return (ETIMEDOUT);
		TIMESPEC_TO_TIMEVAL(&tv, &ts);
		timo = tvtohz(&tv);
	}
	mtx_lock(&np->lock);
	if (a->unpark != 0)
		(void)nbsd_unpark1(td, np, a->unpark, NL_UNPARKED);
	if ((l = nbsd_lwp(np, td->td_tid, true)) == NULL) {
		mtx_unlock(&np->lock);
		return (ENOMEM);
	}
	if (l->flags & NL_UNPARKED) {
		l->flags &= ~NL_UNPARKED;
		mtx_unlock(&np->lock);
		return (EALREADY);
	}
	error = 0;
	while ((l->flags & (NL_UNPARKED | NL_WAKEUP)) == 0 && error == 0)
		error = msleep(l, &np->lock, PCATCH, "lwpark", timo);
	if (l->flags & NL_UNPARKED)
		error = 0;
	else if (l->flags & NL_WAKEUP)
		error = EINTR;
	else if (error == EWOULDBLOCK)
		error = ETIMEDOUT;
	else if (error != 0)
		error = EINTR;
	l->flags &= ~(NL_UNPARKED | NL_WAKEUP);
	mtx_unlock(&np->lock);
	return (error);
}

struct nbsd_lwp_unpark_args { long target; void *hint; };

static int
nbsd_lwp_unpark(struct thread *td, struct nbsd_lwp_unpark_args *a)
{
	struct nbsd_proc *np = NP(td->td_proc);
	int error;

	mtx_lock(&np->lock);
	error = nbsd_unpark1(td, np, a->target, NL_UNPARKED);
	mtx_unlock(&np->lock);
	return (error);
}

static int
nbsd_lwp_wakeup(struct thread *td, struct nbsd_lwp_unpark_args *a)
{
	struct nbsd_proc *np = NP(td->td_proc);
	int error;

	mtx_lock(&np->lock);
	error = nbsd_unpark1(td, np, a->target, NL_WAKEUP);
	mtx_unlock(&np->lock);
	return (error);
}

struct nbsd_lwp_unpark_all_args { lwpid_t *targets; size_t n; void *hint; };

#define	NBSD_UNPARK_MAX	1024

static int
nbsd_lwp_unpark_all(struct thread *td, struct nbsd_lwp_unpark_all_args *a)
{
	struct nbsd_proc *np = NP(td->td_proc);
	lwpid_t *ids;
	size_t i;
	int error;

	if (a->targets == NULL) {
		td->td_retval[0] = NBSD_UNPARK_MAX;
		return (0);
	}
	if (a->n > NBSD_UNPARK_MAX)
		return (EINVAL);
	ids = malloc(a->n * sizeof(*ids), M_TEMP, M_WAITOK);
	if ((error = copyin(a->targets, ids, a->n * sizeof(*ids))) == 0) {
		mtx_lock(&np->lock);
		for (i = 0; i < a->n; i++)
			(void)nbsd_unpark1(td, np, ids[i], NL_UNPARKED);
		mtx_unlock(&np->lock);
		td->td_retval[0] = 0;
	}
	free(ids, M_TEMP);
	return (error);
}

struct nbsd_lwp_name_args { long target; char *name; size_t len; };

static int
nbsd_lwp_setname(struct thread *td, struct nbsd_lwp_name_args *a)
{
	struct thr_set_name_args b = {
		.id = a->target == 0 ? td->td_tid : a->target,
		.name = a->name,
	};

	return (sys_thr_set_name(td, &b));
}

static int
nbsd_lwp_getname(struct thread *td, struct nbsd_lwp_name_args *a)
{
	struct thread *t;
	char name[MAXCOMLEN + 1];

	t = tdfind(a->target == 0 ? td->td_tid : a->target,
	    td->td_proc->p_pid);
	if (t == NULL)
		return (ESRCH);
	strlcpy(name, t->td_name, sizeof(name));
	PROC_UNLOCK(td->td_proc);
	if (a->len == 0)
		return (EINVAL);
	name[MIN(a->len - 1, sizeof(name) - 1)] = '\0';
	return (copyout(name, a->name, strlen(name) + 1));
}

/* lwpctl: libpthread wants a word per lwp it can read the cpu from */
struct nbsd_lwp_ctl_args { long features; void **address; };

static int
nbsd_lwp_ctl(struct thread *td, struct nbsd_lwp_ctl_args *a)
{
	struct nbsd_proc *np = NP(td->td_proc);
	struct mmap_req mr = {
		.mr_len = PAGE_SIZE,
		.mr_prot = PROT_READ | PROT_WRITE,
		.mr_flags = MAP_ANON | MAP_PRIVATE,
		.mr_fd = -1,
	};
	vm_offset_t base;
	void *slot;
	int error;

	mtx_lock(&np->lock);
	base = np->ctl;
	mtx_unlock(&np->lock);
	if (base == 0) {
		if ((error = kern_mmap(td, &mr)) != 0)
			return (error);
		base = td->td_retval[0];
		mtx_lock(&np->lock);
		if (np->ctl == 0)
			np->ctl = base;
		else {
			mtx_unlock(&np->lock);
			kern_munmap(td, base, PAGE_SIZE);
			mtx_lock(&np->lock);
			base = np->ctl;
		}
		mtx_unlock(&np->lock);
	}
	mtx_lock(&np->lock);
	if (np->nctl >= PAGE_SIZE / 8) {
		mtx_unlock(&np->lock);
		return (ENOMEM);
	}
	slot = (void *)(base + 8 * np->nctl++);
	mtx_unlock(&np->lock);
	td->td_retval[0] = 0;
	return (copyout(&slot, a->address, sizeof(slot)));
}

/* ---- sockets ---- */

struct nbsd_socket_args { long domain; long type; long proto; };
struct nbsd_socketpair_args { long domain; long type; long proto; int *rsv; };

static int
nbsd_socket(struct thread *td, struct nbsd_socket_args *a)
{
	return (kern_socket(td, nbsd_domain(a->domain),
	    bsdp_flags(nbsd_sockflags, a->type), a->proto));
}

static int
nbsd_socketpair(struct thread *td, struct nbsd_socketpair_args *a)
{
	int sv[2], error;

	error = kern_socketpair(td, nbsd_domain(a->domain),
	    bsdp_flags(nbsd_sockflags, a->type), a->proto, sv);
	if (error != 0)
		return (error);
	if ((error = copyout(sv, a->rsv, sizeof(sv))) != 0) {
		kern_close(td, sv[0]);
		kern_close(td, sv[1]);
	}
	return (error);
}

struct nbsd_bind_args { long s; void *name; long namelen; };

static int
nbsd_bind(struct thread *td, struct nbsd_bind_args *a)
{
	struct sockaddr *sa;
	int error;

	if ((error = bsdp_sa_in(&sa, a->name, a->namelen, NBSD_AF_INET6)) != 0)
		return (error);
	error = kern_bindat(td, AT_FDCWD, a->s, sa);
	free(sa, M_SONAME);
	return (error);
}

static int
nbsd_connect(struct thread *td, struct nbsd_bind_args *a)
{
	struct sockaddr *sa;
	int error;

	if ((error = bsdp_sa_in(&sa, a->name, a->namelen, NBSD_AF_INET6)) != 0)
		return (error);
	error = kern_connectat(td, AT_FDCWD, a->s, sa);
	free(sa, M_SONAME);
	return (error);
}

struct nbsd_paccept_args { long s; void *name; socklen_t *anamelen; struct nbsd_sigset *mask; long flags; };

static int
nbsd_paccept(struct thread *td, struct nbsd_paccept_args *a)
{
	struct accept4_args b = {
		.s = a->s, .name = a->name, .anamelen = a->anamelen,
		.flags = bsdp_flags(nbsd_sockflags, a->flags),
	};
	int error;

	if ((error = sys_accept4(td, &b)) == 0)
		bsdp_sa_out(a->name, NBSD_AF_INET6);
	return (error);
}

static int
nbsd_accept(struct thread *td, struct nbsd_paccept_args *a)
{
	struct nbsd_paccept_args b = { a->s, a->name, a->anamelen, NULL, 0 };

	return (nbsd_paccept(td, &b));
}

struct nbsd_getname_args { long s; void *asa; socklen_t *alen; };

static int
nbsd_getsockname(struct thread *td, struct nbsd_getname_args *a)
{
	struct getsockname_args b = { .fdes = a->s, .asa = a->asa, .alen = a->alen };
	int error;

	if ((error = sys_getsockname(td, &b)) == 0)
		bsdp_sa_out(a->asa, NBSD_AF_INET6);
	return (error);
}

static int
nbsd_getpeername(struct thread *td, struct nbsd_getname_args *a)
{
	struct getpeername_args b = { .fdes = a->s, .asa = a->asa, .alen = a->alen };
	int error;

	if ((error = sys_getpeername(td, &b)) == 0)
		bsdp_sa_out(a->asa, NBSD_AF_INET6);
	return (error);
}

struct nbsd_sendto_args { long s; void *buf; size_t len; long flags; void *to; long tolen; };

static int
nbsd_sendto(struct thread *td, struct nbsd_sendto_args *a)
{
	struct msghdr msg;
	struct iovec iov;
	struct sockaddr *sa = NULL;
	int error;

	if (a->to != NULL &&
	    (error = bsdp_sa_in(&sa, a->to, a->tolen, NBSD_AF_INET6)) != 0)
		return (error);
	bzero(&msg, sizeof(msg));
	msg.msg_name = sa;
	msg.msg_namelen = sa != NULL ? sa->sa_len : 0;
	msg.msg_iov = &iov;
	msg.msg_iovlen = 1;
	iov.iov_base = a->buf;
	iov.iov_len = a->len;
	error = kern_sendit(td, a->s, &msg, a->flags, NULL, UIO_USERSPACE);
	free(sa, M_SONAME);
	return (error);
}

struct nbsd_recvfrom_args { long s; void *buf; size_t len; long flags; void *from; socklen_t *fromlenaddr; };

static int
nbsd_recvfrom(struct thread *td, struct nbsd_recvfrom_args *a)
{
	struct recvfrom_args b = {
		.s = a->s, .buf = a->buf, .len = a->len, .flags = a->flags,
		.from = a->from, .fromlenaddr = a->fromlenaddr,
	};
	int error;

	if ((error = sys_recvfrom(td, &b)) == 0)
		bsdp_sa_out(a->from, NBSD_AF_INET6);
	return (error);
}

struct nbsd_msg_args { long s; struct msghdr *msg; long flags; };

static int
nbsd_sendmsg(struct thread *td, struct nbsd_msg_args *a)
{
	struct msghdr msg;
	struct iovec *iov;
	struct sockaddr *sa = NULL;
	struct mbuf *control = NULL;
	int error;

	if ((error = copyin(a->msg, &msg, sizeof(msg))) != 0)
		return (error);
	if ((error = copyiniov(msg.msg_iov, msg.msg_iovlen, &iov,
	    EMSGSIZE)) != 0)
		return (error);
	msg.msg_iov = iov;
	if (msg.msg_name != NULL && (error = bsdp_sa_in(&sa, msg.msg_name,
	    msg.msg_namelen, NBSD_AF_INET6)) != 0)
		goto out;
	msg.msg_name = sa;
	if (msg.msg_control != NULL && msg.msg_controllen != 0 &&
	    (error = bsdp_control(&control, msg.msg_control,
	    msg.msg_controllen)) != 0)
		goto out;
	error = kern_sendit(td, a->s, &msg, a->flags, control, UIO_USERSPACE);
out:
	free(sa, M_SONAME);
	free(iov, M_IOV);
	return (error);
}

static int
nbsd_recvmsg(struct thread *td, struct nbsd_msg_args *a)
{
	struct recvmsg_args b = { .s = a->s, .msg = a->msg, .flags = a->flags };
	struct msghdr msg;
	int error;

	if ((error = sys_recvmsg(td, &b)) != 0)
		return (error);
	if (copyin(a->msg, &msg, sizeof(msg)) == 0)
		bsdp_sa_out(msg.msg_name, NBSD_AF_INET6);
	return (0);
}

struct nbsd_sockopt_args { long s; long level; long name; void *val; void *avalsize; };

static int
nbsd_setsockopt(struct thread *td, struct nbsd_sockopt_args *a)
{
	struct setsockopt_args b = {
		.s = a->s, .level = a->level, .name = a->name, .val = a->val,
		.valsize = (int)(intptr_t)a->avalsize,
	};
	struct timeval tv;
	int error;

	if (a->level == SOL_SOCKET && (a->name == SO_SNDTIMEO ||
	    a->name == SO_RCVTIMEO)) {
		if ((error = bsdp_tv_in(a->val, &tv)) != 0)
			return (error);
		return (kern_setsockopt(td, a->s, a->level, a->name, &tv,
		    UIO_SYSSPACE, sizeof(tv)));
	}
	if (a->level == SOL_SOCKET && a->name == 0x0800)	/* SO_NOSIGPIPE */
		b.name = SO_NOSIGPIPE;
	return (sys_setsockopt(td, &b));
}

static int
nbsd_getsockopt(struct thread *td, struct nbsd_sockopt_args *a)
{
	struct getsockopt_args b = {
		.s = a->s, .level = a->level, .name = a->name, .val = a->val,
		.avalsize = a->avalsize,
	};
	if (a->level == SOL_SOCKET && (a->name == SO_SNDTIMEO ||
	    a->name == SO_RCVTIMEO)) {
		struct timeval tv;
		socklen_t tl = sizeof(tv);
		int e;

		if ((e = kern_getsockopt(td, a->s, a->level, a->name, &tv,
		    UIO_SYSSPACE, &tl)) != 0)
			return (e);
		tl = sizeof(struct bsdp_tv);
		if ((e = bsdp_tv_out(&tv, a->val)) != 0)
			return (e);
		return (copyout(&tl, a->avalsize, sizeof(tl)));
	}

	if (a->level == SOL_SOCKET && a->name == 0x0800)
		b.name = SO_NOSIGPIPE;
	return (sys_getsockopt(td, &b));
}

/* ---- kevent: their filters count up from 0 ---- */

struct nbsd_kevent_args { long fd; struct nbsd_kevent *changelist; size_t nchanges; struct nbsd_kevent *eventlist; size_t nevents; struct timespec *timeout; };

static const short nbsd_filters[] = {
	EVFILT_READ, EVFILT_WRITE, EVFILT_AIO, EVFILT_VNODE, EVFILT_PROC,
	EVFILT_SIGNAL, EVFILT_TIMER, EVFILT_FS, EVFILT_USER, EVFILT_EMPTY,
};

static int
nbsd_kev_in(void *arg, struct kevent *kevp, int count)
{
	struct nbsd_kevent_args *a = arg;
	struct nbsd_kevent o;
	int error, i;

	for (i = 0; i < count; i++) {
		if ((error = copyin(a->changelist++, &o, sizeof(o))) != 0)
			return (error);
		bzero(&kevp[i], sizeof(kevp[i]));
		kevp[i].ident = o.ident;
		kevp[i].filter = o.filter < nitems(nbsd_filters) ?
		    nbsd_filters[o.filter] : EVFILT_SYSCOUNT;
		kevp[i].flags = o.flags;
		kevp[i].fflags = o.fflags;
		kevp[i].data = o.data;
		kevp[i].udata = o.udata;
		if (kevp[i].filter == EVFILT_SIGNAL)
			kevp[i].ident = nbsd_sig(o.ident);
		memcpy(kevp[i].ext, o.ext, sizeof(o.ext));
	}
	return (0);
}

static int
nbsd_kev_out(void *arg, struct kevent *kevp, int count)
{
	struct nbsd_kevent_args *a = arg;
	struct nbsd_kevent o;
	u_int f;
	int error, i;

	for (i = 0; i < count; i++) {
		bzero(&o, sizeof(o));
		o.ident = kevp[i].ident;
		for (f = 0; f < nitems(nbsd_filters); f++)
			if (nbsd_filters[f] == kevp[i].filter)
				break;
		o.filter = f;
		o.flags = kevp[i].flags;
		o.fflags = kevp[i].fflags;
		o.data = kevp[i].data;
		o.udata = kevp[i].udata;
		if (kevp[i].filter == EVFILT_SIGNAL)
			o.ident = nbsd_unsig(kevp[i].ident);
		memcpy(o.ext, kevp[i].ext, sizeof(o.ext));
		if ((error = copyout(&o, a->eventlist++, sizeof(o))) != 0)
			return (error);
	}
	return (0);
}

static int
nbsd_kevent(struct thread *td, struct nbsd_kevent_args *a)
{
	struct kevent_copyops k_ops = {
		.arg = a,
		.k_copyout = nbsd_kev_out,
		.k_copyin = nbsd_kev_in,
		.kevent_size = sizeof(struct nbsd_kevent),
	};
	struct timespec ts, *tsp = NULL;
	int error;

	if (a->nchanges > INT_MAX || a->nevents > INT_MAX)
		return (EINVAL);
	if (a->timeout != NULL) {
		if ((error = bsdp_ts_in(a->timeout, &ts)) != 0)
			return (error);
		tsp = &ts;
	}
	return (kern_kevent(td, a->fd, a->nchanges, a->nevents, &k_ops, tsp));
}

struct nbsd_kqueue1_args { long flags; };

static int
nbsd_kqueue1(struct thread *td, struct nbsd_kqueue1_args *a)
{
	int f = bsdp_flags(nbsd_oflags, a->flags);

	return (kern_kqueue(td, (f & O_CLOEXEC) ? O_CLOEXEC : 0, false, NULL));
}

struct nbsd_getrandom_args { void *buf; size_t len; long flags; };

static int
nbsd_getrandom(struct thread *td, struct nbsd_getrandom_args *a)
{
	struct getrandom_args b = { .buf = a->buf, .buflen = a->len };

	/* GRND_NONBLOCK 1 and GRND_RANDOM 2 match after the swap */
	b.flags = ((a->flags & 1) ? GRND_NONBLOCK : 0) |
	    ((a->flags & 2) ? GRND_RANDOM : 0);
	return (sys_getrandom(td, &b));
}

static const short nbsd_pc[] = {
	[1] = _PC_LINK_MAX, _PC_MAX_CANON, _PC_MAX_INPUT, _PC_NAME_MAX,
	_PC_PATH_MAX, _PC_PIPE_BUF, _PC_CHOWN_RESTRICTED, _PC_NO_TRUNC,
	_PC_VDISABLE, _PC_SYNC_IO, _PC_FILESIZEBITS, _PC_SYMLINK_MAX,
	BSDP_PC_ONE, _PC_ACL_EXTENDED, _PC_MIN_HOLE_SIZE, _PC_ACL_PATH_MAX,
	_PC_ACL_NFS4,
};

struct nbsd_pathconf_args { char *path; long name; };
struct nbsd_fpathconf_args { long fd; long name; };

static int
nbsd_pathconf(struct thread *td, struct nbsd_pathconf_args *a)
{
	return (bsdp_pathconf(td, nbsd_pc, nitems(nbsd_pc), a->path, -1,
	    a->name, 0));
}

static int
nbsd_lpathconf(struct thread *td, struct nbsd_pathconf_args *a)
{
	return (bsdp_pathconf(td, nbsd_pc, nitems(nbsd_pc), a->path, -1,
	    a->name, 1));
}

static int
nbsd_fpathconf(struct thread *td, struct nbsd_fpathconf_args *a)
{
	return (bsdp_pathconf(td, nbsd_pc, nitems(nbsd_pc), NULL, a->fd,
	    a->name, 0));
}

/* ---- posix_spawn: a stopped child, sent through a trampoline to nbsd_spawn_child ---- */

#define	NBSD_SPAWN_CHILD	NBSD_SYS_MAXSYSCALL	/* ours, not NetBSD's */
#define	NBSD_FAE_MAX		1024

struct nbsd_fae {
	int	action;
	int	fildes;
	union {
		struct {
			char	*path;
			int	oflag;
			uint32_t mode;
		} open;
		int	newfildes;
		char	*dir;
	} u;
};
#ifdef __amd64__
CTASSERT(sizeof(struct nbsd_fae) == 24);
#endif

struct nbsd_fa {
	u_int	size;
	u_int	len;
	struct nbsd_fae *fae;
};

struct nbsd_spawnattr {
	short	flags;
	int	pgroup;
	int	schedparam;
	int	schedpolicy;
	struct nbsd_sigset sigdefault;
	struct nbsd_sigset sigmask;
};
CTASSERT(sizeof(struct nbsd_spawnattr) == 48);

struct nbsd_spawn {
	struct mtx lock;
	u_int	refs;
	int	done;
	int	error;
	int	hasattr;
	struct nbsd_spawnattr attr;
	u_int	nfae;
	struct nbsd_fae *fae;
	char	*path;
	char	**argv;
	char	**envp;
};

/* mov $NBSD_SPAWN_CHILD,%eax; syscall (int $0x80 on i386); hlt */
static const char nbsd_spawncode[] = {
	0xb8, NBSD_SPAWN_CHILD & 0xff, (NBSD_SPAWN_CHILD >> 8) & 0xff, 0, 0,
#ifdef __amd64__
	0x0f, 0x05,
#else
	0xcd, 0x80,
#endif
	0xf4,
};

static void
nbsd_spawn_rele(struct nbsd_spawn *s)
{
	if (refcount_release(&s->refs)) {
		mtx_destroy(&s->lock);
		free(s->fae, M_BSDPERS);
		free(s, M_BSDPERS);
	}
}

static void
nbsd_spawn_done(struct nbsd_spawn *s, int error)
{
	mtx_lock(&s->lock);
	s->error = error;
	s->done = 1;
	wakeup(s);
	mtx_unlock(&s->lock);
	nbsd_spawn_rele(s);
}

static int
nbsd_spawn_actions(struct thread *td, struct nbsd_spawn *s)
{
	struct nbsd_spawnattr *sa = &s->attr;
	struct nbsd_fae *f;
	struct sigaction dfl;
	sigset_t set;
	u_int i;
	int error, fd, sig;

	for (i = 0; i < s->nfae; i++) {
		f = &s->fae[i];
		switch (f->action) {
		case 0:		/* FAE_OPEN */
			error = kern_openat(td, AT_FDCWD, f->u.open.path,
			    UIO_USERSPACE, bsdp_flags(nbsd_oflags,
			    f->u.open.oflag), f->u.open.mode);
			if (error != 0)
				return (error);
			fd = td->td_retval[0];
			if (fd != f->fildes) {
				error = kern_dup(td, FDDUP_FIXED, 0, fd,
				    f->fildes);
				kern_close(td, fd);
				if (error != 0)
					return (error);
			}
			break;
		case 1:		/* FAE_DUP2 */
			if (f->fildes == f->u.newfildes)
				error = kern_fcntl_freebsd(td, f->fildes,
				    F_SETFD, 0);
			else
				error = kern_dup(td, FDDUP_FIXED, 0, f->fildes,
				    f->u.newfildes);
			if (error != 0)
				return (error);
			break;
		case 2:		/* FAE_CLOSE */
			(void)kern_close(td, f->fildes);
			break;
		case 3:		/* FAE_CHDIR */
			if ((error = kern_chdir(td, f->u.dir, UIO_USERSPACE)) != 0)
				return (error);
			break;
		case 4: {	/* FAE_FCHDIR */
			struct fchdir_args b = { .fd = f->fildes };

			if ((error = sys_fchdir(td, &b)) != 0)
				return (error);
			break;
		}
		default:
			return (EINVAL);
		}
	}
	if (!s->hasattr)
		return (0);
	if (sa->flags & 0x01) {		/* POSIX_SPAWN_RESETIDS */
		struct seteuid_args u = { .euid = td->td_ucred->cr_ruid };
		struct setegid_args g = { .egid = td->td_ucred->cr_rgid };

		if ((error = sys_setegid(td, &g)) != 0 ||
		    (error = sys_seteuid(td, &u)) != 0)
			return (error);
	}
	if (sa->flags & 0x02) {		/* POSIX_SPAWN_SETPGROUP */
		struct setpgid_args b = { .pid = 0, .pgid = sa->pgroup };

		if ((error = sys_setpgid(td, &b)) != 0)
			return (error);
	}
	if (sa->flags & 0x10) {		/* POSIX_SPAWN_SETSIGDEF */
		nbsd_set_in(&sa->sigdefault, &set);
		bzero(&dfl, sizeof(dfl));
		dfl.sa_handler = SIG_DFL;
		for (sig = 1; sig < _SIG_MAXSIG; sig++)
			if (SIGISMEMBER(set, sig) && sig != SIGKILL &&
			    sig != SIGSTOP)
				(void)kern_sigaction(td, sig, &dfl, NULL, 0);
	}
	if (sa->flags & 0x20) {		/* POSIX_SPAWN_SETSIGMASK */
		nbsd_set_in(&sa->sigmask, &set);
		kern_sigprocmask(td, SIG_SETMASK, &set, NULL, 0);
	}
	return (0);
}

static int
nbsd_spawn_child(struct thread *td, void *a)
{
	struct nbsd_proc *np = NP(td->td_proc);
	struct nbsd_spawn *s;
	int error;

	if (np == NULL || (s = np->spawn) == NULL)
		return (ENOSYS);
	np->spawn = NULL;
	if ((error = nbsd_spawn_actions(td, s)) == 0) {
		struct execve_args b = { .fname = s->path, .argv = s->argv,
		    .envv = s->envp };

		error = sys_execve(td, &b);
		if (error == EJUSTRETURN || error == 0) {
			nbsd_spawn_done(s, 0);
			return (EJUSTRETURN);
		}
	}
	nbsd_spawn_done(s, error);
	exit1(td, 127, 0);
	return (0);
}

struct nbsd_posix_spawn_args { int *pid; char *path; struct nbsd_fa *fa; struct nbsd_spawnattr *attr; char **argv; char **envp; };

static int
nbsd_posix_spawn(struct thread *td, struct nbsd_posix_spawn_args *a)
{
	struct nbsd_proc *np = NP(td->td_proc);
	struct fork_req fr;
	struct nbsd_spawn *s;
	struct nbsd_fa fa;
	struct proc *p2;
	struct thread *td2;
	vm_offset_t code;
	int error, pid, st;

	s = malloc(sizeof(*s), M_BSDPERS, M_WAITOK | M_ZERO);
	mtx_init(&s->lock, "nbsdspawn", NULL, MTX_DEF);
	refcount_init(&s->refs, 1);
	s->path = a->path;
	s->argv = a->argv;
	s->envp = a->envp;
	error = 0;
	if (a->attr != NULL) {
		if ((error = copyin(a->attr, &s->attr, sizeof(s->attr))) != 0)
			goto out;
		s->hasattr = 1;
	}
	if (a->fa != NULL) {
		if ((error = copyin(a->fa, &fa, sizeof(fa))) != 0)
			goto out;
		if (fa.len > NBSD_FAE_MAX) {
			error = EINVAL;
			goto out;
		}
		s->nfae = fa.len;
		s->fae = malloc(fa.len * sizeof(*s->fae) + 1, M_BSDPERS,
		    M_WAITOK);
		if ((error = copyin(fa.fae, s->fae,
		    fa.len * sizeof(*s->fae))) != 0)
			goto out;
	}
	mtx_lock(&np->lock);
	code = np->spawncode;
	mtx_unlock(&np->lock);
	if (code == 0) {
		if ((error = bsdp_map_code(td->td_proc, nbsd_spawncode,
		    sizeof(nbsd_spawncode), &code)) != 0)
			goto out;
		mtx_lock(&np->lock);
		np->spawncode = code;
		mtx_unlock(&np->lock);
	}

	bzero(&fr, sizeof(fr));
	fr.fr_flags = RFFDG | RFPROC | RFSTOPPED;
	fr.fr_procp = &p2;
	if ((error = fork1(td, &fr)) != 0)
		goto out;
	pid = p2->p_pid;
	td2 = FIRST_THREAD_IN_PROC(p2);
	BSDP_PC(td2->td_frame) = code;
	refcount_acquire(&s->refs);
	NP(p2)->spawn = s;
	thread_lock(td2);
	TD_SET_CAN_RUN(td2);
	sched_add(td2, SRQ_BORING);

	mtx_lock(&s->lock);
	while (!s->done)
		msleep(s, &s->lock, 0, "nbspawn", 0);
	error = s->error;
	mtx_unlock(&s->lock);
	if (error != 0)
		(void)kern_wait(td, pid, &st, 0, NULL);
	else if (a->pid != NULL)
		error = copyout(&pid, a->pid, sizeof(pid));
out:
	nbsd_spawn_rele(s);
	/* NOERR: the error is the return value */
	td->td_retval[0] = error;
	return (0);
}

/* ---- epoll, on kqueue ---- */

struct nbsd_epoll_event {
	uint32_t events;
	uint64_t data;
};
#ifdef __amd64__
CTASSERT(sizeof(struct nbsd_epoll_event) == 16);
#endif

#define	NEP_IN		0x0001
#define	NEP_PRI		0x0002
#define	NEP_OUT		0x0004
#define	NEP_ERR		0x0008
#define	NEP_HUP		0x0010
#define	NEP_RDNORM	0x0040
#define	NEP_WRNORM	0x0100
#define	NEP_RDHUP	0x2000
#define	NEP_ONESHOT	0x40000000
#define	NEP_ET		0x80000000

struct nbsd_kk {
	struct kevent *in;
	struct kevent *out;
};

static int
nbsd_kk_in(void *arg, struct kevent *kevp, int count)
{
	struct nbsd_kk *k = arg;

	memcpy(kevp, k->in, count * sizeof(*kevp));
	k->in += count;
	return (0);
}

static int
nbsd_kk_out(void *arg, struct kevent *kevp, int count)
{
	struct nbsd_kk *k = arg;

	memcpy(k->out, kevp, count * sizeof(*kevp));
	k->out += count;
	return (0);
}

static int
nbsd_kev_k(struct thread *td, int fd, struct kevent *in, int nin,
    struct kevent *out, int nout, struct timespec *ts)
{
	struct nbsd_kk k = { in, out };
	struct kevent_copyops ops = {
		.arg = &k, .k_copyin = nbsd_kk_in, .k_copyout = nbsd_kk_out,
		.kevent_size = sizeof(struct kevent),
	};

	return (kern_kevent(td, fd, nin, nout, &ops, ts));
}

struct nbsd_epoll_create1_args { long flags; };

static int
nbsd_epoll_create1(struct thread *td, struct nbsd_epoll_create1_args *a)
{
	int f = bsdp_flags(nbsd_oflags, a->flags);

	if (f & ~O_CLOEXEC)
		return (EINVAL);
	return (kern_kqueue(td, f & O_CLOEXEC, false, NULL));
}

struct nbsd_epoll_ctl_args { long epfd; long op; long fd; struct nbsd_epoll_event *ev; };

static int
nbsd_epoll_ctl(struct thread *td, struct nbsd_epoll_ctl_args *a)
{
	struct nbsd_epoll_event ev;
	struct kevent kev[2];
	u_short fl;
	int error, n;

	if (a->op == 2) {		/* EPOLL_CTL_DEL */
		EV_SET(&kev[0], a->fd, EVFILT_READ, EV_DELETE, 0, 0, NULL);
		EV_SET(&kev[1], a->fd, EVFILT_WRITE, EV_DELETE, 0, 0, NULL);
		(void)nbsd_kev_k(td, a->epfd, &kev[0], 1, NULL, 0, NULL);
		(void)nbsd_kev_k(td, a->epfd, &kev[1], 1, NULL, 0, NULL);
		td->td_retval[0] = 0;
		return (0);
	}
	if (a->op != 1 && a->op != 3)
		return (EINVAL);
	if ((error = copyin(a->ev, &ev, sizeof(ev))) != 0)
		return (error);
	if (a->op == 3) {		/* EPOLL_CTL_MOD: start over */
		struct nbsd_epoll_ctl_args d = { a->epfd, 2, a->fd, NULL };

		nbsd_epoll_ctl(td, &d);
	}
	fl = EV_ADD | EV_ENABLE;
	if (ev.events & NEP_ET)
		fl |= EV_CLEAR;
	if (ev.events & NEP_ONESHOT)
		fl |= EV_ONESHOT;
	n = 0;
	/* data is 64-bit even where udata is not: it rides in ext[2] */
	if ((ev.events & (NEP_IN | NEP_RDNORM | NEP_PRI | NEP_RDHUP)) ||
	    !(ev.events & (NEP_OUT | NEP_WRNORM))) {
		EV_SET(&kev[n], a->fd, EVFILT_READ, fl, 0, 0, NULL);
		kev[n++].ext[2] = ev.data;
	}
	if (ev.events & (NEP_OUT | NEP_WRNORM)) {
		EV_SET(&kev[n], a->fd, EVFILT_WRITE, fl, 0, 0, NULL);
		kev[n++].ext[2] = ev.data;
	}
	error = nbsd_kev_k(td, a->epfd, kev, n, NULL, 0, NULL);
	td->td_retval[0] = 0;
	return (error);
}

struct nbsd_epoll_pwait2_args { long epfd; struct nbsd_epoll_event *events; long maxevents; struct timespec *timeout; struct nbsd_sigset *mask; };

static int
nbsd_epoll_pwait2(struct thread *td, struct nbsd_epoll_pwait2_args *a)
{
	struct nbsd_epoll_event *ev;
	struct kevent *kev;
	struct timespec ts, *tsp = NULL;
	struct nbsd_sigset m;
	sigset_t set, oset;
	int error, i, n, masked = 0;

	if (a->maxevents <= 0 || a->maxevents > 4 * 1024 * 1024)
		return (EINVAL);
	if (a->timeout != NULL) {
		if ((error = bsdp_ts_in(a->timeout, &ts)) != 0)
			return (error);
		tsp = &ts;
	}
	if (a->mask != NULL) {
		if ((error = copyin(a->mask, &m, sizeof(m))) != 0)
			return (error);
		nbsd_set_in(&m, &set);
		kern_sigprocmask(td, SIG_SETMASK, &set, &oset, 0);
		masked = 1;
	}
	n = MIN(a->maxevents, 1024);
	kev = malloc(n * sizeof(*kev), M_TEMP, M_WAITOK | M_ZERO);
	ev = malloc(n * sizeof(*ev), M_TEMP, M_WAITOK | M_ZERO);
	error = nbsd_kev_k(td, a->epfd, NULL, 0, kev, n, tsp);
	n = error == 0 ? td->td_retval[0] : 0;
	for (i = 0; i < n; i++) {
		ev[i].data = kev[i].ext[2];
		if (kev[i].filter == EVFILT_READ)
			ev[i].events |= NEP_IN | NEP_RDNORM;
		else if (kev[i].filter == EVFILT_WRITE)
			ev[i].events |= NEP_OUT | NEP_WRNORM;
		if (kev[i].flags & EV_EOF)
			ev[i].events |= NEP_HUP | NEP_RDHUP;
		if (kev[i].flags & EV_ERROR)
			ev[i].events |= NEP_ERR;
	}
	if (error == 0 && n > 0)
		error = copyout(ev, a->events, n * sizeof(*ev));
	if (masked) {
		/* put the mask back once a caught signal has run */
		td->td_oldsigmask = oset;
		td->td_pflags |= TDP_OLDMASK;
		ast_sched(td, TDA_SIGSUSPEND);
	}
	free(kev, M_TEMP);
	free(ev, M_TEMP);
	if (error == 0)
		td->td_retval[0] = n;
	return (error);
}

/* ---- memfd and semtimedop ---- */

struct nbsd_memfd_args { char *name; u_long flags; };

static int
nbsd_memfd_create(struct thread *td, struct nbsd_memfd_args *a)
{
	char name[64];
	int error, shm;

	if (a->flags & ~0x7UL)
		return (EINVAL);
	if ((error = copyinstr(a->name, name, sizeof(name), NULL)) != 0)
		return (error);
	shm = SHM_GROW_ON_WRITE;
	if (a->flags & 0x2)		/* MFD_ALLOW_SEALING */
		shm |= SHM_ALLOW_SEALING;
	return (kern_shm_open2(td, SHM_ANON, O_RDWR | O_CREAT |
	    ((a->flags & 0x1) ? O_CLOEXEC : 0), 0, shm, NULL, name, NULL));
}

struct nbsd_semtimedop_args { long semid; void *sops; size_t nsops; struct timespec *timeout; };

static int
nbsd_semtimedop(struct thread *td, struct nbsd_semtimedop_args *a)
{
	struct timespec ts;
	int error;

	if (a->timeout == NULL)
		return (kern_semop(td, a->semid, a->sops, a->nsops, NULL));
	if ((error = bsdp_ts_in(a->timeout, &ts)) != 0)
		return (error);
	return (kern_semop(td, a->semid, a->sops, a->nsops, &ts));
}

#define	E(n, f, c)	[NBSD_SYS_##n] = BSDP_E(n, f, c)

static struct sysent nbsd_sysent[NBSD_SYS_MAXSYSCALL + 1] = {
	E(exit, sys__exit, 1),
	E(fork, sys_fork, 0),
	E(read, sys_read, 3),
	E(write, sys_write, 3),
	E(open, nbsd_open, 3),
	E(close, sys_close, 1),
	E(link, sys_link, 2),
	E(unlink, sys_unlink, 1),
	E(chdir, sys_chdir, 1),
	E(fchdir, sys_fchdir, 1),
	E(chmod, sys_chmod, 2),
	E(chown, sys_chown, 3),
	E(getpid, nbsd_getpid, 0),
	E(unmount, sys_unmount, 2),
	E(setuid, sys_setuid, 1),
	E(getuid, nbsd_getuid, 0),
	E(geteuid, sys_geteuid, 0),
	E(recvmsg, nbsd_recvmsg, 3),
	E(sendmsg, nbsd_sendmsg, 3),
	E(recvfrom, nbsd_recvfrom, 6),
	E(accept, nbsd_accept, 3),
	E(getpeername, nbsd_getpeername, 3),
	E(getsockname, nbsd_getsockname, 3),
	E(access, sys_access, 2),
	E(chflags, sys_chflags, 2),
	E(fchflags, sys_fchflags, 2),
	E(sync, sys_sync, 0),
	E(kill, nbsd_kill, 2),
	E(getppid, sys_getppid, 0),
	E(dup, sys_dup, 1),
	E(pipe, nbsd_pipe, 0),
	E(getegid, sys_getegid, 0),
	E(getgid, nbsd_getgid, 0),
	E(__getlogin, sys_getlogin, 2),
	E(__setlogin, sys_setlogin, 1),
	E(acct, sys_acct, 1),
	E(ioctl, sys_ioctl, 3),
	E(revoke, sys_revoke, 1),
	E(symlink, sys_symlink, 2),
	E(readlink, sys_readlink, 3),
	E(execve, sys_execve, 3),
	E(umask, sys_umask, 1),
	E(chroot, sys_chroot, 1),
	E(munmap, sys_munmap, 2),
	E(mprotect, sys_mprotect, 3),
	E(madvise, sys_madvise, 3),
	E(minherit, nbsd_minherit, 3),
	E(mincore, sys_mincore, 3),
	E(getgroups, sys_getgroups, 2),
	E(setgroups, sys_setgroups, 2),
	E(getpgrp, sys_getpgrp, 0),
	E(setpgid, sys_setpgid, 2),
	E(dup2, sys_dup2, 2),
	E(fcntl, nbsd_fcntl, 3),
	E(fsync, sys_fsync, 1),
	E(setpriority, sys_setpriority, 3),
	E(connect, nbsd_connect, 3),
	E(getpriority, sys_getpriority, 2),
	E(bind, nbsd_bind, 3),
	E(setsockopt, nbsd_setsockopt, 5),
	E(listen, sys_listen, 2),
	E(getsockopt, nbsd_getsockopt, 5),
	E(readv, sys_readv, 3),
	E(writev, sys_writev, 3),
	E(fchown, sys_fchown, 3),
	E(fchmod, sys_fchmod, 2),
	E(setreuid, sys_setreuid, 2),
	E(setregid, sys_setregid, 2),
	E(rename, sys_rename, 2),
	E(flock, sys_flock, 2),
	E(mkfifo, sys_mkfifo, 2),
	E(sendto, nbsd_sendto, 6),
	E(shutdown, sys_shutdown, 2),
	E(socketpair, nbsd_socketpair, 4),
	E(mkdir, sys_mkdir, 2),
	E(rmdir, sys_rmdir, 1),
	E(setsid, sys_setsid, 0),
	E(getrandom, nbsd_getrandom, 3),
	E(setgid, sys_setgid, 1),
	E(setegid, sys_setegid, 1),
	E(seteuid, sys_seteuid, 1),
	E(pathconf, nbsd_pathconf, 2),
	E(fpathconf, nbsd_fpathconf, 2),
	E(lpathconf, nbsd_lpathconf, 2),
	E(getrlimit, sys_getrlimit, 2),
	E(setrlimit, sys_setrlimit, 2),
	E(mmap, nbsd_mmap, BSDP_SLOTS(7, 1)),
	E(lseek, nbsd_lseek, BSDP_SLOTS(4, 1)),
	E(truncate, nbsd_truncate, BSDP_SLOTS(3, 1)),
	E(ftruncate, nbsd_ftruncate, BSDP_SLOTS(3, 1)),
	E(__sysctl, nbsd_sysctl, 6),
	E(mlock, sys_mlock, 2),
	E(munlock, sys_munlock, 2),
	E(getpgid, sys_getpgid, 1),
	E(reboot, bsdp_nbsd_reboot, 2),
	E(poll, sys_poll, 3),
	E(fdatasync, sys_fdatasync, 1),
	E(mlockall, sys_mlockall, 1),
	E(munlockall, sys_munlockall, 0),
	E(pread, nbsd_pread, BSDP_SLOTS(5, 1)),
	E(pwrite, nbsd_pwrite, BSDP_SLOTS(5, 1)),
	E(lchown, sys_lchown, 3),
	E(__posix_rename, sys_rename, 2),
	E(__sigaltstack14, sys_sigaltstack, 2),
	E(__vfork14, sys_vfork, 0),
	E(__msync13, sys_msync, 3),
	E(__sigpending14, nbsd_sigpending, 1),
	E(__sigprocmask14, nbsd_sigprocmask, 3),
	E(__sigsuspend14, nbsd_sigsuspend, 1),
	E(preadv, nbsd_preadv, BSDP_SLOTS(5, 1)),
	E(pwritev, nbsd_pwritev, BSDP_SLOTS(5, 1)),
	E(__getcwd, sys___getcwd, 2),
	E(fchroot, bsdp_enosys, 1),
	E(getsid, sys_getsid, 1),
	E(issetugid, sys_issetugid, 0),
	E(getcontext, nbsd_getcontext, 1),
	E(setcontext, nbsd_setcontext, 1),
	E(_lwp_create, nbsd_lwp_create, 3),
	E(_lwp_exit, nbsd_lwp_exit, 0),
	E(_lwp_self, nbsd_lwp_self, 0),
	E(_lwp_wait, nbsd_lwp_wait, 2),
	E(_lwp_wakeup, nbsd_lwp_wakeup, 1),
	E(_lwp_getprivate, nbsd_lwp_getprivate, 0),
	E(_lwp_setprivate, nbsd_lwp_setprivate, 1),
	E(_lwp_kill, nbsd_lwp_kill, 2),
	E(_lwp_detach, nbsd_lwp_detach, 1),
	E(_lwp_unpark, nbsd_lwp_unpark, 2),
	E(_lwp_unpark_all, nbsd_lwp_unpark_all, 3),
	E(_lwp_setname, nbsd_lwp_setname, 2),
	E(_lwp_getname, nbsd_lwp_getname, 3),
	E(_lwp_ctl, nbsd_lwp_ctl, 2),
	E(__sigaction_sigtramp, nbsd_sigaction, 5),
	E(sched_yield, sys_sched_yield, 0),
	E(rasctl, bsdp_quiet, 4),
	E(__socket30, nbsd_socket, 3),
	E(__getdents30, nbsd_getdents, 3),
	E(__select50, bsdp_select, 5),
	E(__gettimeofday50, bsdp_gettimeofday, 2),
	E(__settimeofday50, bsdp_settimeofday, 2),
	E(__utimes50, bsdp_utimes, 2),
	E(__adjtime50, bsdp_adjtime, 2),
	E(__futimes50, bsdp_futimes, 2),
	E(__lutimes50, bsdp_lutimes, 2),
	E(__setitimer50, bsdp_setitimer, 3),
	E(__getitimer50, bsdp_getitimer, 2),
	E(__clock_gettime50, nbsd_clock_gettime, 2),
	E(__clock_settime50, nbsd_clock_settime, 2),
	E(__clock_getres50, nbsd_clock_getres, 2),
	E(__nanosleep50, bsdp_nanosleep, 2),
	E(____sigtimedwait50, nbsd_sigtimedwait, 3),
	E(__pselect50, nbsd_pselect, 6),
	E(__pollts50, nbsd_pollts, 4),
	E(__stat50, nbsd_stat, 2),
	E(__fstat50, nbsd_fstat, 2),
	E(__lstat50, nbsd_lstat, 2),
	E(__getrusage50, bsdp_getrusage, 2),
	E(__wait450, nbsd_wait4, 4),
	E(__mknod50, nbsd_mknod, BSDP_SLOTS(3, 1)),
	E(__posix_fadvise50, nbsd_fadvise, BSDP_SLOTS(5, 2)),
	E(pipe2, nbsd_pipe2, 2),
	E(compat_100_dup3, nbsd_dup3, 3),
	E(__dup3100, nbsd_dup3, 3),
	E(kqueue1, nbsd_kqueue1, 1),
	E(paccept, nbsd_paccept, 5),
	E(linkat, sys_linkat, 5),
	E(renameat, sys_renameat, 4),
	E(mkfifoat, sys_mkfifoat, 3),
	E(mknodat, nbsd_mknodat, BSDP_SLOTS(5, 1)),
	E(mkdirat, sys_mkdirat, 3),
	E(faccessat, sys_faccessat, 4),
	E(fchmodat, sys_fchmodat, 4),
	E(fchownat, sys_fchownat, 5),
	E(fstatat, nbsd_fstatat, 4),
	E(utimensat, nbsd_utimensat, 4),
	E(openat, nbsd_openat, 4),
	E(readlinkat, sys_readlinkat, 4),
	E(symlinkat, sys_symlinkat, 3),
	E(unlinkat, nbsd_unlinkat, 3),
	E(futimens, nbsd_futimens, 2),
	E(clock_nanosleep, nbsd_clock_nanosleep, 4),
	E(___lwp_park60, nbsd_lwp_park, 6),
	E(wait6, nbsd_wait6, 6),
	E(__getvfsstat90, nbsd_getvfsstat, 3),
	E(__statvfs190, nbsd_statvfs, 3),
	E(__fstatvfs190, nbsd_fstatvfs, 3),
	E(__kevent100, nbsd_kevent, 6),
	E(posix_spawn, nbsd_posix_spawn, 6),
	E(memfd_create, nbsd_memfd_create, 2),
	E(epoll_create1, nbsd_epoll_create1, 1),
	E(epoll_ctl, nbsd_epoll_ctl, 4),
	E(epoll_pwait2, nbsd_epoll_pwait2, 5),
	E(semtimedop, nbsd_semtimedop, 4),
	[NBSD_SPAWN_CHILD] = BSDP_E(spawn_child, nbsd_spawn_child, 0),
};

/* ---- exec and process life ---- */

static int
nbsd_auxargs(struct image_params *imgp, uintptr_t base)
{
	Elf_Auxargs *args = (Elf_Auxargs *)imgp->auxargs;
	Elf_Auxinfo v[16], *pos = v;
	struct ucred *cr = imgp->proc->p_ucred;

	bzero(v, sizeof(v));
	AUXARGS_ENTRY(pos, AT_PHDR, args->phdr);
	AUXARGS_ENTRY(pos, AT_PHENT, args->phent);
	AUXARGS_ENTRY(pos, AT_PHNUM, args->phnum);
	AUXARGS_ENTRY(pos, AT_PAGESZ, args->pagesz);
	/* 0 for a static pie: their crt0 then relocates itself */
	AUXARGS_ENTRY(pos, AT_BASE, args->base == imgp->et_dyn_addr ? 0 :
	    args->base);
	AUXARGS_ENTRY(pos, AT_FLAGS, args->flags);
	AUXARGS_ENTRY(pos, AT_ENTRY, args->entry);
	AUXARGS_ENTRY(pos, 13, round_page(imgp->proc->p_vmspace->vm_stacktop));
	AUXARGS_ENTRY(pos, 2000, cr->cr_uid);		/* AT_SUN_UID */
	AUXARGS_ENTRY(pos, 2001, cr->cr_ruid);		/* AT_SUN_RUID */
	AUXARGS_ENTRY(pos, 2002, cr->cr_gid);		/* AT_SUN_GID */
	AUXARGS_ENTRY(pos, 2003, cr->cr_rgid);		/* AT_SUN_RGID */
	if (imgp->execpathp != 0)
		AUXARGS_ENTRY_PTR(pos, 2014, imgp->execpathp); /* EXECNAME */
	AUXARGS_ENTRY(pos, AT_NULL, 0);
	free(imgp->auxargs, M_TEMP);
	imgp->auxargs = NULL;
	return (copyout(v, (void *)base, sizeof(v)));
}

/* their crt0 finds argc at the stack pointer, ps_strings in %rbx/%ebx */
static void
nbsd_setregs(struct thread *td, struct image_params *imgp, uintptr_t stack)
{
	exec_setregs(td, imgp, stack);
	BSDP_SP(td->td_frame) = stack;
	BSDP_DX(td->td_frame) = 0;
	BSDP_BX(td->td_frame) = (register_t)imgp->ps_strings;
#ifdef __i386__
	td->td_frame->tf_ecx = 0;
#endif
}

static int
nbsd_onexec(struct proc *p, struct image_params *imgp)
{
	p->p_emuldata = nbsd_proc_new();
	return (bsdp_altroot(curthread, bsdp_nbsd_root));
}

static void
nbsd_onexec_old(struct thread *td)
{
	exec_onexec_old(td);
	nbsd_proc_free(td->td_proc);
	pwd_altroot_clear(td);
}

static void
nbsd_onexit(struct proc *p)
{
	exit_onexit(p);
	nbsd_proc_free(p);
}

static void
nbsd_fork(void *arg, struct proc *p1, struct proc *p2, int flags)
{
	struct nbsd_proc *np1, *np2;

	if (p1->p_sysent != &nbsd_sysvec || (np1 = NP(p1)) == NULL)
		return;
	np2 = nbsd_proc_new();
	mtx_lock(&np1->lock);
	np2->tramp = np1->tramp;
	np2->ctl = np1->ctl;
	np2->nctl = np1->nctl;
	np2->spawncode = np1->spawncode;
	mtx_unlock(&np1->lock);
	p2->p_emuldata = np2;
}

static struct sysentvec nbsd_sysvec = {
	.sv_size	= NBSD_SYS_MAXSYSCALL + 1,
	.sv_table	= nbsd_sysent,
	.sv_fixup	= __elfN(freebsd_fixup),
	.sv_sendsig	= nbsd_sendsig,
	.sv_name	= "NetBSD ELF" BSDP_BITS,
	.sv_coredump	= __elfN(coredump),
	.sv_elf_core_osabi = ELFOSABI_NETBSD,
	.sv_elf_core_abi_vendor = "NetBSD",
	.sv_elf_core_prepare_notes = __elfN(prepare_notes),
	.sv_minsigstksz	= MINSIGSTKSZ,
	.sv_minuser	= VM_MIN_ADDRESS,
	.sv_maxuser	= BSDP_MAXUSER,
	.sv_usrstack	= BSDP_USRSTACK,
	.sv_psstrings	= BSDP_PSSTRINGS,
	.sv_psstringssz	= sizeof(struct ps_strings),
	.sv_stackprot	= VM_PROT_READ | VM_PROT_WRITE,
	.sv_copyout_auxargs = nbsd_auxargs,
	.sv_copyout_strings = exec_copyout_strings,
	.sv_setregs	= nbsd_setregs,
	.sv_flags	= SV_ABI_NETBSD | SV_ASLR | BSDP_SVWIDTH,
	.sv_set_syscall_retval = bsdp_retval,
	.sv_fetch_syscall_args = cpu_fetch_syscall_args,
	.sv_onexec	= nbsd_onexec,
	.sv_onexec_old	= nbsd_onexec_old,
	.sv_onexit	= nbsd_onexit,
	.sv_set_fork_retval = bsdp_fork_retval,
	.sv_regset_begin = SET_BEGIN(__elfN(regset)),
	.sv_regset_end	= SET_LIMIT(__elfN(regset)),
};

static const Elf_Brandnote nbsd_brandnote = {
	.hdr.n_namesz	= sizeof("NetBSD"),
	.hdr.n_descsz	= 4,
	.hdr.n_type	= 1,
	.vendor		= "NetBSD",
};

static char nbsd_interp[MAXPATHLEN];

static Elf_Brandinfo nbsd_brand = {
	.brand		= ELFOSABI_NETBSD,
	.machine	= BSDP_EM,
	.compat_3_brand	= "NetBSD",
	.interp_path	= "/usr/libexec/ld.elf_so",
	.interp_newpath	= nbsd_interp,
	.sysvec		= &nbsd_sysvec,
	.brand_note	= &nbsd_brandnote,
	.flags		= BI_CAN_EXEC_DYN | BI_BRAND_NOTE_MANDATORY | BI_INTERP_READ,
};

static eventhandler_tag nbsd_fork_tag;

int	netbsd_init(void);
int	netbsd_fini(void);

int
netbsd_init(void)
{
	bsdp_fill(nbsd_sysent, NBSD_SYS_MAXSYSCALL + 1);
	snprintf(nbsd_interp, sizeof(nbsd_interp), "%s/usr/libexec/ld.elf_so",
	    bsdp_nbsd_root);
	nbsd_fork_tag = EVENTHANDLER_REGISTER(process_fork, nbsd_fork, NULL,
	    EVENTHANDLER_PRI_ANY);
	return (__elfN(insert_brand_entry)(&nbsd_brand) < 0 ? EINVAL : 0);
}

int
netbsd_fini(void)
{
	if (__elfN(brand_inuse)(&nbsd_brand))
		return (EBUSY);
	EVENTHANDLER_DEREGISTER(process_fork, nbsd_fork_tag);
	return (__elfN(remove_brand_entry)(&nbsd_brand) < 0 ? EINVAL : 0);
}
