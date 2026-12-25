/*
 * OpenBSD personality for Noel, amd64.
 * numbers from OpenBSD's sys/sys/syscall.h, structs from its headers.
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
#include <sys/syslog.h>
#include <sys/ucred.h>
#include <sys/umtxvar.h>
#include <sys/unistd.h>
#include <sys/un.h>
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
#include <compat/bsdpers/openbsd_syscall.h>

#define	OBSD_AF_INET6		24
#define	OBSD_PT_RANDOMIZE	0x65a3dbe6
#define	OBSD_SI_SIZE		128

struct obsd_stat {
	uint32_t st_mode;
	int32_t	st_dev;
	uint64_t st_ino;
	uint32_t st_nlink;
	uint32_t st_uid;
	uint32_t st_gid;
	int32_t	st_rdev;
	struct bsdp_ts st_atim, st_mtim, st_ctim;
	int64_t	st_size;
	int64_t	st_blocks;
	int32_t	st_blksize;
	uint32_t st_flags;
	uint32_t st_gen;
	struct bsdp_ts st_birthtim;
};

struct obsd_statfs {
	uint32_t f_flags;
	uint32_t f_bsize;
	uint32_t f_iosize;
	uint64_t f_blocks;
	uint64_t f_bfree;
	int64_t	f_bavail;
	uint64_t f_files;
	uint64_t f_ffree;
	int64_t	f_favail;
	uint64_t f_syncwrites;
	uint64_t f_syncreads;
	uint64_t f_asyncwrites;
	uint64_t f_asyncreads;
	int32_t	f_fsid[2];
	uint32_t f_namemax;
	uint32_t f_owner;
	uint64_t f_ctime;
	char	f_fstypename[16];
	char	f_mntonname[90];
	char	f_mntfromname[90];
	char	f_mntfromspec[90];
	union {
		char	pad[160];
		uint64_t align;
	} mount_info;
};
#ifdef __amd64__
CTASSERT(sizeof(struct obsd_statfs) == 568);
#else
CTASSERT(sizeof(struct obsd_statfs) == 564);
#endif

struct obsd_sigaction {
	void	*os_handler;
	uint32_t os_mask;
	int	os_flags;
};

struct obsd_kevent {
	uintptr_t ident;
	short	filter;
	u_short	flags;
	u_int	fflags;
	int64_t	data;
	void	*udata;
};

#ifdef __amd64__
struct obsd_sigcontext {
	long	sc_rdi, sc_rsi, sc_rdx, sc_rcx, sc_r8, sc_r9, sc_r10, sc_r11;
	long	sc_r12, sc_r13, sc_r14, sc_r15, sc_rbp, sc_rbx, sc_rax;
	long	sc_gs, sc_fs, sc_es, sc_ds, sc_trapno, sc_err;
	long	sc_rip, sc_cs, sc_rflags, sc_rsp, sc_ss;
	void	*sc_fpstate;
	int	__sc_unused;
	int	sc_mask;
	long	sc_cookie;
};
#else
struct obsd_sigcontext {
	int	sc_gs, sc_fs, sc_es, sc_ds;
	int	sc_edi, sc_esi, sc_ebp, sc_ebx, sc_edx, sc_ecx, sc_eax;
	int	sc_eip, sc_cs, sc_eflags, sc_esp, sc_ss;
	long	sc_cookie;
	int	sc_mask;
	int	sc_trapno, sc_err;
	void	*sc_fpstate;
};
#endif

struct obsd_siginfo {
	int	si_signo;
	int	si_code;
	int	si_errno;
	union {
		int	pad[(OBSD_SI_SIZE / sizeof(int)) - 3];
		struct {
			int	pid;
			union {
				struct {
					uint32_t uid;
					union sigval value;
				} kill;
				struct {
					int64_t	utime;
					int	status;
					int64_t	stime;
				} cld;
			} pdata;
		} proc;
		struct {
			void	*addr;
			int	trapno;
		} fault;
	} u;
};
#ifdef __amd64__
CTASSERT(sizeof(struct obsd_siginfo) == 136);
#else
CTASSERT(sizeof(struct obsd_siginfo) == 128);
#endif

/* per process: where its trampoline page is */
struct obsd_proc {
	vm_offset_t sigcode;
};

struct obsd_tfork {
	void	*tf_tcb;
	int	*tf_tid;
	void	*tf_stack;
};

struct obsd_kbind {
	void	*kb_addr;
	size_t	kb_size;
};

struct obsd_sockpeercred {
	uint32_t uid;
	uint32_t gid;
	int32_t	pid;
};

static const struct bsdp_flag obsd_oflags[] = {
	{ 0x10000, O_CLOEXEC },
	{ 0, 0 }
};

static const struct bsdp_flag obsd_mapflags[] = {
	{ 0x0800, MAP_EXCL },	/* __MAP_NOREPLACE */
	{ 0x2000, 0 },		/* __MAP_NOFAULT, MAP_GUARD here */
	{ 0x4000, MAP_STACK },
	{ 0x8000, 0 },		/* MAP_CONCEAL */
	{ 0, 0 }
};

static const struct bsdp_flag obsd_sockflags[] = {
	{ 0x8000, SOCK_CLOEXEC },
	{ 0x4000, SOCK_NONBLOCK },
	{ 0x1000, 0 },		/* SOCK_DNS */
	{ 0, 0 }
};

static const struct bsdp_flag obsd_atflags[] = {
	{ 0x01, AT_EACCESS },
	{ 0x02, AT_SYMLINK_NOFOLLOW },
	{ 0x04, AT_SYMLINK_FOLLOW },
	{ 0x08, AT_REMOVEDIR },
	{ 0, 0 }
};

static int
obsd_at(int f)
{
	return (bsdp_flags(obsd_atflags, f));
}

static int
obsd_clock(int c)
{
	switch (c) {
	case 0:	return (CLOCK_REALTIME);
	case 2:	return (CLOCK_PROCESS_CPUTIME_ID);
	case 3:	return (CLOCK_MONOTONIC);
	case 4:	return (CLOCK_THREAD_CPUTIME_ID);
	case 5:	return (CLOCK_UPTIME);
	case 6:	return (CLOCK_BOOTTIME);
	}
	return (-1);
}

static int
obsd_domain(int d)
{
	return (d == OBSD_AF_INET6 ? AF_INET6 : d);
}

static void
obsd_set(sigset_t *s, uint32_t m)
{
	SIGEMPTYSET(*s);
	s->__bits[0] = m;
}

/* ---- files ---- */

struct obsd_open_args { char *path; long flags; long mode; };
struct obsd_openat_args { long fd; char *path; long flags; long mode; };

static int
obsd_open(struct thread *td, struct obsd_open_args *a)
{
	return (kern_openat(td, AT_FDCWD, a->path, UIO_USERSPACE,
	    bsdp_flags(obsd_oflags, a->flags), a->mode));
}

static int
obsd_openat(struct thread *td, struct obsd_openat_args *a)
{
	return (kern_openat(td, a->fd, a->path, UIO_USERSPACE,
	    bsdp_flags(obsd_oflags, a->flags), a->mode));
}

static int
obsd_copystat(const struct stat *sb, struct obsd_stat *ub)
{
	struct obsd_stat o;

	bzero(&o, sizeof(o));
	o.st_mode = sb->st_mode;
	o.st_dev = (int32_t)sb->st_dev;
	o.st_ino = sb->st_ino;
	o.st_nlink = sb->st_nlink;
	o.st_uid = sb->st_uid;
	o.st_gid = sb->st_gid;
	o.st_rdev = (int32_t)sb->st_rdev;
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

struct obsd_fstat_args { long fd; struct obsd_stat *sb; };
struct obsd_stat_args { char *path; struct obsd_stat *sb; };
struct obsd_fstatat_args { long fd; char *path; struct obsd_stat *sb; long flag; };

static int
obsd_fstat(struct thread *td, struct obsd_fstat_args *a)
{
	struct stat sb;
	int error;

	if ((error = kern_fstat(td, a->fd, &sb)) != 0)
		return (error);
	return (obsd_copystat(&sb, a->sb));
}

static int
obsd_stat(struct thread *td, struct obsd_stat_args *a)
{
	struct stat sb;
	int error;

	if ((error = kern_statat(td, 0, AT_FDCWD, a->path, UIO_USERSPACE,
	    &sb)) != 0)
		return (error);
	return (obsd_copystat(&sb, a->sb));
}

static int
obsd_lstat(struct thread *td, struct obsd_stat_args *a)
{
	struct stat sb;
	int error;

	if ((error = kern_statat(td, AT_SYMLINK_NOFOLLOW, AT_FDCWD, a->path,
	    UIO_USERSPACE, &sb)) != 0)
		return (error);
	return (obsd_copystat(&sb, a->sb));
}

static int
obsd_fstatat(struct thread *td, struct obsd_fstatat_args *a)
{
	struct stat sb;
	int error;

	if ((error = kern_statat(td, obsd_at(a->flag), a->fd, a->path,
	    UIO_USERSPACE, &sb)) != 0)
		return (error);
	return (obsd_copystat(&sb, a->sb));
}

static int
obsd_copystatfs(const struct statfs *sf, struct obsd_statfs *ub)
{
	struct obsd_statfs *o;
	int error;

	o = malloc(sizeof(*o), M_TEMP, M_WAITOK | M_ZERO);
	o->f_flags = sf->f_flags & 0xffffffef;
	o->f_bsize = sf->f_bsize;
	o->f_iosize = sf->f_iosize;
	o->f_blocks = sf->f_blocks;
	o->f_bfree = sf->f_bfree;
	o->f_bavail = sf->f_bavail;
	o->f_files = sf->f_files;
	o->f_ffree = sf->f_ffree;
	o->f_favail = sf->f_ffree;
	o->f_syncwrites = sf->f_syncwrites;
	o->f_syncreads = sf->f_syncreads;
	o->f_asyncwrites = sf->f_asyncwrites;
	o->f_asyncreads = sf->f_asyncreads;
	o->f_fsid[0] = sf->f_fsid.val[0];
	o->f_fsid[1] = sf->f_fsid.val[1];
	o->f_namemax = sf->f_namemax;
	o->f_owner = sf->f_owner;
	strlcpy(o->f_fstypename, sf->f_fstypename, sizeof(o->f_fstypename));
	strlcpy(o->f_mntonname, sf->f_mntonname, sizeof(o->f_mntonname));
	strlcpy(o->f_mntfromname, sf->f_mntfromname, sizeof(o->f_mntfromname));
	strlcpy(o->f_mntfromspec, sf->f_mntfromname, sizeof(o->f_mntfromspec));
	error = copyout(o, ub, sizeof(*o));
	free(o, M_TEMP);
	return (error);
}

struct obsd_statfs_args { char *path; struct obsd_statfs *buf; };
struct obsd_fstatfs_args { long fd; struct obsd_statfs *buf; };
struct obsd_getfsstat_args { struct obsd_statfs *buf; size_t bufsize; long flags; };

static int
obsd_statfs(struct thread *td, struct obsd_statfs_args *a)
{
	struct statfs *sf;
	int error;

	sf = malloc(sizeof(*sf), M_STATFS, M_WAITOK);
	if ((error = kern_statfs(td, a->path, UIO_USERSPACE, sf)) == 0)
		error = obsd_copystatfs(sf, a->buf);
	free(sf, M_STATFS);
	return (error);
}

static int
obsd_fstatfs(struct thread *td, struct obsd_fstatfs_args *a)
{
	struct statfs *sf;
	int error;

	sf = malloc(sizeof(*sf), M_STATFS, M_WAITOK);
	if ((error = kern_fstatfs(td, a->fd, sf)) == 0)
		error = obsd_copystatfs(sf, a->buf);
	free(sf, M_STATFS);
	return (error);
}

static int
obsd_getfsstat(struct thread *td, struct obsd_getfsstat_args *a)
{
	struct statfs *buf, *sp;
	size_t count, i, max;
	int error;

	max = a->bufsize / sizeof(struct obsd_statfs);
	buf = NULL;
	error = kern_getfsstat(td, &buf, max * sizeof(struct statfs), &count,
	    UIO_SYSSPACE, a->flags);
	if (error == 0 && a->buf != NULL)
		for (i = 0, sp = buf; i < count && i < max && error == 0;
		    i++, sp++)
			error = obsd_copystatfs(sp, &a->buf[i]);
	if (error == 0)
		td->td_retval[0] = count;
	free(buf, M_STATFS);
	return (error);
}

static int
obsd_dirent(char *out, size_t left, const struct dirent *d)
{
	/* same header size: only d_namlen moves, u16 at 20 -> u8 at 19 */
	if (d->d_reclen > left)
		return (-1);
	memcpy(out, d, d->d_reclen);
	out[19] = d->d_namlen;
	memset(out + 20, 0, 4);
	return (d->d_reclen);
}

struct obsd_getdents_args { long fd; char *buf; size_t len; };

static int
obsd_getdents(struct thread *td, struct obsd_getdents_args *a)
{
	return (bsdp_dents(td, a->fd, a->buf, a->len, obsd_dirent));
}

struct obsd_utimensat_args { long fd; char *path; struct timespec *times; long flag; };
struct obsd_futimens_args { long fd; struct timespec *times; };

static int
obsd_times(const struct timespec *uts, struct timespec *ts)
{
	int error, i;

	if (uts == NULL)
		return (0);
	if ((error = bsdp_ts_in(&((const struct bsdp_ts *)uts)[0], &ts[0])) != 0 ||
	    (error = bsdp_ts_in(&((const struct bsdp_ts *)uts)[1], &ts[1])) != 0)
		return (error);
	for (i = 0; i < 2; i++)
		if (ts[i].tv_nsec == -2)
			ts[i].tv_nsec = UTIME_NOW;
		else if (ts[i].tv_nsec == -1)
			ts[i].tv_nsec = UTIME_OMIT;
	return (0);
}

static int
obsd_utimensat(struct thread *td, struct obsd_utimensat_args *a)
{
	struct timespec ts[2];
	int error;

	if ((error = obsd_times(a->times, ts)) != 0)
		return (error);
	return (kern_utimensat(td, a->fd, a->path, UIO_USERSPACE,
	    a->times != NULL ? ts : NULL, UIO_SYSSPACE, obsd_at(a->flag)));
}

static int
obsd_futimens(struct thread *td, struct obsd_futimens_args *a)
{
	struct timespec ts[2];
	int error;

	if ((error = obsd_times(a->times, ts)) != 0)
		return (error);
	return (kern_futimens(td, a->fd, a->times != NULL ? ts : NULL,
	    UIO_SYSSPACE));
}

struct obsd_fchmodat_args { long fd; char *path; long mode; long flag; };
struct obsd_fchownat_args { long fd; char *path; long uid; long gid; long flag; };
struct obsd_linkat_args { long fd1; char *path1; long fd2; char *path2; long flag; };
struct obsd_faccessat_args { long fd; char *path; long amode; long flag; };
struct obsd_unlinkat_args { long fd; char *path; long flag; };
struct obsd_mknodat_args { long fd; char *path; long mode; long dev; };
struct obsd_mknod_args { char *path; long mode; long dev; };

static int
obsd_fchmodat(struct thread *td, struct obsd_fchmodat_args *a)
{
	return (kern_fchmodat(td, a->fd, a->path, UIO_USERSPACE, a->mode,
	    obsd_at(a->flag)));
}

static int
obsd_fchownat(struct thread *td, struct obsd_fchownat_args *a)
{
	return (kern_fchownat(td, a->fd, a->path, UIO_USERSPACE, a->uid,
	    a->gid, obsd_at(a->flag)));
}

static int
obsd_linkat(struct thread *td, struct obsd_linkat_args *a)
{
	return (kern_linkat(td, a->fd1, a->fd2, a->path1, a->path2,
	    UIO_USERSPACE, obsd_at(a->flag)));
}

static int
obsd_faccessat(struct thread *td, struct obsd_faccessat_args *a)
{
	return (kern_accessat(td, a->fd, a->path, UIO_USERSPACE,
	    obsd_at(a->flag), a->amode));
}

static int
obsd_unlinkat(struct thread *td, struct obsd_unlinkat_args *a)
{
	int f = obsd_at(a->flag);

	if (f & AT_REMOVEDIR)
		return (kern_frmdirat(td, a->fd, a->path, FD_NONE,
		    UIO_USERSPACE, 0));
	return (kern_funlinkat(td, a->fd, a->path, FD_NONE, UIO_USERSPACE,
	    0, 0));
}

static int
obsd_mknodat(struct thread *td, struct obsd_mknodat_args *a)
{
	return (kern_mknodat(td, a->fd, a->path, UIO_USERSPACE, a->mode,
	    (dev_t)(uint32_t)a->dev));
}

static int
obsd_mknod(struct thread *td, struct obsd_mknod_args *a)
{
	return (kern_mknodat(td, AT_FDCWD, a->path, UIO_USERSPACE, a->mode,
	    (dev_t)(uint32_t)a->dev));
}

struct obsd_fcntl_args { long fd; long cmd; intptr_t arg; };

static int
obsd_fcntl(struct thread *td, struct obsd_fcntl_args *a)
{
	int error;

	switch (a->cmd) {
	case 10:		/* F_DUPFD_CLOEXEC */
		return (kern_fcntl_freebsd(td, a->fd, F_DUPFD_CLOEXEC, a->arg));
	case 11:		/* F_ISATTY */
		if ((error = bsdp_isatty(td, a->fd)) == 0 &&
		    td->td_retval[0] == 0)
			error = ENOTTY;
		return (error);
	case 7:			/* F_GETLK, the old flock */
		return (kern_fcntl_freebsd(td, a->fd, F_OGETLK, a->arg));
	case 8:
		return (kern_fcntl_freebsd(td, a->fd, F_OSETLK, a->arg));
	case 9:
		return (kern_fcntl_freebsd(td, a->fd, F_OSETLKW, a->arg));
	}
	if (a->cmd > 11)
		return (EINVAL);
	return (kern_fcntl_freebsd(td, a->fd, a->cmd, a->arg));
}

struct obsd_pipe_args { int *fdp; };
struct obsd_pipe2_args { int *fdp; long flags; };

static int
obsd_pipe2(struct thread *td, struct obsd_pipe2_args *a)
{
	int fds[2], error, f;

	f = bsdp_flags(obsd_oflags, a->flags);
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

static int
obsd_pipe(struct thread *td, struct obsd_pipe_args *a)
{
	struct obsd_pipe2_args b = { a->fdp, 0 };

	return (obsd_pipe2(td, &b));
}

struct obsd_dup3_args { long from; long to; long flags; };

static int
obsd_dup3(struct thread *td, struct obsd_dup3_args *a)
{
	int f = bsdp_flags(obsd_oflags, a->flags);

	if ((f & ~O_CLOEXEC) != 0 || a->from == a->to)
		return (EINVAL);
	return (kern_dup(td, FDDUP_FIXED, f & O_CLOEXEC ? FDDUP_FLAG_CLOEXEC :
	    0, a->from, a->to));
}

struct obsd_realpath_args { char *path; char *buf; };

static int
obsd_realpath(struct thread *td, struct obsd_realpath_args *a)
{
	struct __realpathat_args b = {
		.fd = AT_FDCWD, .path = a->path, .buf = a->buf,
		.size = MAXPATHLEN, .flags = 0,
	};

	return (sys___realpathat(td, &b));
}

/* ---- memory ---- */

struct obsd_mmap_args { void *addr; size_t len; long prot; long flags; long fd; off_t pos; };

static int
obsd_mmap(struct thread *td, struct obsd_mmap_args *a)
{
	struct mmap_req mr = {
		.mr_hint = (vm_offset_t)a->addr,
		.mr_len = a->len,
		.mr_prot = a->prot,
		.mr_flags = bsdp_flags(obsd_mapflags, a->flags),
		.mr_fd = a->fd,
		.mr_pos = a->pos,
	};

	if ((mr.mr_flags & MAP_FIXED) == 0)
		mr.mr_flags &= ~MAP_EXCL;
	if (bsdp_debug > 1)
		printf("mmap %p %#zx prot %#lx flags %#lx fd %ld off %#jx\n",
		    a->addr, a->len, a->prot, a->flags, a->fd, (intmax_t)a->pos);

	return (kern_mmap(td, &mr));
}

/* where an mmap of len at addr would land: ld.so asks before it maps */
static int
obsd_mquery(struct thread *td, struct obsd_mmap_args *a)
{
	vm_map_t map = &td->td_proc->p_vmspace->vm_map;
	vm_offset_t hint, addr;
	vm_size_t len;

	len = round_page(a->len);
	hint = trunc_page((vm_offset_t)a->addr);
	if (len == 0)
		return (EINVAL);
	if (hint < vm_map_min(map))
		hint = vm_map_min(map);
	vm_map_lock(map);
	addr = vm_map_findspace(map, hint, len);
	vm_map_unlock(map);
	if (addr + len > vm_map_max(map) || addr + len < addr)
		return (ENOMEM);
	if ((a->flags & MAP_FIXED) && addr != hint)
		return (ENOMEM);
	td->td_retval[0] = addr;
	return (0);
}

/* lazy binding: ld.so writes resolved GOT/PLT words that are read-only */
struct obsd_kbind_args { void *param; size_t psize; int64_t cookie; };

static int
obsd_kbind(struct thread *td, struct obsd_kbind_args *a)
{
	union {
		struct obsd_kbind uk[2];
		char	pad[2 * sizeof(struct obsd_kbind) + 24];
	} p;
	const char *data;
	size_t s;
	int n, i, error;

	if (a->param == NULL)
		return (0);
	if (a->psize < sizeof(struct obsd_kbind) || a->psize > sizeof(p))
		return (EINVAL);
	if ((error = copyin(a->param, &p, a->psize)) != 0)
		return (error);
	s = a->psize;
	for (n = 0; s > 0 && n < 2; n++) {
		if (s < sizeof(struct obsd_kbind))
			return (EINVAL);
		s -= sizeof(struct obsd_kbind);
		if (p.uk[n].kb_addr == NULL || p.uk[n].kb_size == 0 ||
		    p.uk[n].kb_size > 24 || s < p.uk[n].kb_size ||
		    (vm_offset_t)p.uk[n].kb_addr + p.uk[n].kb_size >
		    VM_MAXUSER_ADDRESS)
			return (EINVAL);
		s -= p.uk[n].kb_size;
	}
	if (s > 0)
		return (EINVAL);
	data = (const char *)&p.uk[n];
	for (i = 0; i < n; i++) {
		if (proc_writemem(td, td->td_proc, (vm_offset_t)p.uk[i].kb_addr,
		    __DECONST(char *, data), p.uk[i].kb_size) !=
		    (ssize_t)p.uk[i].kb_size)
			return (EFAULT);
		data += p.uk[i].kb_size;
	}
	return (0);
}

/* ---- time ---- */

struct obsd_clock_args { long clock; struct timespec *ts; };

static int
obsd_clock_gettime(struct thread *td, struct obsd_clock_args *a)
{
	struct timespec ts;
	int c, error;

	if ((c = obsd_clock(a->clock)) < 0)
		return (EINVAL);
	if ((error = kern_clock_gettime(td, c, &ts)) != 0)
		return (error);
	return (bsdp_ts_out(&ts, a->ts));
}

static int
obsd_clock_getres(struct thread *td, struct obsd_clock_args *a)
{
	struct timespec ts;
	int c, error;

	if ((c = obsd_clock(a->clock)) < 0)
		return (EINVAL);
	if ((error = kern_clock_getres(td, c, &ts)) != 0)
		return (error);
	return (a->ts != NULL ? bsdp_ts_out(&ts, a->ts) : 0);
}

static int
obsd_clock_settime(struct thread *td, struct obsd_clock_args *a)
{
	struct timespec ts;
	int c, error;

	if ((c = obsd_clock(a->clock)) < 0)
		return (EINVAL);
	if ((error = bsdp_ts_in(a->ts, &ts)) != 0)
		return (error);
	return (kern_clock_settime(td, c, &ts));
}

/* ---- sysctl: the names that mean the same, a few renumbered ---- */

struct obsd_sysctl_args { int *name; long namelen; void *old; size_t *oldlenp; void *new; size_t newlen; };

static int
obsd_sysctl(struct thread *td, struct obsd_sysctl_args *a)
{
	int name[CTL_MAXNAME], error;
	size_t j;
	void *ps;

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
		default:
			return (EOPNOTSUPP);
		}
		break;
	case CTL_HW:
		switch (name[1]) {
		case HW_MACHINE: case HW_MODEL: case HW_NCPU:
		case HW_BYTEORDER: case HW_PAGESIZE:
			break;
		case 19:	/* HW_PHYSMEM64 */
			name[1] = HW_PHYSMEM;
			break;
		case 21:	/* HW_NCPUFOUND */
		case 25:	/* HW_NCPUONLINE */
			name[1] = HW_NCPU;
			break;
		default:
			return (EOPNOTSUPP);
		}
		break;
	case CTL_VM:
		if (name[1] == 3) {	/* VM_PSSTRINGS */
			ps = (void *)PROC_PS_STRINGS(td->td_proc);
			if (a->old != NULL)
				if ((error = copyout(&ps, a->old, sizeof(ps))) != 0)
					return (error);
			j = sizeof(ps);
			return (a->oldlenp != NULL ?
			    copyout(&j, a->oldlenp, sizeof(j)) : 0);
		}
		return (EOPNOTSUPP);
	default:
		return (EOPNOTSUPP);
	}
	error = userland_sysctl(td, name, a->namelen, a->old, a->oldlenp, 0,
	    a->new, a->newlen, &j, 0);
	return (error);
}

/* ---- signals ---- */

struct obsd_sigaction_args { long sig; struct obsd_sigaction *nsa; struct obsd_sigaction *osa; };

static int
obsd_sigaction(struct thread *td, struct obsd_sigaction_args *a)
{
	struct obsd_sigaction o;
	struct sigaction nsa, osa;
	int error;

	if (a->nsa != NULL) {
		if ((error = copyin(a->nsa, &o, sizeof(o))) != 0)
			return (error);
		bzero(&nsa, sizeof(nsa));
		nsa.sa_handler = o.os_handler;
		nsa.sa_flags = o.os_flags;
		obsd_set(&nsa.sa_mask, o.os_mask);
	}
	error = kern_sigaction(td, a->sig, a->nsa != NULL ? &nsa : NULL,
	    a->osa != NULL ? &osa : NULL, 0);
	if (error != 0 || a->osa == NULL)
		return (error);
	bzero(&o, sizeof(o));
	o.os_handler = osa.sa_handler;
	o.os_flags = osa.sa_flags;
	o.os_mask = osa.sa_mask.__bits[0];
	return (copyout(&o, a->osa, sizeof(o)));
}

struct obsd_sigprocmask_args { long how; long mask; };

static int
obsd_sigprocmask(struct thread *td, struct obsd_sigprocmask_args *a)
{
	sigset_t set, oset;
	int error;

	obsd_set(&set, a->mask);
	error = kern_sigprocmask(td, a->how, &set, &oset, 0);
	if (error == 0)
		td->td_retval[0] = oset.__bits[0];
	return (error);
}

struct obsd_mask_args { long mask; };

static int
obsd_sigsuspend(struct thread *td, struct obsd_mask_args *a)
{
	sigset_t set;

	obsd_set(&set, a->mask);
	return (kern_sigsuspend(td, set));
}

static int
obsd_sigpending(struct thread *td, void *a)
{
	struct proc *p = td->td_proc;
	sigset_t set;

	PROC_LOCK(p);
	set = p->p_siglist;
	SIGSETOR(set, td->td_siglist);
	PROC_UNLOCK(p);
	td->td_retval[0] = set.__bits[0];
	return (0);
}

static int
obsd_sicode(int c)
{
	switch (c) {
	case SI_USER:	return (0);
	case SI_LWP:	return (-1);
	case SI_QUEUE:	return (-2);
	case SI_TIMER:	return (-3);
	case SI_MESGQ:	return (-4);
	case SI_ASYNCIO: return (-5);
	case SI_NOINFO:	return (32767);
	}
	return (c);
}

static void
obsd_siginfo(const siginfo_t *si, struct obsd_siginfo *o)
{
	bzero(o, sizeof(*o));
	o->si_signo = si->si_signo;
	o->si_code = obsd_sicode(si->si_code);
	o->si_errno = si->si_errno;
	switch (si->si_signo) {
	case SIGILL: case SIGFPE: case SIGSEGV: case SIGBUS: case SIGTRAP:
		o->u.fault.addr = si->si_addr;
		o->u.fault.trapno = si->si_trapno;
		break;
	case SIGCHLD:
		o->u.proc.pid = si->si_pid;
		o->u.proc.pdata.cld.status = si->si_status;
		break;
	default:
		o->u.proc.pid = si->si_pid;
		o->u.proc.pdata.kill.uid = si->si_uid;
		o->u.proc.pdata.kill.value = si->si_value;
	}
}

struct obsd_thrsigdivert_args { long mask; struct obsd_siginfo *info; struct timespec *timeout; };

static int
obsd_thrsigdivert(struct thread *td, struct obsd_thrsigdivert_args *a)
{
	struct obsd_siginfo o;
	struct timespec ts, *tsp;
	ksiginfo_t ksi;
	sigset_t set;
	int error;

	tsp = NULL;
	if (a->timeout != NULL) {
		if ((error = bsdp_ts_in(a->timeout, &ts)) != 0)
			return (error);
		tsp = &ts;
	}
	obsd_set(&set, a->mask);
	if ((error = kern_sigtimedwait(td, set, &ksi, tsp)) != 0)
		return (error);
	if (a->info != NULL) {
		obsd_siginfo(&ksi.ksi_info, &o);
		if ((error = copyout(&o, a->info, sizeof(o))) != 0)
			return (error);
	}
	td->td_retval[0] = ksi.ksi_signo;
	return (0);
}

struct obsd_thrkill_args { long tid; long sig; void *tcb; };

static int
obsd_thrkill(struct thread *td, struct obsd_thrkill_args *a)
{
	struct thr_kill_args b = {
		.id = a->tid == 0 ? td->td_tid : a->tid,
		.sig = a->sig,
	};

	return (sys_thr_kill(td, &b));
}

#ifdef __amd64__
static void
obsd_sendsig(sig_t catcher, ksiginfo_t *ksi, sigset_t *mask)
{
	struct obsd_sigcontext sc;
	struct obsd_siginfo si;
	struct thread *td = curthread;
	struct proc *p = td->td_proc;
	struct sigacts *psp = p->p_sigacts;
	struct trapframe *tf = td->td_frame;
	register_t sp, scp, sip, fp;
	int sig = ksi->ksi_signo, info, oonstack;

	PROC_LOCK_ASSERT(p, MA_OWNED);
	mtx_assert(&psp->ps_mtx, MA_OWNED);
	if (p->p_emuldata == NULL) {
		mtx_unlock(&psp->ps_mtx);
		sigexit(td, SIGILL);
	}
	info = SIGISMEMBER(psp->ps_siginfo, sig);
	oonstack = sigonstack(tf->tf_rsp);
	if ((td->td_pflags & TDP_ALTSTACK) != 0 && !oonstack &&
	    SIGISMEMBER(psp->ps_sigonstack, sig))
		sp = (register_t)td->td_sigstk.ss_sp + td->td_sigstk.ss_size;
	else
		sp = tf->tf_rsp - 128;
	mtx_unlock(&psp->ps_mtx);
	PROC_UNLOCK(p);

	sp = (sp - 512) & ~63;
	fp = sp;
	bzero(&sc, sizeof(sc));
	sc.sc_rdi = tf->tf_rdi;
	sc.sc_rsi = tf->tf_rsi;
	sc.sc_rdx = tf->tf_rdx;
	sc.sc_rcx = tf->tf_rcx;
	sc.sc_r8 = tf->tf_r8;
	sc.sc_r9 = tf->tf_r9;
	sc.sc_r10 = tf->tf_r10;
	sc.sc_r11 = tf->tf_r11;
	sc.sc_r12 = tf->tf_r12;
	sc.sc_r13 = tf->tf_r13;
	sc.sc_r14 = tf->tf_r14;
	sc.sc_r15 = tf->tf_r15;
	sc.sc_rbp = tf->tf_rbp;
	sc.sc_rbx = tf->tf_rbx;
	sc.sc_rax = tf->tf_rax;
	sc.sc_trapno = tf->tf_trapno;
	sc.sc_err = tf->tf_err;
	sc.sc_rip = tf->tf_rip;
	sc.sc_cs = tf->tf_cs;
	sc.sc_rflags = tf->tf_rflags;
	sc.sc_rsp = tf->tf_rsp;
	sc.sc_ss = tf->tf_ss;
	sc.sc_mask = mask->__bits[0];
	sc.sc_fpstate = (void *)fp;
	sip = 0;
	scp = sp - roundup2(sizeof(sc), 16);
	if (info) {
		sip = sp - roundup2(sizeof(si), 16);
		scp = sip - roundup2(sizeof(sc), 16);
		obsd_siginfo(&ksi->ksi_info, &si);
		si.si_signo = sig;
	}
	if (bsdp_fpu_save(td, (void *)fp) != 0 ||
	    (info && copyout(&si, (void *)sip, sizeof(si)) != 0) ||
	    copyout(&sc, (void *)scp, sizeof(sc)) != 0) {
		PROC_LOCK(p);
		sigexit(td, SIGILL);
	}
	bsdp_fpu_drop(td);

	tf->tf_rax = (register_t)catcher;
	tf->tf_rdi = sig;
	tf->tf_rsi = sip;
	tf->tf_rdx = scp;
	tf->tf_rsp = scp;
	tf->tf_rip = ((struct obsd_proc *)p->p_emuldata)->sigcode;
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

struct obsd_sigreturn_args { struct obsd_sigcontext *scp; };

static int
obsd_sigreturn(struct thread *td, struct obsd_sigreturn_args *a)
{
	struct obsd_sigcontext sc;
	struct trapframe *tf = td->td_frame;
	sigset_t set;
	int error;

	if ((error = copyin(a->scp, &sc, sizeof(sc))) != 0)
		return (error);
	if ((error = bsdp_regs_ok(td, sc.sc_rflags, sc.sc_cs)) != 0)
		return (error);
	if (sc.sc_fpstate != NULL) {
		if ((error = bsdp_fpu_restore(td, sc.sc_fpstate)) != 0)
			return (error);
	} else
		bsdp_fpu_drop(td);
	tf->tf_rdi = sc.sc_rdi;
	tf->tf_rsi = sc.sc_rsi;
	tf->tf_rdx = sc.sc_rdx;
	tf->tf_rcx = sc.sc_rcx;
	tf->tf_r8 = sc.sc_r8;
	tf->tf_r9 = sc.sc_r9;
	tf->tf_r10 = sc.sc_r10;
	tf->tf_r11 = sc.sc_r11;
	tf->tf_r12 = sc.sc_r12;
	tf->tf_r13 = sc.sc_r13;
	tf->tf_r14 = sc.sc_r14;
	tf->tf_r15 = sc.sc_r15;
	tf->tf_rbp = sc.sc_rbp;
	tf->tf_rbx = sc.sc_rbx;
	tf->tf_rax = sc.sc_rax;
	tf->tf_rip = sc.sc_rip;
	tf->tf_cs = sc.sc_cs;
	tf->tf_rflags = sc.sc_rflags;
	tf->tf_rsp = sc.sc_rsp;
	tf->tf_ss = _udatasel;
	tf->tf_ds = _udatasel;
	tf->tf_es = _udatasel;
	tf->tf_fs = _ufssel;
	tf->tf_gs = _ugssel;
	tf->tf_flags = TF_HASSEGS;
	set_pcb_flags(td->td_pcb, PCB_FULL_IRET);
	obsd_set(&set, sc.sc_mask);
	kern_sigprocmask(td, SIG_SETMASK, &set, NULL, 0);
	return (EJUSTRETURN);
}

/* call *%rax; mov %rsp,%rdi; push %rdi; mov $SYS_sigreturn,%rax; syscall; hlt */
static const char obsd_sigcode[] = {
	0xff, 0xd0,
	0x48, 0x89, 0xe7,
	0x57,
	0x48, 0xc7, 0xc0, OBSD_SYS_sigreturn, 0x00, 0x00, 0x00,
	0x0f, 0x05,
	0xf4,
};
#else	/* __i386__ */

struct obsd_sigframe {
	int	sf_signum;
	void	*sf_sip;
	void	*sf_scp;
	void	*sf_handler;
	struct obsd_sigcontext sf_sc;
	struct obsd_siginfo sf_si;
};

static void
obsd_sendsig(sig_t catcher, ksiginfo_t *ksi, sigset_t *mask)
{
	struct obsd_sigframe *fp, *f;
	struct thread *td = curthread;
	struct proc *p = td->td_proc;
	struct sigacts *psp = p->p_sigacts;
	struct trapframe *tf = td->td_frame;
	register_t sp, fpu;
	int sig = ksi->ksi_signo, info, oonstack;

	PROC_LOCK_ASSERT(p, MA_OWNED);
	mtx_assert(&psp->ps_mtx, MA_OWNED);
	if (p->p_emuldata == NULL) {
		mtx_unlock(&psp->ps_mtx);
		sigexit(td, SIGILL);
	}
	info = SIGISMEMBER(psp->ps_siginfo, sig);
	oonstack = sigonstack(tf->tf_esp);
	if ((td->td_pflags & TDP_ALTSTACK) != 0 && !oonstack &&
	    SIGISMEMBER(psp->ps_sigonstack, sig))
		sp = (register_t)td->td_sigstk.ss_sp + td->td_sigstk.ss_size;
	else
		sp = tf->tf_esp;
	mtx_unlock(&psp->ps_mtx);
	PROC_UNLOCK(p);

	sp = (sp - 512) & ~15;
	fpu = sp;
	fp = (struct obsd_sigframe *)sp - 1;
	f = malloc(sizeof(*f), M_TEMP, M_WAITOK | M_ZERO);
	f->sf_signum = sig;
	f->sf_scp = &fp->sf_sc;
	f->sf_handler = catcher;
	f->sf_sc.sc_gs = rgs();
	f->sf_sc.sc_fs = tf->tf_fs;
	f->sf_sc.sc_es = tf->tf_es;
	f->sf_sc.sc_ds = tf->tf_ds;
	f->sf_sc.sc_edi = tf->tf_edi;
	f->sf_sc.sc_esi = tf->tf_esi;
	f->sf_sc.sc_ebp = tf->tf_ebp;
	f->sf_sc.sc_ebx = tf->tf_ebx;
	f->sf_sc.sc_edx = tf->tf_edx;
	f->sf_sc.sc_ecx = tf->tf_ecx;
	f->sf_sc.sc_eax = tf->tf_eax;
	f->sf_sc.sc_eip = tf->tf_eip;
	f->sf_sc.sc_cs = tf->tf_cs;
	f->sf_sc.sc_eflags = tf->tf_eflags;
	f->sf_sc.sc_esp = tf->tf_esp;
	f->sf_sc.sc_ss = tf->tf_ss;
	f->sf_sc.sc_mask = mask->__bits[0];
	f->sf_sc.sc_trapno = tf->tf_trapno;
	f->sf_sc.sc_err = tf->tf_err;
	f->sf_sc.sc_fpstate = (void *)fpu;
	if (info) {
		f->sf_sip = &fp->sf_si;
		obsd_siginfo(&ksi->ksi_info, &f->sf_si);
		f->sf_si.si_signo = sig;
	}
	if (bsdp_fpu_save(td, (void *)fpu) != 0 ||
	    copyout(f, fp, sizeof(*f)) != 0) {
		free(f, M_TEMP);
		PROC_LOCK(p);
		sigexit(td, SIGILL);
	}
	free(f, M_TEMP);
	bsdp_fpu_drop(td);

	tf->tf_esp = (register_t)fp;
	tf->tf_eip = ((struct obsd_proc *)p->p_emuldata)->sigcode;
	tf->tf_eflags &= ~(PSL_T | PSL_VM | PSL_D);
	tf->tf_cs = _ucodesel;
	tf->tf_ds = _udatasel;
	tf->tf_es = _udatasel;
	tf->tf_fs = _udatasel;
	tf->tf_ss = _udatasel;
	PROC_LOCK(p);
	mtx_lock(&psp->ps_mtx);
}

struct obsd_sigreturn_args { struct obsd_sigcontext *scp; };

static int
obsd_sigreturn(struct thread *td, struct obsd_sigreturn_args *a)
{
	struct obsd_sigcontext sc;
	struct trapframe *tf = td->td_frame;
	sigset_t set;
	int error;

	if ((error = copyin(a->scp, &sc, sizeof(sc))) != 0)
		return (error);
	if ((error = bsdp_regs_ok(td, sc.sc_eflags, sc.sc_cs)) != 0)
		return (error);
	if (sc.sc_fpstate != NULL) {
		if ((error = bsdp_fpu_restore(td, sc.sc_fpstate)) != 0)
			return (error);
	}
	tf->tf_fs = sc.sc_fs;
	tf->tf_es = sc.sc_es;
	tf->tf_ds = sc.sc_ds;
	tf->tf_edi = sc.sc_edi;
	tf->tf_esi = sc.sc_esi;
	tf->tf_ebp = sc.sc_ebp;
	tf->tf_ebx = sc.sc_ebx;
	tf->tf_edx = sc.sc_edx;
	tf->tf_ecx = sc.sc_ecx;
	tf->tf_eax = sc.sc_eax;
	tf->tf_eip = sc.sc_eip;
	tf->tf_cs = sc.sc_cs;
	tf->tf_eflags = sc.sc_eflags;
	tf->tf_esp = sc.sc_esp;
	tf->tf_ss = sc.sc_ss;
	obsd_set(&set, sc.sc_mask);
	kern_sigprocmask(td, SIG_SETMASK, &set, NULL, 0);
	return (EJUSTRETURN);
}

/* call *12(%esp); lea 16(%esp),%eax; push %eax; push %eax; mov $SYS_sigreturn,%eax; int $0x80; hlt */
static const char obsd_sigcode[] = {
	0xff, 0x54, 0x24, 0x0c,
	0x8d, 0x44, 0x24, 0x10,
	0x50,
	0x50,
	0xb8, OBSD_SYS_sigreturn, 0x00, 0x00, 0x00,
	0xcd, 0x80,
	0xf4,
};
#endif

static struct sysentvec obsd_sysvec;

static void
obsd_proc_free(struct proc *p)
{
	void *op = p->p_emuldata;

	p->p_emuldata = NULL;
	free(op, M_TEMP);
}

/* ---- threads ---- */

struct obsd_tfork_args { struct obsd_tfork *param; size_t psize; };

static int
obsd_tfork(struct thread *td, struct obsd_tfork_args *a)
{
	struct obsd_tfork tf;
	struct thread *newtd;
	int error, tid;

	if (a->psize != sizeof(tf))
		return (EINVAL);
	if ((error = copyin(a->param, &tf, sizeof(tf))) != 0)
		return (error);
	if (tf.tf_stack == NULL)
		return (EINVAL);
	error = bsdp_thread_new(td, tf.tf_tcb, (register_t)tf.tf_stack, &newtd);
	if (error != 0)
		return (error);
	tid = newtd->td_tid;
	if (tf.tf_tid != NULL)
		(void)copyout(&tid, tf.tf_tid, sizeof(tid));
	bsdp_thread_run(td, newtd);
	td->td_retval[0] = tid;
	return (0);
}

struct obsd_threxit_args { int *notdead; };

static int
obsd_threxit(struct thread *td, struct obsd_threxit_args *a)
{
	if (a->notdead != NULL) {
		(void)suword32(a->notdead, 0);
		(void)kern_umtx_wake(td, a->notdead, INT_MAX, 1);
		(void)kern_umtx_wake(td, a->notdead, INT_MAX, 0);
	}
	umtx_thread_exit(td);
	kern_thr_exit(td);
	exit1(td, 0, 0);
	return (0);
}

struct obsd_futex_args { uint32_t *f; long op; long val; struct timespec *timeout; uint32_t *g; };

static int
obsd_futex(struct thread *td, struct obsd_futex_args *a)
{
	bool priv = (a->op & 128) != 0;

	switch (a->op & ~128) {
	case 1: {	/* FUTEX_WAIT */
		struct timespec ts;
		int error;

		if (a->timeout != NULL &&
		    (error = bsdp_ts_in(a->timeout, &ts)) != 0)
			return (error);
		return (bsdp_umtx_wait(td, a->f, a->val,
		    a->timeout != NULL ? &ts : NULL, priv));
	}
	case 2:		/* FUTEX_WAKE */
		td->td_retval[0] = 0;
		return (bsdp_umtx_wake(td, a->f, a->val, priv));
	case 3:		/* FUTEX_REQUEUE: waking them all is always allowed */
		td->td_retval[0] = 0;
		return (bsdp_umtx_wake(td, a->f, INT_MAX, priv));
	}
	return (ENOSYS);
}

struct obsd_tcb_args { void *tcb; };

static int
obsd_set_tcb(struct thread *td, struct obsd_tcb_args *a)
{
	return (cpu_set_user_tls(td, a->tcb, 0));
}

static int
obsd_get_tcb(struct thread *td, void *a)
{
	td->td_retval[0] = bsdp_tls(td);
	return (0);
}

static int
obsd_getthrid(struct thread *td, void *a)
{
	td->td_retval[0] = td->td_tid;
	return (0);
}

struct obsd_getentropy_args { void *buf; size_t len; };

static int
obsd_getentropy(struct thread *td, struct obsd_getentropy_args *a)
{
	struct getrandom_args ga = { .buf = a->buf, .buflen = a->len };
	int error;

	if (a->len > 256)
		return (EINVAL);
	if ((error = sys_getrandom(td, &ga)) == 0)
		td->td_retval[0] = 0;
	return (error);
}

struct obsd_sendsyslog_args { char *buf; size_t len; long flags; };

static int
obsd_sendsyslog(struct thread *td, struct obsd_sendsyslog_args *a)
{
	char buf[256];
	size_t n;

	n = MIN(a->len, sizeof(buf) - 1);
	if (copyin(a->buf, buf, n) != 0)
		return (EFAULT);
	buf[n] = '\0';
	log(LOG_INFO, "%s[%d]: %s\n", td->td_proc->p_comm, td->td_proc->p_pid,
	    buf);
	return (0);
}

/* ---- sockets ---- */

struct obsd_socket_args { long domain; long type; long proto; };
struct obsd_socketpair_args { long domain; long type; long proto; int *rsv; };

static int
obsd_socket(struct thread *td, struct obsd_socket_args *a)
{
	return (kern_socket(td, obsd_domain(a->domain),
	    bsdp_flags(obsd_sockflags, a->type), a->proto));
}

static int
obsd_socketpair(struct thread *td, struct obsd_socketpair_args *a)
{
	int sv[2], error;

	error = kern_socketpair(td, obsd_domain(a->domain),
	    bsdp_flags(obsd_sockflags, a->type), a->proto, sv);
	if (error != 0)
		return (error);
	if ((error = copyout(sv, a->rsv, sizeof(sv))) != 0) {
		kern_close(td, sv[0]);
		kern_close(td, sv[1]);
	}
	return (error);
}

struct obsd_bind_args { long s; void *name; long namelen; };

static int
obsd_bind(struct thread *td, struct obsd_bind_args *a)
{
	struct sockaddr *sa;
	int error;

	if ((error = bsdp_sa_in(&sa, a->name, a->namelen, OBSD_AF_INET6)) != 0)
		return (error);
	error = kern_bindat(td, AT_FDCWD, a->s, sa);
	free(sa, M_SONAME);
	return (error);
}

static int
obsd_connect(struct thread *td, struct obsd_bind_args *a)
{
	struct sockaddr *sa;
	int error;

	if ((error = bsdp_sa_in(&sa, a->name, a->namelen, OBSD_AF_INET6)) != 0)
		return (error);
	error = kern_connectat(td, AT_FDCWD, a->s, sa);
	free(sa, M_SONAME);
	return (error);
}

struct obsd_accept_args { long s; void *name; socklen_t *anamelen; long flags; };

static int
obsd_accept4(struct thread *td, struct obsd_accept_args *a)
{
	struct accept4_args b = {
		.s = a->s, .name = a->name, .anamelen = a->anamelen,
		.flags = bsdp_flags(obsd_sockflags, a->flags),
	};
	int error;

	if ((error = sys_accept4(td, &b)) == 0)
		bsdp_sa_out(a->name, OBSD_AF_INET6);
	return (error);
}

static int
obsd_accept(struct thread *td, struct obsd_accept_args *a)
{
	struct obsd_accept_args b = { a->s, a->name, a->anamelen, 0 };

	return (obsd_accept4(td, &b));
}

struct obsd_getname_args { long s; void *asa; socklen_t *alen; };

static int
obsd_getsockname(struct thread *td, struct obsd_getname_args *a)
{
	struct getsockname_args b = { .fdes = a->s, .asa = a->asa, .alen = a->alen };
	int error;

	if ((error = sys_getsockname(td, &b)) == 0)
		bsdp_sa_out(a->asa, OBSD_AF_INET6);
	return (error);
}

static int
obsd_getpeername(struct thread *td, struct obsd_getname_args *a)
{
	struct getpeername_args b = { .fdes = a->s, .asa = a->asa, .alen = a->alen };
	int error;

	if ((error = sys_getpeername(td, &b)) == 0)
		bsdp_sa_out(a->asa, OBSD_AF_INET6);
	return (error);
}

struct obsd_sendto_args { long s; void *buf; size_t len; long flags; void *to; long tolen; };

static int
obsd_sendto(struct thread *td, struct obsd_sendto_args *a)
{
	struct msghdr msg;
	struct iovec iov;
	struct sockaddr *sa = NULL;
	int error;

	if (a->to != NULL &&
	    (error = bsdp_sa_in(&sa, a->to, a->tolen, OBSD_AF_INET6)) != 0)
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

struct obsd_recvfrom_args { long s; void *buf; size_t len; long flags; void *from; socklen_t *fromlenaddr; };

static int
obsd_recvfrom(struct thread *td, struct obsd_recvfrom_args *a)
{
	struct recvfrom_args b = {
		.s = a->s, .buf = a->buf, .len = a->len, .flags = a->flags,
		.from = a->from, .fromlenaddr = a->fromlenaddr,
	};
	int error;

	if ((error = sys_recvfrom(td, &b)) == 0)
		bsdp_sa_out(a->from, OBSD_AF_INET6);
	return (error);
}

struct obsd_msg_args { long s; struct msghdr *msg; long flags; };

static int
obsd_sendmsg(struct thread *td, struct obsd_msg_args *a)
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
	    msg.msg_namelen, OBSD_AF_INET6)) != 0)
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
obsd_recvmsg(struct thread *td, struct obsd_msg_args *a)
{
	struct recvmsg_args b = { .s = a->s, .msg = a->msg, .flags = a->flags };
	struct msghdr msg;
	int error;

	if ((error = sys_recvmsg(td, &b)) != 0)
		return (error);
	if (copyin(a->msg, &msg, sizeof(msg)) == 0)
		bsdp_sa_out(msg.msg_name, OBSD_AF_INET6);
	return (0);
}

struct obsd_sockopt_args { long s; long level; long name; void *val; void *avalsize; };

static int
obsd_setsockopt(struct thread *td, struct obsd_sockopt_args *a)
{
	struct setsockopt_args b = {
		.s = a->s, .level = a->level, .name = a->name, .val = a->val,
		.valsize = (int)(intptr_t)a->avalsize,
	};

	if (a->level == SOL_SOCKET && (a->name == SO_SNDTIMEO ||
	    a->name == SO_RCVTIMEO)) {
		struct timeval tv;
		int error;

		if ((error = bsdp_tv_in(a->val, &tv)) != 0)
			return (error);
		return (kern_setsockopt(td, a->s, a->level, a->name, &tv,
		    UIO_SYSSPACE, sizeof(tv)));
	}
	if (a->level == SOL_SOCKET)
		switch (a->name) {
		case 0x1000:	/* SO_BINDANY */
		case 0x2000:	/* SO_ZEROIZE */
		case 0x1021:	/* SO_RTABLE */
		case 0x1023:	/* SO_SPLICE */
			return (0);
		}
	return (sys_setsockopt(td, &b));
}

static int
obsd_getsockopt(struct thread *td, struct obsd_sockopt_args *a)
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
	struct obsd_sockpeercred pc;
	struct xucred xuc;
	socklen_t len;
	int error;

	if (a->level == SOL_SOCKET && a->name == 0x1022) {	/* SO_PEERCRED */
		len = sizeof(xuc);
		error = kern_getsockopt(td, a->s, 0, LOCAL_PEERCRED, &xuc,
		    UIO_SYSSPACE, &len);
		if (error != 0)
			return (error);
		pc.uid = xuc.cr_uid;
		pc.gid = xuc.cr_gid;
		pc.pid = xuc.cr_pid;
		len = sizeof(pc);
		if ((error = copyout(&pc, a->val, sizeof(pc))) != 0)
			return (error);
		return (copyout(&len, a->avalsize, sizeof(len)));
	}
	return (sys_getsockopt(td, &b));
}

/* ---- kevent: the 32-byte struct, filters numbered like ours ---- */

struct obsd_kevent_args { long fd; struct obsd_kevent *changelist; long nchanges; struct obsd_kevent *eventlist; long nevents; struct timespec *timeout; };

static int
obsd_kev_in(void *arg, struct kevent *kevp, int count)
{
	struct obsd_kevent_args *a = arg;
	struct obsd_kevent o;
	int error, i;

	for (i = 0; i < count; i++) {
		if ((error = copyin(a->changelist++, &o, sizeof(o))) != 0)
			return (error);
		bzero(&kevp[i], sizeof(kevp[i]));
		kevp[i].ident = o.ident;
		kevp[i].filter = o.filter;
		kevp[i].flags = o.flags;
		kevp[i].fflags = o.fflags;
		kevp[i].data = o.data;
		kevp[i].udata = o.udata;
		if (o.filter == -8 || o.filter == -9)	/* DEVICE, EXCEPT */
			kevp[i].filter = EVFILT_SYSCOUNT;
	}
	return (0);
}

static int
obsd_kev_out(void *arg, struct kevent *kevp, int count)
{
	struct obsd_kevent_args *a = arg;
	struct obsd_kevent o;
	int error, i;

	for (i = 0; i < count; i++) {
		bzero(&o, sizeof(o));
		o.ident = kevp[i].ident;
		o.filter = kevp[i].filter;
		o.flags = kevp[i].flags;
		o.fflags = kevp[i].fflags;
		o.data = kevp[i].data;
		o.udata = kevp[i].udata;
		if ((error = copyout(&o, a->eventlist++, sizeof(o))) != 0)
			return (error);
	}
	return (0);
}

static int
obsd_kevent(struct thread *td, struct obsd_kevent_args *a)
{
	struct kevent_copyops k_ops = {
		.arg = a,
		.k_copyout = obsd_kev_out,
		.k_copyin = obsd_kev_in,
		.kevent_size = sizeof(struct obsd_kevent),
	};
	struct timespec ts, *tsp = NULL;
	int error;

	if (a->timeout != NULL) {
		if ((error = bsdp_ts_in(a->timeout, &ts)) != 0)
			return (error);
		tsp = &ts;
	}
	return (kern_kevent(td, a->fd, a->nchanges, a->nevents, &k_ops, tsp));
}

/* ---- polls with a 32-bit mask ---- */

struct obsd_ppoll_args { struct pollfd *fds; long nfds; struct timespec *ts; uint32_t *mask; };

static int
obsd_ppoll(struct thread *td, struct obsd_ppoll_args *a)
{
	struct timespec ts, *tsp = NULL;
	sigset_t set, *setp = NULL;
	uint32_t m;
	int error;

	if (a->ts != NULL) {
		if ((error = bsdp_ts_in(a->ts, &ts)) != 0)
			return (error);
		tsp = &ts;
	}
	if (a->mask != NULL) {
		if ((error = copyin(a->mask, &m, sizeof(m))) != 0)
			return (error);
		obsd_set(&set, m);
		setp = &set;
	}
	return (kern_poll(td, a->fds, a->nfds, tsp, setp));
}

struct obsd_pselect_args { long nd; fd_set *in; fd_set *ou; fd_set *ex; struct timespec *ts; uint32_t *mask; };

static int
obsd_pselect(struct thread *td, struct obsd_pselect_args *a)
{
	struct timespec ts;
	struct timeval tv, *tvp = NULL;
	sigset_t set, *setp = NULL;
	uint32_t m;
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
		obsd_set(&set, m);
		setp = &set;
	}
	return (kern_pselect(td, a->nd, a->in, a->ou, a->ex, tvp, setp, 32));
}

static const struct bsdp_flag obsd_waitflags[] = {
	{ 0x08, WCONTINUED },
	{ 0x04, WEXITED },
	{ 0x10, WNOWAIT },
	{ 0, 0 }
};

struct obsd_wait4_args { long pid; int *status; long options; struct rusage *rusage; };

static int
obsd_wait4(struct thread *td, struct obsd_wait4_args *a)
{
	struct rusage ru;
	int error, st;

	error = kern_wait(td, a->pid, &st, bsdp_flags(obsd_waitflags, a->options),
	    a->rusage != NULL ? &ru : NULL);
	if (error != 0)
		return (error);
	if (st == 0x13)		/* continued */
		st = 0xffff;
	if (a->status != NULL && td->td_retval[0] != 0 &&
	    (error = copyout(&st, a->status, sizeof(st))) != 0)
		return (error);
	return (a->rusage != NULL ? bsdp_ru_out(&ru, a->rusage) : 0);
}

struct obsd_waitid_args { long idtype; long id; struct obsd_siginfo *info; long options; };

static int
obsd_waitid(struct thread *td, struct obsd_waitid_args *a)
{
	struct obsd_siginfo o;
	siginfo_t si;
	idtype_t t;
	int error;

	switch (a->idtype) {
	case 0:	t = P_ALL; break;
	case 1:	t = P_PGID; break;
	case 2:	t = P_PID; break;
	default: return (EINVAL);
	}
	bzero(&si, sizeof(si));
	error = kern_wait6(td, t, a->id, NULL, bsdp_flags(obsd_waitflags,
	    a->options), NULL, &si);
	if (error != 0)
		return (error);
	td->td_retval[0] = 0;
	if (a->info == NULL)
		return (0);
	obsd_siginfo(&si, &o);
	return (copyout(&o, a->info, sizeof(o)));
}

static const short obsd_pc[] = {
	[1] = _PC_LINK_MAX, _PC_MAX_CANON, _PC_MAX_INPUT, _PC_NAME_MAX,
	_PC_PATH_MAX, _PC_PIPE_BUF, _PC_CHOWN_RESTRICTED, _PC_NO_TRUNC,
	_PC_VDISABLE, BSDP_PC_ONE, _PC_ALLOC_SIZE_MIN, _PC_ASYNC_IO,
	_PC_FILESIZEBITS, _PC_PRIO_IO, _PC_REC_INCR_XFER_SIZE,
	_PC_REC_MAX_XFER_SIZE, _PC_REC_MIN_XFER_SIZE, _PC_REC_XFER_ALIGN,
	_PC_SYMLINK_MAX, _PC_SYNC_IO, BSDP_PC_ONE,
};

struct obsd_pathconf_args { char *path; long name; };
struct obsd_fpathconf_args { long fd; long name; };

static int
obsd_pathconf(struct thread *td, struct obsd_pathconf_args *a)
{
	return (bsdp_pathconf(td, obsd_pc, nitems(obsd_pc), a->path, -1,
	    a->name, 0));
}

static int
obsd_fpathconf(struct thread *td, struct obsd_fpathconf_args *a)
{
	return (bsdp_pathconf(td, obsd_pc, nitems(obsd_pc), NULL, a->fd,
	    a->name, 0));
}

#define	E(n, f, c)	[OBSD_SYS_##n] = BSDP_E(n, f, c)

static struct sysent obsd_sysent[OBSD_SYS_MAXSYSCALL] = {
	E(exit, sys__exit, 1),
	E(fork, sys_fork, 0),
	E(read, sys_read, 3),
	E(write, sys_write, 3),
	E(open, obsd_open, 3),
	E(__pledge_open, obsd_open, 3),
	E(close, sys_close, 1),
	E(getentropy, obsd_getentropy, 2),
	E(__tfork, obsd_tfork, 2),
	E(link, sys_link, 2),
	E(unlink, sys_unlink, 1),
	E(wait4, obsd_wait4, 4),
	E(chdir, sys_chdir, 1),
	E(fchdir, sys_fchdir, 1),
	E(mknod, obsd_mknod, 3),
	E(chmod, sys_chmod, 2),
	E(chown, sys_chown, 3),
	E(getdtablecount, bsdp_enosys, 0),
	E(getrusage, bsdp_getrusage, 2),
	E(getpid, sys_getpid, 0),
	E(unmount, sys_unmount, 2),
	E(setuid, sys_setuid, 1),
	E(getuid, sys_getuid, 0),
	E(geteuid, sys_geteuid, 0),
	E(recvmsg, obsd_recvmsg, 3),
	E(sendmsg, obsd_sendmsg, 3),
	E(recvfrom, obsd_recvfrom, 6),
	E(accept, obsd_accept, 3),
	E(getpeername, obsd_getpeername, 3),
	E(getsockname, obsd_getsockname, 3),
	E(access, sys_access, 2),
	E(chflags, sys_chflags, 2),
	E(fchflags, sys_fchflags, 2),
	E(sync, sys_sync, 0),
	E(stat, obsd_stat, 2),
	E(getppid, sys_getppid, 0),
	E(lstat, obsd_lstat, 2),
	E(dup, sys_dup, 1),
	E(fstatat, obsd_fstatat, 4),
	E(getegid, sys_getegid, 0),
	E(sigaction, obsd_sigaction, 3),
	E(getgid, sys_getgid, 0),
	E(sigprocmask, obsd_sigprocmask, 2),
	E(mmap, obsd_mmap, BSDP_SLOTS(6, 1)),
	E(setlogin, sys_setlogin, 1),
	E(acct, sys_acct, 1),
	E(sigpending, obsd_sigpending, 0),
	E(fstat, obsd_fstat, 2),
	E(ioctl, sys_ioctl, 3),
	E(reboot, bsdp_obsd_reboot, 1),
	E(revoke, sys_revoke, 1),
	E(symlink, sys_symlink, 2),
	E(readlink, sys_readlink, 3),
	E(execve, sys_execve, 3),
	E(umask, sys_umask, 1),
	E(chroot, sys_chroot, 1),
	E(getfsstat, obsd_getfsstat, 3),
	E(statfs, obsd_statfs, 2),
	E(fstatfs, obsd_fstatfs, 2),
	E(vfork, sys_vfork, 0),
	E(gettimeofday, bsdp_gettimeofday, 2),
	E(settimeofday, bsdp_settimeofday, 2),
	E(setitimer, bsdp_setitimer, 3),
	E(getitimer, bsdp_getitimer, 2),
	E(select, bsdp_select, 5),
	E(kevent, obsd_kevent, 6),
	E(munmap, sys_munmap, 2),
	E(mprotect, sys_mprotect, 3),
	E(madvise, sys_madvise, 3),
	E(minherit, sys_minherit, 3),
	E(utimes, bsdp_utimes, 2),
	E(futimes, bsdp_futimes, 2),
	E(mquery, obsd_mquery, BSDP_SLOTS(6, 1)),
	E(getgroups, sys_getgroups, 2),
	E(setgroups, sys_setgroups, 2),
	E(getpgrp, sys_getpgrp, 0),
	E(setpgid, sys_setpgid, 2),
	E(futex, obsd_futex, 5),
	E(utimensat, obsd_utimensat, 4),
	E(futimens, obsd_futimens, 2),
	E(kbind, obsd_kbind, BSDP_SLOTS(3, 1)),
	E(clock_gettime, obsd_clock_gettime, 2),
	E(clock_settime, obsd_clock_settime, 2),
	E(clock_getres, obsd_clock_getres, 2),
	E(dup2, sys_dup2, 2),
	E(nanosleep, bsdp_nanosleep, 2),
	E(fcntl, obsd_fcntl, 3),
	E(accept4, obsd_accept4, 4),
	E(__thrsleep, bsdp_enosys, 5),
	E(fsync, sys_fsync, 1),
	E(setpriority, sys_setpriority, 3),
	E(socket, obsd_socket, 3),
	E(connect, obsd_connect, 3),
	E(getdents, obsd_getdents, 3),
	E(getpriority, sys_getpriority, 2),
	E(pipe2, obsd_pipe2, 2),
	E(dup3, obsd_dup3, 3),
	E(sigreturn, obsd_sigreturn, 1),
	E(bind, obsd_bind, 3),
	E(setsockopt, obsd_setsockopt, 5),
	E(listen, sys_listen, 2),
	E(chflagsat, sys_chflagsat, 4),
	E(pledge, bsdp_yes, 2),
	E(ppoll, obsd_ppoll, 4),
	E(pselect, obsd_pselect, 6),
	E(sigsuspend, obsd_sigsuspend, 1),
	E(sendsyslog, obsd_sendsyslog, 3),
	E(unveil, bsdp_yes, 2),
	E(__realpath, obsd_realpath, 2),
	E(getsockopt, obsd_getsockopt, 5),
	E(thrkill, obsd_thrkill, 3),
	E(readv, sys_readv, 3),
	E(writev, sys_writev, 3),
	E(kill, sys_kill, 2),
	E(fchown, sys_fchown, 3),
	E(fchmod, sys_fchmod, 2),
	E(setreuid, sys_setreuid, 2),
	E(setregid, sys_setregid, 2),
	E(rename, sys_rename, 2),
	E(flock, sys_flock, 2),
	E(mkfifo, sys_mkfifo, 2),
	E(sendto, obsd_sendto, 6),
	E(shutdown, sys_shutdown, 2),
	E(socketpair, obsd_socketpair, 4),
	E(mkdir, sys_mkdir, 2),
	E(rmdir, sys_rmdir, 1),
	E(adjtime, bsdp_adjtime, 2),
	E(getlogin_r, sys_getlogin, 2),
	E(getthrid, obsd_getthrid, 0),
	E(setsid, sys_setsid, 0),
	E(pinsyscalls, bsdp_yes, 2),
	E(mimmutable, bsdp_yes, 2),
	E(waitid, obsd_waitid, 4),
	E(setgid, sys_setgid, 1),
	E(setegid, sys_setegid, 1),
	E(seteuid, sys_seteuid, 1),
	E(pathconf, obsd_pathconf, 2),
	E(fpathconf, obsd_fpathconf, 2),
	E(swapctl, bsdp_enosys, 3),
	E(getrlimit, sys_getrlimit, 2),
	E(setrlimit, sys_setrlimit, 2),
	E(lseek, sys_lseek, BSDP_SLOTS(3, 1)),
	E(truncate, sys_truncate, BSDP_SLOTS(2, 1)),
	E(ftruncate, sys_ftruncate, BSDP_SLOTS(2, 1)),
	E(pread, sys_pread, BSDP_SLOTS(4, 1)),
	E(pwrite, sys_pwrite, BSDP_SLOTS(4, 1)),
	E(preadv, sys_preadv, BSDP_SLOTS(4, 1)),
	E(pwritev, sys_pwritev, BSDP_SLOTS(4, 1)),
	E(sysctl, obsd_sysctl, 6),
	E(mlock, sys_mlock, 2),
	E(munlock, sys_munlock, 2),
	E(getpgid, sys_getpgid, 1),
	E(utrace, sys_utrace, 2),
	E(poll, sys_poll, 3),
	E(issetugid, sys_issetugid, 0),
	E(lchown, sys_lchown, 3),
	E(getsid, sys_getsid, 1),
	E(msync, sys_msync, 3),
	E(pipe, obsd_pipe, 1),
	E(kqueue, sys_kqueue, 0),
	E(mlockall, sys_mlockall, 1),
	E(munlockall, sys_munlockall, 0),
	E(getresuid, sys_getresuid, 3),
	E(setresuid, sys_setresuid, 3),
	E(getresgid, sys_getresgid, 3),
	E(setresgid, sys_setresgid, 3),
	E(sigaltstack, sys_sigaltstack, 2),
	E(sched_yield, sys_sched_yield, 0),
	E(__threxit, obsd_threxit, 1),
	E(__thrsigdivert, obsd_thrsigdivert, 3),
	E(__getcwd, sys___getcwd, 2),
	E(adjfreq, bsdp_enosys, 2),
	E(setrtable, bsdp_yes, 1),
	E(getrtable, bsdp_yes, 0),
	E(faccessat, obsd_faccessat, 4),
	E(fchmodat, obsd_fchmodat, 4),
	E(fchownat, obsd_fchownat, 5),
	E(linkat, obsd_linkat, 5),
	E(mkdirat, sys_mkdirat, 3),
	E(mkfifoat, sys_mkfifoat, 3),
	E(mknodat, obsd_mknodat, 4),
	E(openat, obsd_openat, 4),
	E(readlinkat, sys_readlinkat, 4),
	E(renameat, sys_renameat, 4),
	E(symlinkat, sys_symlinkat, 3),
	E(unlinkat, obsd_unlinkat, 3),
	E(__set_tcb, obsd_set_tcb, 1),
	E(__get_tcb, obsd_get_tcb, 0),
};

/* ---- exec ---- */

static int
obsd_auxargs(struct image_params *imgp, uintptr_t base)
{
	Elf_Auxargs *args = (Elf_Auxargs *)imgp->auxargs;
	Elf_Auxinfo v[12], *pos = v;
	int error;

	bzero(v, sizeof(v));
	AUXARGS_ENTRY(pos, AT_PHDR, args->phdr);
	AUXARGS_ENTRY(pos, AT_PHENT, args->phent);
	AUXARGS_ENTRY(pos, AT_PHNUM, args->phnum);
	AUXARGS_ENTRY(pos, AT_PAGESZ, args->pagesz);
	/* no ld.so: the program itself, which their static pie wants */
	AUXARGS_ENTRY(pos, AT_BASE, args->base);
	AUXARGS_ENTRY(pos, AT_FLAGS, args->flags);
	AUXARGS_ENTRY(pos, AT_ENTRY, args->entry);
	AUXARGS_ENTRY(pos, AT_NULL, 0);
	free(imgp->auxargs, M_TEMP);
	imgp->auxargs = NULL;
	error = copyout(v, (void *)base, sizeof(v));
	return (error);
}

/* fill .openbsd.randomdata: their libc seeds its guards from it */
static int
obsd_fixup(uintptr_t *stack_base, struct image_params *imgp)
{
	struct obsd_proc *op;
	const Elf_Ehdr *eh = (const Elf_Ehdr *)imgp->image_header;
	const Elf_Phdr *ph;
	char buf[256];
	vm_offset_t va;
	size_t left, n;
	int error, i;

	if ((error = __elfN(freebsd_fixup)(stack_base, imgp)) != 0)
		return (error);
	if (eh->e_phoff + eh->e_phnum * sizeof(*ph) > PAGE_SIZE)
		return (0);
	ph = (const Elf_Phdr *)(imgp->image_header + eh->e_phoff);
	for (i = 0; i < eh->e_phnum; i++) {
		if (ph[i].p_type != OBSD_PT_RANDOMIZE)
			continue;
		va = imgp->et_dyn_addr + ph[i].p_vaddr;
		for (left = ph[i].p_memsz; left > 0; left -= n, va += n) {
			n = MIN(left, sizeof(buf));
			arc4rand(buf, n, 0);
			if ((error = copyout(buf, (void *)va, n)) != 0)
				return (error);
		}
	}
	op = malloc(sizeof(*op), M_TEMP, M_WAITOK | M_ZERO);
	if ((error = bsdp_map_code(imgp->proc, obsd_sigcode, sizeof(obsd_sigcode),
	    &op->sigcode)) != 0) {
		free(op, M_TEMP);
		return (error);
	}
	imgp->proc->p_emuldata = op;
	return (0);
}

static int
obsd_onexec(struct proc *p, struct image_params *imgp)
{
	return (bsdp_altroot(curthread, bsdp_obsd_root));
}

static void
obsd_onexec_old(struct thread *td)
{
	exec_onexec_old(td);
	pwd_altroot_clear(td);
	obsd_proc_free(td->td_proc);
}

static void
obsd_onexit(struct proc *p)
{
	exit_onexit(p);
	obsd_proc_free(p);
}

static void
obsd_fork(void *arg, struct proc *p1, struct proc *p2, int flags)
{
	struct obsd_proc *op;

	if (p1->p_sysent != &obsd_sysvec || p1->p_emuldata == NULL)
		return;
	op = malloc(sizeof(*op), M_TEMP, M_WAITOK);
	*op = *(struct obsd_proc *)p1->p_emuldata;
	p2->p_emuldata = op;
}

static void
obsd_setregs(struct thread *td, struct image_params *imgp, uintptr_t stack)
{
	exec_setregs(td, imgp, stack);
	/* their crt0 finds argc at the stack pointer */
	BSDP_SP(td->td_frame) = stack;
	BSDP_DX(td->td_frame) = 0;
}

static struct sysentvec obsd_sysvec = {
	.sv_size	= OBSD_SYS_MAXSYSCALL,
	.sv_table	= obsd_sysent,
	.sv_fixup	= obsd_fixup,
	.sv_sendsig	= obsd_sendsig,
	.sv_name	= "OpenBSD ELF" BSDP_BITS,
	.sv_coredump	= __elfN(coredump),
	.sv_elf_core_osabi = ELFOSABI_OPENBSD,
	.sv_elf_core_abi_vendor = "OpenBSD",
	.sv_elf_core_prepare_notes = __elfN(prepare_notes),
	.sv_minsigstksz	= MINSIGSTKSZ,
	.sv_minuser	= VM_MIN_ADDRESS,
	.sv_maxuser	= BSDP_MAXUSER,
	.sv_usrstack	= BSDP_USRSTACK,
	.sv_psstrings	= BSDP_PSSTRINGS,
	.sv_psstringssz	= sizeof(struct ps_strings),
	.sv_stackprot	= VM_PROT_READ | VM_PROT_WRITE,
	.sv_copyout_auxargs = obsd_auxargs,
	.sv_copyout_strings = exec_copyout_strings,
	.sv_setregs	= obsd_setregs,
	.sv_flags	= SV_ABI_OPENBSD | SV_ASLR | BSDP_SVWIDTH,
	.sv_set_syscall_retval = bsdp_retval,
	.sv_fetch_syscall_args = cpu_fetch_syscall_args,
	.sv_onexec	= obsd_onexec,
	.sv_onexec_old	= obsd_onexec_old,
	.sv_onexit	= obsd_onexit,
	.sv_set_fork_retval = bsdp_fork_retval,
	.sv_regset_begin = SET_BEGIN(__elfN(regset)),
	.sv_regset_end	= SET_LIMIT(__elfN(regset)),
};

static const Elf_Brandnote obsd_brandnote = {
	.hdr.n_namesz	= sizeof("OpenBSD"),
	.hdr.n_descsz	= 4,
	.hdr.n_type	= 1,
	.vendor		= "OpenBSD",
};

static char obsd_interp[MAXPATHLEN];

static Elf_Brandinfo obsd_brand = {
	.brand		= ELFOSABI_OPENBSD,
	.machine	= BSDP_EM,
	.compat_3_brand	= "OpenBSD",
	.interp_path	= "/usr/libexec/ld.so",
	.interp_newpath	= obsd_interp,
	.sysvec		= &obsd_sysvec,
	.brand_note	= &obsd_brandnote,
	.flags		= BI_CAN_EXEC_DYN | BI_BRAND_NOTE_MANDATORY | BI_INTERP_READ,
};

static eventhandler_tag obsd_fork_tag;

int	openbsd_init(void);
int	openbsd_fini(void);

int
openbsd_init(void)
{
	bsdp_fill(obsd_sysent, OBSD_SYS_MAXSYSCALL);
	snprintf(obsd_interp, sizeof(obsd_interp), "%s/usr/libexec/ld.so",
	    bsdp_obsd_root);
	obsd_fork_tag = EVENTHANDLER_REGISTER(process_fork, obsd_fork, NULL,
	    EVENTHANDLER_PRI_ANY);
	return (__elfN(insert_brand_entry)(&obsd_brand) < 0 ? EINVAL : 0);
}

int
openbsd_fini(void)
{
	if (__elfN(brand_inuse)(&obsd_brand))
		return (EBUSY);
	EVENTHANDLER_DEREGISTER(process_fork, obsd_fork_tag);
	return (__elfN(remove_brand_entry)(&obsd_brand) < 0 ? EINVAL : 0);
}
