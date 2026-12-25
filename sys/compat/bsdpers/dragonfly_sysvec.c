/*
 * DragonFly BSD's programs, amd64: their system call numbers, structures,
 * signal frames and lwps. DragonFly left FreeBSD at 4.8, so most calls are
 * ours by an older number.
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
#include <sys/imgact.h>
#include <sys/imgact_elf.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/mman.h>
#include <sys/module.h>
#include <sys/mount.h>
#include <sys/mutex.h>
#include <sys/proc.h>
#include <sys/ptrace.h>
#include <sys/reg.h>
#include <sys/resourcevar.h>
#include <sys/signalvar.h>
#include <sys/socket.h>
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

#define	DFLY_MAXSYSCALL	556
#define	DFLY_OSRELDATE	600402
#define	DFLY_KERN_STATIC_TLS_EXTRA 37	/* KERN_ARND here */
#define	CTL_LWKT	10

struct dfly_stat {
	uint64_t st_ino;
	uint32_t st_nlink;
	uint32_t st_dev;
	uint16_t st_mode;
	uint16_t st_pad;
	uint32_t st_uid;
	uint32_t st_gid;
	uint32_t st_rdev;
	struct timespec st_atim, st_mtim, st_ctim;
	int64_t	st_size;
	int64_t	st_blocks;
	uint32_t st_oldblksize;
	uint32_t st_flags;
	uint32_t st_gen;
	int32_t	st_lspare;
	int64_t	st_blksize;
	int64_t	st_qspare;
};
CTASSERT(sizeof(struct dfly_stat) == 128);

struct dfly_statfs {
	long	f_spare2, f_bsize, f_iosize, f_blocks, f_bfree, f_bavail;
	long	f_files, f_ffree;
	int32_t	f_fsid[2];
	uint32_t f_owner;
	int	f_type;
	int	f_flags;
	long	f_syncwrites, f_asyncwrites;
	char	f_fstypename[16];
	char	f_mntonname[80];
	long	f_syncreads, f_asyncreads;
	short	f_spares1;
	char	f_mntfromname[80];
	short	f_spares2;
	long	f_spare[2];
};

struct dfly_statvfs {
	u_long	f_bsize, f_frsize;
	uint64_t f_blocks, f_bfree, f_bavail, f_files, f_ffree, f_favail;
	u_long	f_fsid, f_flag, f_namemax;
	uint32_t f_owner;
	u_int	f_type;
	uint64_t f_syncreads, f_syncwrites, f_asyncreads, f_asyncwrites;
	char	f_uuids[32];
};

struct dfly_kevent {
	uintptr_t ident;
	short	filter;
	u_short	flags;
	u_int	fflags;
	intptr_t data;
	void	*udata;
};

struct dfly_mcontext {
	register_t mc_onstack;
	register_t mc_rdi, mc_rsi, mc_rdx, mc_rcx, mc_r8, mc_r9, mc_rax;
	register_t mc_rbx, mc_rbp, mc_r10, mc_r11, mc_r12, mc_r13, mc_r14;
	register_t mc_r15, mc_xflags, mc_trapno, mc_addr, mc_flags, mc_err;
	register_t mc_rip, mc_cs, mc_rflags, mc_rsp, mc_ss;
	u_int	mc_len, mc_fpformat, mc_ownedfp, mc_reserved, mc_unused[8];
	int	mc_fpregs[256];
} __aligned(64);
CTASSERT(sizeof(struct dfly_mcontext) == 1280);
#define	DFLY_FPFMT_XMM	0x10002
#define	DFLY_FPOWNED	0x20001
#define	DFLY_NOFP	0x20000

struct dfly_ucontext {
	sigset_t uc_sigmask;
	struct dfly_mcontext uc_mcontext;
	void	*uc_link;
	stack_t	uc_stack;
	void	*uc_cofunc, *uc_arg;
	int	uc_spare[4];
};

struct dfly_sigframe {
	void	*sf_handler;
	struct dfly_ucontext sf_uc;
	siginfo_t sf_si;
};
CTASSERT(offsetof(struct dfly_sigframe, sf_uc) == 64);

struct dfly_proc { vm_offset_t sigcode; };

static const struct bsdp_flag dfly_oflags[] = {
	{ 0x00020000, O_CLOEXEC },
	{ 0x08000000, O_DIRECTORY },
	{ 0x00040000, 0 }, { 0x00080000, 0 }, { 0x00100000, 0 },
	{ 0x00200000, 0 }, { 0x00400000, 0 }, { 0x00800000, 0 },
	{ 0x01000000, 0 }, { 0x02000000, 0 }, { 0x04000000, 0 },
	{ 0, 0 }
};

static const struct bsdp_flag dfly_atflags[] = {
	{ 1, AT_SYMLINK_NOFOLLOW },
	{ 2, AT_REMOVEDIR },
	{ 4, AT_EACCESS },
	{ 8, AT_SYMLINK_FOLLOW },
	{ 0, 0 }
};

static const struct bsdp_flag dfly_mapflags[] = {
	{ 0x00080, 0 },		/* MAP_INHERIT */
	{ 0x00200, 0 },		/* MAP_HASSEMAPHORE */
	{ 0x02000, 0 },		/* MAP_VPAGETABLE */
	{ 0x10000, MAP_FIXED | MAP_EXCL },	/* MAP_TRYFIXED */
	{ 0x40000, 0 },		/* MAP_SIZEALIGN, below */
	{ 0, 0 }
};

static int
dfly_at(int f)
{
	return (bsdp_flags(dfly_atflags, f));
}

static int
dfly_fd(long fd)
{
	return ((u_int)fd == 0xFFFAFDCD ? AT_FDCWD : (int)fd);
}

/* ---- files ---- */

struct dfly_open_args { char *path; long flags; long mode; };
struct dfly_openat_args { long fd; char *path; long flags; long mode; };

static int
dfly_open(struct thread *td, struct dfly_open_args *a)
{
	return (kern_openat(td, AT_FDCWD, a->path, UIO_USERSPACE,
	    bsdp_flags(dfly_oflags, a->flags), a->mode));
}

static int
dfly_openat(struct thread *td, struct dfly_openat_args *a)
{
	return (kern_openat(td, dfly_fd(a->fd), a->path, UIO_USERSPACE,
	    bsdp_flags(dfly_oflags, a->flags), a->mode));
}

static int
dfly_copystat(const struct stat *sb, void *ub)
{
	struct dfly_stat o;

	bzero(&o, sizeof(o));
	o.st_ino = sb->st_ino;
	o.st_nlink = sb->st_nlink;
	o.st_dev = sb->st_dev;
	o.st_mode = sb->st_mode;
	o.st_uid = sb->st_uid;
	o.st_gid = sb->st_gid;
	o.st_rdev = sb->st_rdev;
	o.st_atim = sb->st_atim;
	o.st_mtim = sb->st_mtim;
	o.st_ctim = sb->st_ctim;
	o.st_size = sb->st_size;
	o.st_blocks = sb->st_blocks;
	o.st_oldblksize = o.st_blksize = sb->st_blksize;
	o.st_flags = sb->st_flags;
	o.st_gen = sb->st_gen;
	return (copyout(&o, ub, sizeof(o)));
}

struct dfly_fstat_args { long fd; void *sb; };
struct dfly_stat_args { char *path; void *sb; };
struct dfly_fstatat_args { long fd; char *path; void *sb; long flag; };

static int
dfly_fstat(struct thread *td, struct dfly_fstat_args *a)
{
	struct stat sb;
	int error;

	if ((error = kern_fstat(td, a->fd, &sb)) != 0)
		return (error);
	return (dfly_copystat(&sb, a->sb));
}

static int
dfly_statat(struct thread *td, int flag, int fd, char *path, void *ub)
{
	struct stat sb;
	int error;

	if ((error = kern_statat(td, flag, fd, path, UIO_USERSPACE, &sb)) != 0)
		return (error);
	return (dfly_copystat(&sb, ub));
}

static int
dfly_dostat(struct thread *td, struct dfly_stat_args *a)
{
	return (dfly_statat(td, 0, AT_FDCWD, a->path, a->sb));
}

static int
dfly_lstat(struct thread *td, struct dfly_stat_args *a)
{
	return (dfly_statat(td, AT_SYMLINK_NOFOLLOW, AT_FDCWD, a->path, a->sb));
}

static int
dfly_fstatat(struct thread *td, struct dfly_fstatat_args *a)
{
	return (dfly_statat(td, dfly_at(a->flag), dfly_fd(a->fd), a->path,
	    a->sb));
}

static int
dfly_copystatfs(const struct statfs *sf, struct dfly_statfs *ub)
{
	struct dfly_statfs o;

	bzero(&o, sizeof(o));
	o.f_bsize = sf->f_bsize;
	o.f_iosize = sf->f_iosize;
	o.f_blocks = sf->f_blocks;
	o.f_bfree = sf->f_bfree;
	o.f_bavail = sf->f_bavail;
	o.f_files = sf->f_files;
	o.f_ffree = sf->f_ffree;
	memcpy(o.f_fsid, &sf->f_fsid, sizeof(o.f_fsid));
	o.f_owner = sf->f_owner;
	o.f_type = sf->f_type;
	o.f_flags = sf->f_flags;
	o.f_syncwrites = sf->f_syncwrites;
	o.f_asyncwrites = sf->f_asyncwrites;
	o.f_syncreads = sf->f_syncreads;
	o.f_asyncreads = sf->f_asyncreads;
	strlcpy(o.f_fstypename, sf->f_fstypename, sizeof(o.f_fstypename));
	strlcpy(o.f_mntonname, sf->f_mntonname, sizeof(o.f_mntonname));
	strlcpy(o.f_mntfromname, sf->f_mntfromname, sizeof(o.f_mntfromname));
	return (copyout(&o, ub, sizeof(o)));
}

static int
dfly_copystatvfs(const struct statfs *sf, struct dfly_statvfs *ub)
{
	struct dfly_statvfs o;

	bzero(&o, sizeof(o));
	o.f_bsize = sf->f_iosize;
	o.f_frsize = sf->f_bsize;
	o.f_blocks = sf->f_blocks;
	o.f_bfree = sf->f_bfree;
	o.f_bavail = sf->f_bavail < 0 ? 0 : sf->f_bavail;
	o.f_files = sf->f_files;
	o.f_ffree = o.f_favail = sf->f_ffree < 0 ? 0 : sf->f_ffree;
	o.f_fsid = (uint32_t)sf->f_fsid.val[0];
	o.f_flag = (sf->f_flags & MNT_RDONLY ? 1 : 0) |
	    (sf->f_flags & MNT_NOSUID ? 2 : 0);
	o.f_namemax = sf->f_namemax;
	o.f_owner = sf->f_owner;
	o.f_type = sf->f_type;
	return (copyout(&o, ub, sizeof(o)));
}

struct dfly_statfs_args { union { char *path; long fd; } u; void *buf; };

static int
dfly_dostatfs(struct thread *td, struct dfly_statfs_args *a, bool byfd,
    bool vfs)
{
	struct statfs *sf;
	int error;

	sf = malloc(sizeof(*sf), M_STATFS, M_WAITOK);
	error = byfd ? kern_fstatfs(td, a->u.fd, sf) :
	    kern_statfs(td, a->u.path, UIO_USERSPACE, sf);
	if (error == 0)
		error = vfs ? dfly_copystatvfs(sf, a->buf) :
		    dfly_copystatfs(sf, a->buf);
	free(sf, M_STATFS);
	return (error);
}

static int
dfly_statfs(struct thread *td, struct dfly_statfs_args *a)
{
	return (dfly_dostatfs(td, a, false, false));
}

static int
dfly_fstatfs(struct thread *td, struct dfly_statfs_args *a)
{
	return (dfly_dostatfs(td, a, true, false));
}

static int
dfly_statvfs(struct thread *td, struct dfly_statfs_args *a)
{
	return (dfly_dostatfs(td, a, false, true));
}

static int
dfly_fstatvfs(struct thread *td, struct dfly_statfs_args *a)
{
	return (dfly_dostatfs(td, a, true, true));
}

static int
dfly_mounts(struct thread *td, struct dfly_statfs *ub, struct dfly_statvfs *uv,
    size_t max, int flags)
{
	struct statfs *buf = NULL;
	size_t count, i;
	int error;

	max = MIN(max, 4096);
	error = kern_getfsstat(td, &buf, max * sizeof(struct statfs), &count,
	    UIO_SYSSPACE, flags == MNT_NOWAIT ? MNT_NOWAIT : MNT_WAIT);
	for (i = 0; error == 0 && i < count && i < max; i++) {
		if (ub != NULL)
			error = dfly_copystatfs(&buf[i], &ub[i]);
		if (error == 0 && uv != NULL)
			error = dfly_copystatvfs(&buf[i], &uv[i]);
	}
	if (error == 0)
		td->td_retval[0] = count;
	free(buf, M_STATFS);
	return (error);
}

struct dfly_getfsstat_args { struct dfly_statfs *buf; long bufsize; long flags; };

static int
dfly_getfsstat(struct thread *td, struct dfly_getfsstat_args *a)
{
	if (a->bufsize < 0)
		return (EINVAL);
	return (dfly_mounts(td, a->buf, NULL, a->buf == NULL ? 0 :
	    a->bufsize / sizeof(struct dfly_statfs), a->flags));
}

struct dfly_getvfsstat_args { struct dfly_statfs *buf; struct dfly_statvfs *vbuf; long vbufsize; long flags; };

static int
dfly_getvfsstat(struct thread *td, struct dfly_getvfsstat_args *a)
{
	if (a->vbufsize < 0)
		return (EINVAL);
	return (dfly_mounts(td, a->buf, a->vbuf, a->vbuf == NULL ? 0 :
	    a->vbufsize / sizeof(struct dfly_statvfs), a->flags));
}

/* ino, u16 namlen, u8 type, u8, u32, the name; no offset and no length */
static int
dfly_dirent(char *out, size_t left, const struct dirent *d)
{
	size_t len = roundup2(16 + d->d_namlen + 1, 8);

	if (len > left)
		return (-1);
	bzero(out, len);
	memcpy(out, &d->d_fileno, 8);
	memcpy(out + 8, &d->d_namlen, 2);
	out[10] = d->d_type;
	memcpy(out + 16, d->d_name, d->d_namlen);
	return (len);
}

struct dfly_getdirentries_args { long fd; char *buf; u_long len; long *basep; };

static int
dfly_getdirentries(struct thread *td, struct dfly_getdirentries_args *a)
{
	long base = 0;
	int error;

	if ((error = kern_lseek(td, a->fd, 0, SEEK_CUR)) == 0)
		base = td->td_uretoff.tdu_off;
	td->td_retval[0] = td->td_retval[1] = 0;
	error = bsdp_dents(td, a->fd, a->buf, (u_int)a->len, dfly_dirent);
	if (error == 0 && a->basep != NULL)
		error = copyout(&base, a->basep, sizeof(base));
	return (error);
}

static int
dfly_getdents(struct thread *td, struct dfly_getdirentries_args *a)
{
	return (bsdp_dents(td, a->fd, a->buf, a->len, dfly_dirent));
}

struct dfly_at_args { long fd; char *path; long a; long b; long c; };

static int
dfly_fchmodat(struct thread *td, struct dfly_at_args *a)
{
	return (kern_fchmodat(td, dfly_fd(a->fd), a->path, UIO_USERSPACE,
	    a->a, dfly_at(a->b)));
}

static int
dfly_fchownat(struct thread *td, struct dfly_at_args *a)
{
	return (kern_fchownat(td, dfly_fd(a->fd), a->path, UIO_USERSPACE,
	    a->a, a->b, dfly_at(a->c)));
}

static int
dfly_faccessat(struct thread *td, struct dfly_at_args *a)
{
	return (kern_accessat(td, dfly_fd(a->fd), a->path, UIO_USERSPACE,
	    dfly_at(a->b), a->a));
}

static int
dfly_unlinkat(struct thread *td, struct dfly_at_args *a)
{
	int fd = dfly_fd(a->fd);

	if (a->a & 2)
		return (kern_frmdirat(td, fd, a->path, FD_NONE, UIO_USERSPACE,
		    0));
	return (kern_funlinkat(td, fd, a->path, FD_NONE, UIO_USERSPACE, 0, 0));
}

static int
dfly_mkdirat(struct thread *td, struct dfly_at_args *a)
{
	return (kern_mkdirat(td, dfly_fd(a->fd), a->path, UIO_USERSPACE,
	    a->a));
}

static int
dfly_mkfifoat(struct thread *td, struct dfly_at_args *a)
{
	return (kern_mkfifoat(td, dfly_fd(a->fd), a->path, UIO_USERSPACE,
	    a->a));
}

static int
dfly_mknodat(struct thread *td, struct dfly_at_args *a)
{
	return (kern_mknodat(td, dfly_fd(a->fd), a->path, UIO_USERSPACE,
	    a->a, a->b));
}

struct dfly_mknod_args { char *path; long mode; long dev; };

static int
dfly_mknod(struct thread *td, struct dfly_mknod_args *a)
{
	return (kern_mknodat(td, AT_FDCWD, a->path, UIO_USERSPACE, a->mode,
	    a->dev));
}

struct dfly_renameat_args { long fd; char *old; long newfd; char *new; long flag; };

static int
dfly_renameat(struct thread *td, struct dfly_renameat_args *a)
{
	return (kern_renameat(td, dfly_fd(a->fd), a->old, dfly_fd(a->newfd),
	    a->new, UIO_USERSPACE, 0));
}

static int
dfly_linkat(struct thread *td, struct dfly_renameat_args *a)
{
	return (kern_linkat(td, dfly_fd(a->fd), dfly_fd(a->newfd), a->old,
	    a->new, UIO_USERSPACE, dfly_at(a->flag)));
}

struct dfly_symlinkat_args { char *path1; long fd; char *path2; };

static int
dfly_symlinkat(struct thread *td, struct dfly_symlinkat_args *a)
{
	return (kern_symlinkat(td, a->path1, dfly_fd(a->fd), a->path2,
	    UIO_USERSPACE));
}

struct dfly_readlinkat_args { long fd; char *path; char *buf; size_t len; };

static int
dfly_readlinkat(struct thread *td, struct dfly_readlinkat_args *a)
{
	return (kern_readlinkat(td, dfly_fd(a->fd), a->path, UIO_USERSPACE,
	    a->buf, UIO_USERSPACE, a->len));
}

struct dfly_utimensat_args { long fd; char *path; struct timespec *ts; long flag; };

static int
dfly_utimensat(struct thread *td, struct dfly_utimensat_args *a)
{
	return (kern_utimensat(td, dfly_fd(a->fd), a->path, UIO_USERSPACE,
	    a->ts, UIO_USERSPACE, dfly_at(a->flag)));
}

struct dfly_realpath_args { char *path; char *buf; size_t len; };

static int
dfly_realpath(struct thread *td, struct dfly_realpath_args *a)
{
	struct __realpathat_args b = {
		.fd = AT_FDCWD, .path = a->path, .buf = a->buf, .size = a->len,
	};
	char *p;
	size_t n;
	int error;

	if ((error = sys___realpathat(td, &b)) != 0)
		return (error);
	p = malloc(MAXPATHLEN, M_TEMP, M_WAITOK);
	error = copyinstr(a->buf, p, MAXPATHLEN, &n);
	free(p, M_TEMP);
	if (error == 0)
		td->td_retval[0] = n - 1;
	return (error);
}

struct dfly_pread_args { long fd; void *buf; size_t len; long flags; off_t off; };

static int
dfly_pread(struct thread *td, struct dfly_pread_args *a)
{
	if (a->off == -1) {
		struct read_args b = { .fd = a->fd, .buf = a->buf,
		    .nbyte = a->len };
		return (sys_read(td, &b));
	}
	return (kern_pread(td, a->fd, a->buf, a->len, a->off));
}

static int
dfly_pwrite(struct thread *td, struct dfly_pread_args *a)
{
	if (a->off == -1) {
		struct write_args b = { .fd = a->fd, .buf = a->buf,
		    .nbyte = a->len };
		return (sys_write(td, &b));
	}
	return (kern_pwrite(td, a->fd, a->buf, a->len, a->off));
}

static int
dfly_prwv(struct thread *td, struct dfly_pread_args *a, bool wr)
{
	struct uio *u;
	int error;

	if ((error = copyinuio(a->buf, (u_int)a->len, &u)) != 0)
		return (error);
	if (a->off == -1)
		error = wr ? kern_writev(td, a->fd, u) :
		    kern_readv(td, a->fd, u);
	else
		error = wr ? kern_pwritev(td, a->fd, u, a->off) :
		    kern_preadv(td, a->fd, u, a->off);
	freeuio(u);
	return (error);
}

static int
dfly_preadv(struct thread *td, struct dfly_pread_args *a)
{
	return (dfly_prwv(td, a, false));
}

static int
dfly_pwritev(struct thread *td, struct dfly_pread_args *a)
{
	return (dfly_prwv(td, a, true));
}

struct dfly_lseek_args { long fd; long pad; off_t off; long whence; };
struct dfly_truncate_args { union { char *path; long fd; } u; long pad; off_t len; };

static int
dfly_lseek(struct thread *td, struct dfly_lseek_args *a)
{
	return (kern_lseek(td, a->fd, a->off, a->whence));
}

static int
dfly_truncate(struct thread *td, struct dfly_truncate_args *a)
{
	return (kern_truncate(td, a->u.path, UIO_USERSPACE, a->len));
}

static int
dfly_ftruncate(struct thread *td, struct dfly_truncate_args *a)
{
	return (kern_ftruncate(td, a->u.fd, a->len));
}

static int
dfly_pipe(struct thread *td, void *a)
{
	int fds[2], error;

	if ((error = kern_pipe(td, fds, 0, NULL, NULL)) != 0)
		return (error);
	td->td_retval[0] = fds[0];
	td->td_retval[1] = fds[1];
	return (0);
}

struct dfly_closefrom_args { long fd; };

static int
dfly_closefrom(struct thread *td, struct dfly_closefrom_args *a)
{
	return (kern_close_range(td, 0, MAX((int)a->fd, 0), ~0U));
}

struct dfly_fcntl_args { long fd; long cmd; long arg; };

/* 7 to 10 are the old lock calls and F_DUP2FD, which we still know */
static int
dfly_fcntl(struct thread *td, struct dfly_fcntl_args *a)
{
	struct fcntl_args b = { .fd = a->fd, .cmd = a->cmd, .arg = a->arg };

	if (a->cmd == 19) {	/* F_GETPATH */
		return (bsdp_getpath(td, a->fd, (char *)a->arg, MAXPATHLEN));
	}
	if (a->cmd > 18)
		return (EINVAL);
	if (a->cmd == F_SETFL)
		b.arg = bsdp_flags(dfly_oflags, a->arg);
	return (sys_fcntl(td, &b));
}

/* ---- memory ---- */

struct dfly_mmap_args { void *addr; size_t len; long prot; long flags; long fd; long pad; off_t off; };

static int
dfly_mmap(struct thread *td, struct dfly_mmap_args *a)
{
	int flags = bsdp_flags(dfly_mapflags, a->flags), error;

	if ((a->flags & 0x40000) != 0 && powerof2(a->len) &&
	    a->len > PAGE_SIZE)
		flags |= MAP_ALIGNED(flsl(a->len) - 1);
	error = kern_mmap(td, &(struct mmap_req){
	    .mr_hint = (uintptr_t)a->addr, .mr_len = a->len,
	    .mr_prot = a->prot, .mr_flags = flags,
	    .mr_fd = flags & MAP_ANON ? -1 : a->fd,
	    .mr_pos = flags & MAP_ANON ? 0 : a->off });
	/*
	 * libthread_xu's guard page below the first stack: what we keep free
	 * for the stack to grow into is one already.
	 */
	if (error != 0 && (a->flags & 0x10000) != 0 && a->prot == PROT_NONE &&
	    (u_long)a->addr < BSDP_USRSTACK &&
	    (u_long)a->addr >= BSDP_USRSTACK - maxssiz) {
		td->td_retval[0] = (register_t)a->addr;
		error = 0;
	}
	if (error != 0 && bsdp_debug)
		printf("%s[%d]: mmap(%p, %#zx, %ld, %#lx, %ld, %#jx) = %d\n",
		    td->td_proc->p_comm, td->td_proc->p_pid, a->addr, a->len,
		    a->prot, a->flags, a->fd, (uintmax_t)a->off, error);
	return (error);
}

/* ---- sysctl: mostly our numbers ---- */

struct dfly_sysctl_args { int *name; u_long namelen; void *old; size_t *oldlenp; void *new; size_t newlen; };

static int
dfly_sysctl(struct thread *td, struct dfly_sysctl_args *a)
{
	struct __sysctl_args b = {
		.name = a->name, .namelen = (u_int)a->namelen, .old = a->old,
		.oldlenp = a->oldlenp, .new = a->new, .newlen = a->newlen,
	};
	int name[CTL_MAXNAME], val, error;
	size_t j, n = sizeof(val);

	if (b.namelen < 2 || b.namelen > CTL_MAXNAME)
		return (EINVAL);
	if ((error = copyin(a->name, name, b.namelen * sizeof(int))) != 0)
		return (error);
	if (name[0] == CTL_LWKT)	/* ours are the drivers' own */
		return (ENOENT);
	if (name[0] == CTL_KERN) {
		switch (name[1]) {
		case KERN_OSRELDATE:
			val = DFLY_OSRELDATE;
			goto give;
		case DFLY_KERN_STATIC_TLS_EXTRA:
			val = 6144;
			goto give;
		case KERN_PROC:
			if (b.namelen < 4)
				return (ENOENT);
			if ((name[2] & ~0xf0) == 9)
				name[2] = KERN_PROC_PATHNAME;
			else if ((name[2] & ~0xf0) == 8)
				name[2] = KERN_PROC_CWD;
			else if (name[2] != KERN_PROC_ARGS)
				return (ENOENT);	/* their kinfo_proc */
			break;
		case 13: case 36: case 38: case 39:
			return (ENOENT);
		}
	}
	error = userland_sysctl(td, name, b.namelen, a->old, a->oldlenp, 0,
	    a->new, a->newlen, &j, 0);
	if ((error == 0 || error == ENOMEM) && a->oldlenp != NULL) {
		int e2 = copyout(&j, a->oldlenp, sizeof(j));

		if (e2 != 0)
			error = e2;
	}
	return (error);
give:
	if (a->old != NULL && (error = copyout(&val, a->old, sizeof(val))) != 0)
		return (error);
	return (a->oldlenp != NULL ? copyout(&n, a->oldlenp, sizeof(n)) : 0);
}

/* ---- kevent ---- */

struct dfly_kevent_args { long fd; struct dfly_kevent *changelist; long nchanges; struct dfly_kevent *eventlist; long nevents; struct timespec *timeout; };

static int
dfly_filter(int f, bool out)
{
	static const struct { int theirs, ours; } t[] = {
		{ -8, EVFILT_READ }, { -9, EVFILT_USER }, { -10, EVFILT_FS },
	};
	int i;

	for (i = out ? 1 : 0; i < nitems(t); i++)
		if (f == (out ? t[i].ours : t[i].theirs))
			return (out ? t[i].theirs : t[i].ours);
	return (f);
}

static int
dfly_kev_in(void *arg, struct kevent *kevp, int count)
{
	struct dfly_kevent_args *a = arg;
	struct dfly_kevent o;
	int error, i;

	for (i = 0; i < count; i++) {
		if ((error = copyin(a->changelist++, &o, sizeof(o))) != 0)
			return (error);
		bzero(&kevp[i], sizeof(kevp[i]));
		kevp[i].ident = o.ident;
		kevp[i].filter = dfly_filter(o.filter, false);
		kevp[i].flags = o.flags;
		kevp[i].fflags = o.fflags;
		kevp[i].data = o.data;
		kevp[i].udata = o.udata;
	}
	return (0);
}

static int
dfly_kev_out(void *arg, struct kevent *kevp, int count)
{
	struct dfly_kevent_args *a = arg;
	struct dfly_kevent o;
	int error, i;

	for (i = 0; i < count; i++) {
		bzero(&o, sizeof(o));
		o.ident = kevp[i].ident;
		o.filter = dfly_filter(kevp[i].filter, true);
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
dfly_kevent(struct thread *td, struct dfly_kevent_args *a)
{
	struct kevent_copyops k_ops = {
		.arg = a,
		.k_copyout = dfly_kev_out,
		.k_copyin = dfly_kev_in,
		.kevent_size = sizeof(struct dfly_kevent),
	};
	struct timespec ts;
	int error;

	if (a->timeout != NULL &&
	    (error = copyin(a->timeout, &ts, sizeof(ts))) != 0)
		return (error);
	return (kern_kevent(td, a->fd, a->nchanges, a->nevents, &k_ops,
	    a->timeout != NULL ? &ts : NULL));
}

/* ---- signals: sigaction, the masks and siginfo are laid out as ours ---- */

/* call *(%rsp); lea 64(%rsp),%rdi; push $0; mov $344,%eax; syscall; hlt */
static const char dfly_sigcode[] = {
	0xff, 0x14, 0x24, 0x48, 0x8d, 0x7c, 0x24, 0x40, 0x6a, 0x00,
	0xb8, 0x58, 0x01, 0x00, 0x00, 0x0f, 0x05, 0xf4,
};

static void
dfly_sendsig(sig_t catcher, ksiginfo_t *ksi, sigset_t *mask)
{
	struct dfly_sigframe *sf;
	struct dfly_mcontext *mc;
	struct thread *td = curthread;
	struct proc *p = td->td_proc;
	struct sigacts *psp = p->p_sigacts;
	struct trapframe *tf = td->td_frame;
	register_t sp;
	int sig = ksi->ksi_signo, info, oonstack, error;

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

	sp = (sp - sizeof(*sf)) & ~63;
	sf = malloc(sizeof(*sf), M_TEMP, M_WAITOK | M_ZERO);
	mc = &sf->sf_uc.uc_mcontext;
	sf->sf_handler = catcher;
	sf->sf_uc.uc_sigmask = *mask;
	sf->sf_uc.uc_stack = td->td_sigstk;
	sf->sf_uc.uc_stack.ss_flags = (td->td_pflags & TDP_ALTSTACK) != 0 ?
	    (oonstack ? SS_ONSTACK : 0) : SS_DISABLE;
	mc->mc_onstack = oonstack;
	mc->mc_rdi = tf->tf_rdi;
	mc->mc_rsi = tf->tf_rsi;
	mc->mc_rdx = tf->tf_rdx;
	mc->mc_rcx = tf->tf_rcx;
	mc->mc_r8 = tf->tf_r8;
	mc->mc_r9 = tf->tf_r9;
	mc->mc_rax = tf->tf_rax;
	mc->mc_rbx = tf->tf_rbx;
	mc->mc_rbp = tf->tf_rbp;
	mc->mc_r10 = tf->tf_r10;
	mc->mc_r11 = tf->tf_r11;
	mc->mc_r12 = tf->tf_r12;
	mc->mc_r13 = tf->tf_r13;
	mc->mc_r14 = tf->tf_r14;
	mc->mc_r15 = tf->tf_r15;
	mc->mc_trapno = tf->tf_trapno;
	mc->mc_addr = tf->tf_addr;
	mc->mc_err = tf->tf_err;
	mc->mc_rip = tf->tf_rip;
	mc->mc_cs = tf->tf_cs;
	mc->mc_rflags = tf->tf_rflags;
	mc->mc_rsp = tf->tf_rsp;
	mc->mc_ss = tf->tf_ss;
	mc->mc_len = sizeof(*mc);
	mc->mc_fpformat = DFLY_FPFMT_XMM;
	mc->mc_ownedfp = DFLY_FPOWNED;
	sf->sf_si = ksi->ksi_info;
	sf->sf_si.si_signo = sig;
	error = copyout(sf, (void *)sp, sizeof(*sf));
	free(sf, M_TEMP);
	if (error != 0 || bsdp_fpu_save(td, (void *)(sp +
	    offsetof(struct dfly_sigframe, sf_uc.uc_mcontext.mc_fpregs))) != 0) {
		PROC_LOCK(p);
		sigexit(td, SIGILL);
	}
	bsdp_fpu_drop(td);

	tf->tf_rdi = sig;
	tf->tf_rsi = info ? sp + offsetof(struct dfly_sigframe, sf_si) :
	    ksi->ksi_code;
	tf->tf_rdx = sp + offsetof(struct dfly_sigframe, sf_uc);
	tf->tf_rcx = (register_t)ksi->ksi_addr;
	tf->tf_rsp = sp;
	tf->tf_rip = ((struct dfly_proc *)p->p_emuldata)->sigcode;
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

struct dfly_sigreturn_args { struct dfly_ucontext *uc; };

static int
dfly_sigreturn(struct thread *td, struct dfly_sigreturn_args *a)
{
	struct dfly_ucontext *uc;
	struct dfly_mcontext *mc;
	struct trapframe *tf = td->td_frame;
	int error;

	uc = malloc(sizeof(*uc), M_TEMP, M_WAITOK);
	mc = &uc->uc_mcontext;
	if ((error = copyin(a->uc, uc, sizeof(*uc))) != 0 ||
	    (error = bsdp_regs_ok(td, mc->mc_rflags, mc->mc_cs)) != 0)
		goto out;
	if (mc->mc_ownedfp != DFLY_NOFP && mc->mc_fpformat == DFLY_FPFMT_XMM) {
		if ((error = bsdp_fpu_restore(td,
		    a->uc->uc_mcontext.mc_fpregs)) != 0)
			goto out;
	} else
		bsdp_fpu_drop(td);
	tf->tf_rdi = mc->mc_rdi;
	tf->tf_rsi = mc->mc_rsi;
	tf->tf_rdx = mc->mc_rdx;
	tf->tf_rcx = mc->mc_rcx;
	tf->tf_r8 = mc->mc_r8;
	tf->tf_r9 = mc->mc_r9;
	tf->tf_rax = mc->mc_rax;
	tf->tf_rbx = mc->mc_rbx;
	tf->tf_rbp = mc->mc_rbp;
	tf->tf_r10 = mc->mc_r10;
	tf->tf_r11 = mc->mc_r11;
	tf->tf_r12 = mc->mc_r12;
	tf->tf_r13 = mc->mc_r13;
	tf->tf_r14 = mc->mc_r14;
	tf->tf_r15 = mc->mc_r15;
	tf->tf_rip = mc->mc_rip;
	tf->tf_cs = mc->mc_cs;
	tf->tf_rflags = mc->mc_rflags;
	tf->tf_rsp = mc->mc_rsp;
	tf->tf_ss = _udatasel;
	tf->tf_ds = _udatasel;
	tf->tf_es = _udatasel;
	tf->tf_fs = _ufssel;
	tf->tf_gs = _ugssel;
	tf->tf_flags = TF_HASSEGS;
	set_pcb_flags(td->td_pcb, PCB_FULL_IRET);
	kern_sigprocmask(td, SIG_SETMASK, &uc->uc_sigmask, NULL, 0);
	error = EJUSTRETURN;
out:
	free(uc, M_TEMP);
	return (error);
}

/* ---- threads: lwps, umtx, the TLS base ---- */

struct dfly_lwp_params { void *func; void *arg; void *stack; int *tid1; int *tid2; };
struct dfly_lwp_create_args { struct dfly_lwp_params *params; void *mask; };

static int
dfly_lwp_create(struct thread *td, struct dfly_lwp_create_args *a)
{
	struct dfly_lwp_params lp;
	struct thread *newtd;
	int error, tid;

	if ((error = copyin(a->params, &lp, sizeof(lp))) != 0)
		return (error);
	if (lp.stack == NULL || (u_long)lp.func >= VM_MAXUSER_ADDRESS)
		return (EINVAL);
	error = bsdp_thread_new(td, NULL, (register_t)lp.stack, &newtd);
	if (error != 0)
		return (error);
	newtd->td_frame->tf_rip = (register_t)lp.func;
	newtd->td_frame->tf_rdi = (register_t)lp.arg;
	set_pcb_flags(newtd->td_pcb, PCB_FULL_IRET);
	tid = newtd->td_tid;
	if (lp.tid1 != NULL)
		(void)copyout(&tid, lp.tid1, sizeof(tid));
	if (lp.tid2 != NULL)
		(void)copyout(&tid, lp.tid2, sizeof(tid));
	bsdp_thread_run(td, newtd);
	return (0);
}

static int
dfly_lwp_gettid(struct thread *td, void *a)
{
	td->td_retval[0] = td->td_tid;
	return (0);
}

struct dfly_lwp_kill_args { long pid; long tid; long sig; };

static int
dfly_lwp_kill(struct thread *td, struct dfly_lwp_kill_args *a)
{
	int pid = a->pid, tid = a->tid;

	if (tid == -1) {
		struct kill_args k = { .pid = pid == -1 ? td->td_proc->p_pid :
		    pid, .signum = a->sig };
		return (sys_kill(td, &k));
	}
	if (pid == -1 || pid == td->td_proc->p_pid) {
		struct thr_kill_args b = { .id = tid, .sig = a->sig };
		return (sys_thr_kill(td, &b));
	}
	struct thr_kill2_args c = { .pid = pid, .id = tid, .sig = a->sig };
	return (sys_thr_kill2(td, &c));
}

struct dfly_extexit_args { long how; long status; int *addr; };

static int
dfly_extexit(struct thread *td, struct dfly_extexit_args *a)
{
	int status = a->status, error;

	switch (a->how & 0xffff) {
	case 0:
		break;
	case 1:		/* EXTEXIT_SETINT: whoever joins waits on it */
		if ((error = copyout(&status, a->addr, sizeof(status))) != 0)
			return (error);
		break;
	default:
		return (EINVAL);
	}
	if ((a->how & 0xffff0000) == 0x10000) {
		umtx_thread_exit(td);
		kern_thr_exit(td);	/* comes back for the last one */
	}
	exit1(td, status, 0);
	return (0);
}

struct dfly_umtx_args { int *ptr; long val; long timeout; };

static int
dfly_umtx_sleep(struct thread *td, struct dfly_umtx_args *a)
{
	struct timespec ts;
	int us = a->timeout, error;

	if (((uintptr_t)a->ptr & 3) != 0)
		return (EFAULT);
	ts.tv_sec = us / 1000000;
	ts.tv_nsec = us % 1000000 * 1000;
	error = bsdp_umtx_wait(td, a->ptr, a->val, us > 0 ? &ts : NULL, false);
	return (error == EAGAIN ? EBUSY : error == ETIMEDOUT ? EWOULDBLOCK :
	    error);
}

static int
dfly_umtx_wakeup(struct thread *td, struct dfly_umtx_args *a)
{
	int error, n = a->val;

	error = bsdp_umtx_wake(td, a->ptr, n == 1 ? 1 : INT_MAX, false);
	td->td_retval[0] = 0;
	return (error);
}

struct dfly_tls_args { long which; void *info; size_t size; };
struct dfly_tls { void *base; long size; };

static int
dfly_set_tls(struct thread *td, struct dfly_tls_args *a)
{
	struct dfly_tls t;
	int error;

	if (a->which != 0 || a->size != sizeof(t))
		return (EINVAL);
	if ((error = copyin(a->info, &t, sizeof(t))) != 0)
		return (error);
	return (cpu_set_user_tls(td, t.base, 0));
}

static int
dfly_get_tls(struct thread *td, struct dfly_tls_args *a)
{
	struct dfly_tls t;

	if (a->which != 0 || a->size != sizeof(t))
		return (EINVAL);
	t.base = (void *)bsdp_tls(td);
	t.size = -1;
	return (copyout(&t, a->info, sizeof(t)));
}

/* ---- the table ---- */

#define	E(n, f, c)	[n] = BSDP_E(n, f, c)

static struct sysent dfly_sysent[DFLY_MAXSYSCALL] = {
	E(1, sys__exit, 1), E(2, sys_fork, 0), E(3, sys_read, 3),
	E(4, sys_write, 3), E(5, dfly_open, 3), E(6, sys_close, 1),
	E(7, sys_wait4, 4), E(9, sys_link, 2), E(10, sys_unlink, 1),
	E(12, sys_chdir, 1), E(13, sys_fchdir, 1), E(14, dfly_mknod, 3),
	E(15, sys_chmod, 2), E(16, sys_chown, 3), E(17, sys_break, 1),
	E(18, dfly_getfsstat, 3), E(20, sys_getpid, 0), E(22, sys_unmount, 2),
	E(23, sys_setuid, 1), E(24, sys_getuid, 0), E(25, sys_geteuid, 0),
	E(26, sys_ptrace, 4), E(27, sys_recvmsg, 3), E(28, sys_sendmsg, 3),
	E(29, sys_recvfrom, 6), E(30, sys_accept, 3), E(31, sys_getpeername, 3),
	E(32, sys_getsockname, 3), E(33, sys_access, 2), E(34, sys_chflags, 2),
	E(35, sys_fchflags, 2), E(36, sys_sync, 0), E(37, sys_kill, 2),
	E(39, sys_getppid, 0), E(41, sys_dup, 1), E(42, dfly_pipe, 0),
	E(43, sys_getegid, 0), E(45, sys_ktrace, 4), E(47, sys_getgid, 0),
	E(49, sys_getlogin, 2), E(50, sys_setlogin, 1), E(51, sys_acct, 1),
	E(53, sys_sigaltstack, 2), E(54, sys_ioctl, 3), E(56, sys_revoke, 1),
	E(57, sys_symlink, 2), E(58, sys_readlink, 3), E(59, sys_execve, 3),
	E(60, sys_umask, 1), E(61, sys_chroot, 1), E(65, sys_msync, 3),
	E(66, sys_vfork, 0), E(73, sys_munmap, 2), E(74, sys_mprotect, 3),
	E(75, sys_madvise, 3), E(78, sys_mincore, 3), E(79, sys_getgroups, 2),
	E(80, sys_setgroups, 2), E(81, sys_getpgrp, 0), E(82, sys_setpgid, 2),
	E(83, sys_setitimer, 3), E(86, sys_getitimer, 2),
	E(89, sys_getdtablesize, 0), E(90, sys_dup2, 2), E(92, dfly_fcntl, 3),
	E(93, sys_select, 5), E(95, sys_fsync, 1), E(96, sys_setpriority, 3),
	E(97, sys_socket, 3), E(98, sys_connect, 3), E(100, sys_getpriority, 2),
	E(104, sys_bind, 3), E(105, sys_setsockopt, 5), E(106, sys_listen, 2),
	E(116, sys_gettimeofday, 2), E(117, sys_getrusage, 2),
	E(118, sys_getsockopt, 5), E(120, sys_readv, 3), E(121, sys_writev, 3),
	E(122, sys_settimeofday, 2), E(123, sys_fchown, 3),
	E(124, sys_fchmod, 2), E(126, sys_setreuid, 2), E(127, sys_setregid, 2),
	E(128, sys_rename, 2), E(131, sys_flock, 2), E(132, sys_mkfifo, 2),
	E(133, sys_sendto, 6), E(134, sys_shutdown, 2),
	E(135, sys_socketpair, 4), E(136, sys_mkdir, 2), E(137, sys_rmdir, 1),
	E(138, sys_utimes, 2), E(140, sys_adjtime, 2), E(147, sys_setsid, 0),
	E(157, dfly_statfs, 2), E(158, dfly_fstatfs, 2),
	E(166, sys_rtprio, 3), E(173, dfly_pread, 5), E(174, dfly_pwrite, 5),
	E(181, sys_setgid, 1), E(182, sys_setegid, 1), E(183, sys_seteuid, 1),
	E(191, sys_pathconf, 2), E(192, sys_fpathconf, 2),
	E(194, sys_getrlimit, 2), E(195, sys_setrlimit, 2),
	E(197, dfly_mmap, 7), E(199, dfly_lseek, 4), E(200, dfly_truncate, 3),
	E(201, dfly_ftruncate, 3), E(202, dfly_sysctl, 6), E(203, sys_mlock, 2),
	E(204, sys_munlock, 2), E(206, sys_futimes, 2), E(207, sys_getpgid, 1),
	E(209, sys_poll, 3), E(221, sys_semget, 3), E(222, sys_semop, 3),
	E(225, sys_msgget, 2), E(226, sys_msgsnd, 4), E(227, sys_msgrcv, 5),
	E(228, sys_shmat, 3), E(230, sys_shmdt, 1), E(231, sys_shmget, 3),
	E(232, sys_clock_gettime, 2), E(233, sys_clock_settime, 2),
	E(234, sys_clock_getres, 2), E(240, sys_nanosleep, 2),
	E(241, sys_clock_nanosleep, 4), E(250, sys_minherit, 3),
	E(251, sys_rfork, 1), E(252, sys_poll, 3), E(253, sys_issetugid, 0),
	E(254, sys_lchown, 3), E(274, sys_lchmod, 2), E(275, sys_lchown, 3),
	E(276, sys_lutimes, 2), E(277, sys_msync, 3), E(289, dfly_preadv, 5),
	E(290, dfly_pwritev, 5), E(303, sys_modfind, 1), E(310, sys_getsid, 1),
	E(311, sys_setresuid, 3), E(312, sys_setresgid, 3),
	E(321, sys_sched_yield, 0), E(324, sys_mlockall, 1),
	E(325, sys_munlockall, 0), E(326, sys___getcwd, 2),
	E(327, sys_sched_setparam, 2), E(328, sys_sched_getparam, 2),
	E(329, sys_sched_setscheduler, 3), E(330, sys_sched_getscheduler, 1),
	E(331, sys_sched_yield, 0), E(332, sys_sched_get_priority_max, 1),
	E(333, sys_sched_get_priority_min, 1),
	E(334, sys_sched_rr_get_interval, 2), E(335, sys_utrace, 2),
	E(340, sys_sigprocmask, 3), E(341, sys_sigsuspend, 1),
	E(342, sys_sigaction, 3), E(343, sys_sigpending, 1),
	E(344, dfly_sigreturn, 1), E(345, sys_sigtimedwait, 3),
	E(346, sys_sigwaitinfo, 2), E(356, sys_extattr_set_file, 5),
	E(357, sys_extattr_get_file, 5), E(358, sys_extattr_delete_file, 3),
	E(360, sys_getresuid, 3), E(361, sys_getresgid, 3),
	E(362, sys_kqueue, 0), E(363, dfly_kevent, 6), E(390, sys_kenv, 4),
	E(391, sys_lchflags, 2), E(392, sys_uuidgen, 2),
	E(393, sys_sendfile, 7), E(451, bsdp_quiet, 4),
	E(469, dfly_umtx_sleep, 3), E(470, dfly_umtx_wakeup, 2),
	E(472, dfly_set_tls, 3), E(473, dfly_get_tls, 3),
	E(474, dfly_closefrom, 1), E(475, dfly_dostat, 2), E(476, dfly_fstat, 2),
	E(477, dfly_lstat, 2), E(479, dfly_getdirentries, 4),
	E(480, dfly_getdents, 3), E(481, bsdp_yes, 4), E(485, sys_madvise, 3),
	E(494, dfly_extexit, 3), E(495, dfly_lwp_create, 1),
	E(496, dfly_lwp_gettid, 0), E(497, dfly_lwp_kill, 3),
	E(498, bsdp_yes, 4), E(499, sys_pselect, 6), E(500, dfly_statvfs, 2),
	E(501, dfly_fstatvfs, 2), E(503, dfly_getvfsstat, 4), E(504, dfly_openat, 4),
	E(505, dfly_fstatat, 4), E(506, dfly_fchmodat, 4),
	E(507, dfly_fchownat, 5), E(508, dfly_unlinkat, 3),
	E(509, dfly_faccessat, 4), E(520, bsdp_yes, 3), E(521, bsdp_yes, 2),
	E(523, dfly_renameat, 4), E(524, dfly_mkdirat, 3),
	E(525, dfly_mkfifoat, 3), E(526, dfly_mknodat, 4),
	E(527, dfly_readlinkat, 4), E(528, dfly_symlinkat, 3),
	E(531, dfly_linkat, 5), E(532, sys_eaccess, 2),
	E(533, sys_lpathconf, 2), E(538, sys_pipe2, 2),
	E(539, dfly_utimensat, 4), E(540, sys_futimens, 2),
	E(541, sys_accept4, 4), E(542, bsdp_yes, 2), E(543, sys_ppoll, 4),
	E(544, bsdp_yes, 3), E(546, dfly_lwp_create, 2), E(548, sys_wait6, 6),
	E(550, sys_getrandom, 3), E(551, dfly_realpath, 3),
	E(552, sys_fexecve, 3), E(553, sys_posix_fallocate, 3),
	E(554, sys_fdatasync, 1), E(555, sys_futimesat, 3),
};

/* ---- exec ---- */

static int
dfly_auxargs(struct image_params *imgp, uintptr_t base)
{
	Elf_Auxargs *args = (Elf_Auxargs *)imgp->auxargs;
	Elf_Auxinfo v[12], *pos = v;
	int error;

	bzero(v, sizeof(v));
	AUXARGS_ENTRY(pos, AT_PHDR, args->phdr);
	AUXARGS_ENTRY(pos, AT_PHENT, args->phent);
	AUXARGS_ENTRY(pos, AT_PHNUM, args->phnum);
	AUXARGS_ENTRY(pos, AT_PAGESZ, args->pagesz);
	AUXARGS_ENTRY(pos, AT_BASE, args->base);
	AUXARGS_ENTRY(pos, AT_FLAGS, args->flags);
	AUXARGS_ENTRY(pos, AT_ENTRY, args->entry);
	if (imgp->execpathp != 0)
		AUXARGS_ENTRY_PTR(pos, AT_EXECPATH, imgp->execpathp);
	AUXARGS_ENTRY(pos, AT_OSRELDATE, DFLY_OSRELDATE);
	AUXARGS_ENTRY(pos, AT_NULL, 0);
	free(imgp->auxargs, M_TEMP);
	imgp->auxargs = NULL;
	error = copyout(v, (void *)base, sizeof(v));
	return (error);
}

static void
dfly_proc_free(struct proc *p)
{
	void *dp = p->p_emuldata;

	p->p_emuldata = NULL;
	free(dp, M_TEMP);
}

static int
dfly_fixup(uintptr_t *stack_base, struct image_params *imgp)
{
	struct dfly_proc *dp;
	int error;

	if ((error = __elfN(freebsd_fixup)(stack_base, imgp)) != 0)
		return (error);
	dp = malloc(sizeof(*dp), M_TEMP, M_WAITOK | M_ZERO);
	if ((error = bsdp_map_code(imgp->proc, dfly_sigcode,
	    sizeof(dfly_sigcode), &dp->sigcode)) != 0) {
		free(dp, M_TEMP);
		return (error);
	}
	imgp->proc->p_emuldata = dp;
	return (0);
}

static int
dfly_onexec(struct proc *p, struct image_params *imgp)
{
	return (bsdp_altroot(curthread, bsdp_dfly_root));
}

static void
dfly_onexec_old(struct thread *td)
{
	exec_onexec_old(td);
	pwd_altroot_clear(td);
	dfly_proc_free(td->td_proc);
}

static void
dfly_onexit(struct proc *p)
{
	exit_onexit(p);
	dfly_proc_free(p);
}

static struct sysentvec dfly_sysvec = {
	.sv_size	= DFLY_MAXSYSCALL,
	.sv_table	= dfly_sysent,
	.sv_fixup	= dfly_fixup,
	.sv_sendsig	= dfly_sendsig,
	.sv_name	= "DragonFly ELF64",
	.sv_coredump	= __elfN(coredump),
	.sv_elf_core_osabi = ELFOSABI_NONE,
	.sv_elf_core_abi_vendor = "DragonFly",
	.sv_elf_core_prepare_notes = __elfN(prepare_notes),
	.sv_minsigstksz	= MINSIGSTKSZ,
	.sv_minuser	= VM_MIN_ADDRESS,
	.sv_maxuser	= BSDP_MAXUSER,
	.sv_usrstack	= BSDP_USRSTACK,
	.sv_psstrings	= BSDP_PSSTRINGS,
	.sv_psstringssz	= sizeof(struct ps_strings),
	.sv_stackprot	= VM_PROT_READ | VM_PROT_WRITE,
	.sv_copyout_auxargs = dfly_auxargs,
	.sv_copyout_strings = exec_copyout_strings,
	.sv_setregs	= exec_setregs,
	/* no SV_ASLR: their ld-elf.so works out page counts in an int */
	.sv_flags	= SV_ABI_DRAGONFLY | SV_LP64,
	.sv_set_syscall_retval = bsdp_retval,
	.sv_fetch_syscall_args = cpu_fetch_syscall_args,
	.sv_onexec	= dfly_onexec,
	.sv_onexec_old	= dfly_onexec_old,
	.sv_onexit	= dfly_onexit,
	.sv_set_fork_retval = bsdp_fork_retval,
	.sv_regset_begin = SET_BEGIN(__elfN(regset)),
	.sv_regset_end	= SET_LIMIT(__elfN(regset)),
};

static void
dfly_fork(void *arg, struct proc *p1, struct proc *p2, int flags)
{
	struct dfly_proc *dp;

	if (p1->p_sysent != &dfly_sysvec || p1->p_emuldata == NULL)
		return;
	dp = malloc(sizeof(*dp), M_TEMP, M_WAITOK);
	*dp = *(struct dfly_proc *)p1->p_emuldata;
	p2->p_emuldata = dp;
}

static const Elf_Brandnote dfly_brandnote = {
	.hdr.n_namesz	= sizeof("DragonFly"),
	.hdr.n_descsz	= 4,
	.hdr.n_type	= 1,
	.vendor		= "DragonFly",
};

static char dfly_interp[MAXPATHLEN];

static Elf_Brandinfo dfly_brand = {
	.brand		= ELFOSABI_NONE,
	.machine	= EM_X86_64,
	.compat_3_brand	= "DragonFly",
	.interp_path	= "/libexec/ld-elf.so.2",
	.interp_newpath	= dfly_interp,
	.sysvec		= &dfly_sysvec,
	.brand_note	= &dfly_brandnote,
	.flags		= BI_CAN_EXEC_DYN | BI_BRAND_NOTE_MANDATORY,
};

static eventhandler_tag dfly_fork_tag;

int	dragonfly_init(void);
int	dragonfly_fini(void);

int
dragonfly_init(void)
{
	bsdp_fill(dfly_sysent, DFLY_MAXSYSCALL);
	snprintf(dfly_interp, sizeof(dfly_interp), "%s/libexec/ld-elf.so.2",
	    bsdp_dfly_root);
	dfly_fork_tag = EVENTHANDLER_REGISTER(process_fork, dfly_fork, NULL,
	    EVENTHANDLER_PRI_ANY);
	return (__elfN(insert_brand_entry)(&dfly_brand) < 0 ? EINVAL : 0);
}

int
dragonfly_fini(void)
{
	if (__elfN(brand_inuse)(&dfly_brand))
		return (EBUSY);
	EVENTHANDLER_DEREGISTER(process_fork, dfly_fork_tag);
	return (__elfN(remove_brand_entry)(&dfly_brand) < 0 ? EINVAL : 0);
}
