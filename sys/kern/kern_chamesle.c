/*
 * Chamesle system calls: faraday, foobar, origin.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/capsicum.h>
#include <sys/chamesle.h>
#include <sys/disk.h>
#include <sys/extattr.h>
#include <sys/fcntl.h>
#include <sys/file.h>
#include <sys/jail.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/malloc.h>
#include <sys/mutex.h>
#include <sys/priv.h>
#include <sys/proc.h>
#include <sys/reboot.h>
#include <sys/sbuf.h>
#include <sys/sockio.h>
#include <sys/stat.h>
#include <sys/sx.h>
#include <sys/syscallsubr.h>
#include <sys/sysctl.h>
#include <sys/sysproto.h>
#include <sys/uio.h>
#include <sys/vnode.h>

#include <net/if.h>
#include <net/if_var.h>
#include <net/vnet.h>

SYSCTL_NODE(_kern, OID_AUTO, chamesle, CTLFLAG_RW | CTLFLAG_MPSAFE, 0,
    "Chamesle");

int chamesle_faraday;
SYSCTL_INT(_kern_chamesle, OID_AUTO, faraday, CTLFLAG_RD,
    &chamesle_faraday, 0, "Radio and bus kill switch is on");

static int foobar_armed;
SYSCTL_INT(_kern_chamesle, OID_AUTO, foobar_armed, CTLFLAG_RW | CTLFLAG_SECURE,
    &foobar_armed, 0, "Allow chamesle_foobar to wipe the disks");

static int foobar_dryrun;
SYSCTL_INT(_kern_chamesle, OID_AUTO, foobar_dryrun, CTLFLAG_RWTUN,
    &foobar_dryrun, 0, "chamesle_foobar only prints what it would wipe");

int chamesle_origin_enabled = 1;
SYSCTL_INT(_kern_chamesle, OID_AUTO, origin, CTLFLAG_RWTUN,
    &chamesle_origin_enabled, 0, "Record who creates each file");

#define	FOOBAR_CHUNK	(1024 * 1024)
#define	FOOBAR_EDGE	(64 * 1024 * 1024)

static bool
faraday_match(if_t ifp, void *arg __unused)
{

	return ((if_getflags(ifp) & IFF_LOOPBACK) == 0);
}

/* Like ifconfig down: the driver must hear it to power the radio off. */
static int
faraday_down(if_t ifp, void *arg __unused)
{
	struct ifreq ifr;
	int flags;

	if_down(ifp);
	flags = if_getflags(ifp);
	memset(&ifr, 0, sizeof(ifr));
	ifr.ifr_flags = flags & 0xffff;
	ifr.ifr_flagshigh = flags >> 16;
	(void)if_ioctl(ifp, SIOCSIFFLAGS, &ifr);
	return (0);
}

int
sys_chamesle_faraday(struct thread *td, struct chamesle_faraday_args *uap)
{
	int error;

	if (uap->mode == CHAMESLE_FARADAY_STATUS) {
		td->td_retval[0] = chamesle_faraday;
		return (0);
	}
	if (uap->mode != CHAMESLE_FARADAY_ON &&
	    uap->mode != CHAMESLE_FARADAY_OFF)
		return (EINVAL);
	if ((error = priv_check(td, PRIV_NET_SETIFFLAGS)) != 0)
		return (error);

	/* Off only lifts the lock; interfaces stay down until brought up. */
	if (uap->mode == CHAMESLE_FARADAY_OFF) {
		chamesle_faraday = 0;
		printf("chamesle: faraday off\n");
		return (0);
	}
	chamesle_faraday = 1;
	CURVNET_SET(TD_TO_VNET(td));
	error = if_foreach_sleep(faraday_match, NULL, faraday_down, NULL);
	CURVNET_RESTORE();
	printf("chamesle: faraday on by pid %d\n", td->td_proc->p_pid);
	td->td_retval[0] = 1;
	return (error);
}

static void
foobar_zero(struct thread *td, int fd, char *zero, off_t off, off_t len)
{
	struct uio auio;
	struct iovec aiov;

	for (; len > 0; off += aiov.iov_len, len -= aiov.iov_len) {
		aiov.iov_base = zero;
		aiov.iov_len = MIN(len, FOOBAR_CHUNK);
		auio.uio_iov = &aiov;
		auio.uio_iovcnt = 1;
		auio.uio_resid = aiov.iov_len;
		auio.uio_segflg = UIO_SYSSPACE;
		auio.uio_rw = UIO_WRITE;
		auio.uio_td = td;
		if (kern_pwritev(td, fd, &auio, off) != 0)
			return;
	}
}

/*
 * TRIM the whole disk, then zero both ends for disks that ignore TRIM:
 * that takes the partition tables, both GPT headers, superblocks and
 * GELI metadata.
 */
static void
foobar_wipe(struct thread *td, const char *name, char *zero)
{
	char path[SPECNAMELEN + 6];
	off_t size, range[2];
	int fd;

	snprintf(path, sizeof(path), "/dev/%s", name);
	if (kern_openat(td, AT_FDCWD, path, UIO_SYSSPACE, O_RDWR, 0) != 0) {
		printf("chamesle: foobar: cannot open %s\n", path);
		return;
	}
	fd = td->td_retval[0];
	if (kern_ioctl(td, fd, DIOCGMEDIASIZE, (caddr_t)&size) == 0) {
		printf("chamesle: foobar: %s, %jd bytes\n", path,
		    (intmax_t)size);
		range[0] = 0;
		range[1] = size;
		(void)kern_ioctl(td, fd, DIOCGDELETE, (caddr_t)range);
		foobar_zero(td, fd, zero, 0, MIN(size, FOOBAR_EDGE));
		if (size > FOOBAR_EDGE)
			foobar_zero(td, fd, zero, size - FOOBAR_EDGE,
			    FOOBAR_EDGE);
	}
	(void)kern_close(td, fd);
}

/*
 * Root only, the magic number, and kern.chamesle.foobar_armed=1, or
 * nothing happens. Power off without sync so no dirty buffer lands on
 * a wiped disk.
 */
int
sys_chamesle_foobar(struct thread *td, struct chamesle_foobar_args *uap)
{
	char disks[1024], *name, *next, *zero;
	size_t len;
	int error, flags;

	if ((error = priv_check(td, PRIV_REBOOT)) != 0)
		return (error);
	if (uap->magic != CHAMESLE_FOOBAR_MAGIC)
		return (EINVAL);
	if (!foobar_armed)
		return (EPERM);

	len = sizeof(disks) - 1;
	error = kernel_sysctlbyname(td, "kern.disks", disks, &len, NULL, 0,
	    NULL, 0);
	if (error != 0)
		return (error);
	disks[MIN(len, sizeof(disks) - 1)] = '\0';

	if (foobar_dryrun) {
		printf("chamesle: foobar dry run: would wipe \"%s\"\n", disks);
		foobar_armed = 0;
		return (0);
	}

	printf("chamesle: foobar by pid %d: \"%s\"\n", td->td_proc->p_pid,
	    disks);
	flags = 0x10;		/* let us write to mounted disks */
	(void)kernel_sysctlbyname(td, "kern.geom.debugflags", NULL, NULL,
	    &flags, sizeof(flags), NULL, 0);

	zero = malloc(FOOBAR_CHUNK, M_TEMP, M_WAITOK | M_ZERO);
	for (name = disks; name != NULL && *name != '\0'; name = next) {
		if ((next = strchr(name, ' ')) != NULL)
			*next++ = '\0';
		foobar_wipe(td, name, zero);
	}
	free(zero, M_TEMP);

	kern_reboot(RB_POWEROFF | RB_NOSYNC);
	return (0);
}

/*
 * Called from vn_open_cred() with the new vnode locked. Never wait for
 * proctree_lock inside a create: if it's busy, record the process alone.
 */
void
chamesle_origin_stamp(struct vnode *vp, struct thread *td)
{
	char buf[256];
	struct sbuf sb;
	struct proc *p;
	int i;

	sbuf_new(&sb, buf, sizeof(buf), SBUF_FIXEDLEN);
	sbuf_printf(&sb, "uid=%u time=%jd lineage=", td->td_ucred->cr_uid,
	    (intmax_t)time_second);
	p = td->td_proc;
	if (sx_try_slock(&proctree_lock)) {
		for (i = 0; p != NULL && i < 8; i++, p = p->p_pptr) {
			sbuf_printf(&sb, "%s%d:%s", i ? "<" : "", p->p_pid,
			    p->p_comm);
			if (p->p_pid <= 1)
				break;
		}
		sx_sunlock(&proctree_lock);
	} else
		sbuf_printf(&sb, "%d:%s", p->p_pid, p->p_comm);
	(void)sbuf_finish(&sb);
	(void)vn_extattr_set(vp, IO_NODELOCKED, EXTATTR_NAMESPACE_SYSTEM,
	    CHAMESLE_ORIGIN_ATTR, sbuf_len(&sb), sbuf_data(&sb), td);
	sbuf_delete(&sb);
}

/* the /compat/NAME a directory is in, whose libraries its programs want */
void
chamesle_family(struct vnode *dvp, char *buf, size_t len)
{
	char *path, *freepath, *e;

	buf[0] = '\0';
	if (vn_fullpath(dvp, &path, &freepath) != 0)
		return;
	if (strncmp(path, "/compat/", 8) == 0 && path[8] != '\0' &&
	    path[8] != '/') {
		if ((e = strchr(path + 8, '/')) != NULL)
			*e = '\0';
		if (strlcpy(buf, path, len) >= len)
			buf[0] = '\0';
	}
	free(freepath, M_TEMP);
}

/* what is the same for the programs of every family: not looked for in its root */
bool
chamesle_path_real(const char *p)
{
	static const char *const real[] = {
		"compat", "dev", "home", "media", "mnt", "root", "tmp",
	};
	size_t n;
	int i;

	while (*p == '/')
		p++;
	if (*p == '\0')
		return (true);
	if (strncmp(p, "etc/", 4) == 0)
		return (strcmp(p + 4, "resolv.conf") == 0 ||
		    strcmp(p + 4, "hosts") == 0 ||
		    strcmp(p + 4, "localtime") == 0);
	for (n = 0; p[n] != '\0' && p[n] != '/'; n++)
		;
	for (i = 0; i < nitems(real); i++)
		if (strlen(real[i]) == n && strncmp(p, real[i], n) == 0)
			return (true);
	return (false);
}

static const char *
origin_type(short type)
{

	switch (type) {
	case DTYPE_VNODE:	return ("file");
	case DTYPE_SOCKET:	return ("socket");
	case DTYPE_PIPE:	return ("pipe");
	case DTYPE_FIFO:	return ("fifo");
	case DTYPE_KQUEUE:	return ("kqueue");
	case DTYPE_PTS:		return ("pts");
	case DTYPE_DEV:		return ("device");
	case DTYPE_SHM:		return ("shm");
	case DTYPE_PROCDESC:	return ("process");
	case DTYPE_EVENTFD:	return ("eventfd");
	default:		return ("other");
	}
}

static void
origin_vnode(struct sbuf *sb, struct vnode *vp, struct thread *td)
{
	char made[256], *path, *freepath;
	struct vattr va;
	int len;

	if (vn_fullpath(vp, &path, &freepath) == 0) {
		sbuf_printf(sb, "path=%s\n", path);
		free(freepath, M_TEMP);
	}
	vn_lock(vp, LK_SHARED | LK_RETRY);
	if (VOP_GETATTR(vp, &va, td->td_ucred) == 0)
		sbuf_printf(sb, "owner=%u:%u mode=%04o\n", va.va_uid,
		    va.va_gid, va.va_mode & ALLPERMS);
	len = sizeof(made) - 1;
	if (vn_extattr_get(vp, IO_NODELOCKED, EXTATTR_NAMESPACE_SYSTEM,
	    CHAMESLE_ORIGIN_ATTR, &len, made, td) == 0) {
		made[MIN(len, (int)sizeof(made) - 1)] = '\0';
		sbuf_printf(sb, "%s\n", made);
	}
	VOP_UNLOCK(vp);
}

/* Returns the full length, copies at most len bytes, like snprintf. */
int
sys_chamesle_origin(struct thread *td, struct chamesle_origin_args *uap)
{
	struct sbuf *sb;
	struct file *fp;
	struct vnode *vp;
	size_t n;
	int error;

	if ((error = fget(td, uap->fd, &cap_fstat_rights, &fp)) != 0)
		return (error);
	sb = sbuf_new_auto();
	sbuf_printf(sb, "type=%s\n", origin_type(fp->f_type));
	if (fp->f_type == DTYPE_VNODE && (vp = fp->f_vnode) != NULL) {
		vref(vp);
		origin_vnode(sb, vp, td);
		vrele(vp);
	}
	fdrop(fp, td);

	if ((error = sbuf_finish(sb)) != 0)
		goto out;
	if (uap->buf != NULL && uap->len > 0) {
		n = MIN((size_t)sbuf_len(sb), uap->len - 1);
		if ((error = copyout(sbuf_data(sb), uap->buf, n)) != 0)
			goto out;
		if (subyte(uap->buf + n, 0) == -1) {
			error = EFAULT;
			goto out;
		}
	}
	td->td_retval[0] = sbuf_len(sb);
out:
	sbuf_delete(sb);
	return (error);
}
