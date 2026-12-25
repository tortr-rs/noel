#ifndef _COMPAT_BSDPERS_H_
#define _COMPAT_BSDPERS_H_

struct bsdp_ts {
	int64_t	tv_sec;
	long	tv_nsec;
};

struct bsdp_tv {
	int64_t	tv_sec;
	long	tv_usec;
};

struct bsdp_itv {
	struct bsdp_tv it_interval, it_value;
};

struct bsdp_rusage {
	struct bsdp_tv ru_utime, ru_stime;
	long	ru_rest[14];
};

int	bsdp_ts_in(const void *, struct timespec *);
int	bsdp_ts_out(const struct timespec *, void *);
void	bsdp_ts_conv(struct bsdp_ts *, const struct timespec *);
int	bsdp_tv_in(const void *, struct timeval *);
int	bsdp_tv_out(const struct timeval *, void *);
int	bsdp_ru_out(const struct rusage *, void *);

struct bsdp_tod_args;
struct bsdp_adjtime_args;
struct bsdp_getitimer_args;
struct bsdp_setitimer_args;
struct bsdp_select_args;
struct bsdp_utimes_args;
struct bsdp_futimes_args;
struct bsdp_nanosleep_args;
struct bsdp_getrusage_args;
int	bsdp_gettimeofday(struct thread *, struct bsdp_tod_args *);
int	bsdp_settimeofday(struct thread *, struct bsdp_tod_args *);
int	bsdp_adjtime(struct thread *, struct bsdp_adjtime_args *);
int	bsdp_getitimer(struct thread *, struct bsdp_getitimer_args *);
int	bsdp_setitimer(struct thread *, struct bsdp_setitimer_args *);
int	bsdp_select(struct thread *, struct bsdp_select_args *);
int	bsdp_utimes(struct thread *, struct bsdp_utimes_args *);
int	bsdp_lutimes(struct thread *, struct bsdp_utimes_args *);
int	bsdp_futimes(struct thread *, struct bsdp_futimes_args *);
int	bsdp_nanosleep(struct thread *, struct bsdp_nanosleep_args *);
int	bsdp_getrusage(struct thread *, struct bsdp_getrusage_args *);

/* siginfo, as OpenBSD and NetBSD both lay out its first words */
#define	BSDP_SI_SIZE	128

struct bsdp_flag {
	int	from;
	int	to;
};

int	bsdp_flags(const struct bsdp_flag *, int);
int	bsdp_unflags(const struct bsdp_flag *, int);

int	bsdp_enosys(struct thread *, void *);
int	bsdp_yes(struct thread *, void *);
int	bsdp_quiet(struct thread *, void *);

int	bsdp_fpu_save(struct thread *, void *);
int	bsdp_fpu_restore(struct thread *, const void *);
int	bsdp_regs_ok(struct thread *, register_t rflags, register_t cs);

int	bsdp_thread_new(struct thread *, void *tls, register_t stack,
	    struct thread **);
void	bsdp_thread_run(struct thread *, struct thread *);

int	bsdp_umtx_wait(struct thread *, void *, u_int, const struct timespec *,
	    bool priv);
int	bsdp_umtx_wake(struct thread *, void *, int, bool priv);

int	bsdp_sa_in(struct sockaddr **, const void *, socklen_t, int af6);
void	bsdp_sa_out(void *, int af6);
int	bsdp_isatty(struct thread *, int);
int	bsdp_getpath(struct thread *, int, char *, size_t);
int	bsdp_control(struct mbuf **, const void *, socklen_t);

int	bsdp_dents(struct thread *, int fd, char *ubuf, size_t len,
	    int (*conv)(char *out, size_t left, const struct dirent *));

#ifdef __amd64__
#define	BSDP_SP(tf)	((tf)->tf_rsp)
#define	BSDP_AX(tf)	((tf)->tf_rax)
#define	BSDP_DX(tf)	((tf)->tf_rdx)
#define	BSDP_BX(tf)	((tf)->tf_rbx)
#define	BSDP_PC(tf)	((tf)->tf_rip)
#define	BSDP_FLAGS(tf)	((tf)->tf_rflags)
#else
#define	BSDP_SP(tf)	((tf)->tf_esp)
#define	BSDP_AX(tf)	((tf)->tf_eax)
#define	BSDP_DX(tf)	((tf)->tf_edx)
#define	BSDP_BX(tf)	((tf)->tf_ebx)
#define	BSDP_PC(tf)	((tf)->tf_eip)
#define	BSDP_FLAGS(tf)	((tf)->tf_eflags)
#endif

#ifdef __amd64__
#define	BSDP_EM		EM_X86_64
#define	BSDP_BITS	"64"
#define	BSDP_MAXUSER	VM_MAXUSER_ADDRESS_LA48
#define	BSDP_USRSTACK	USRSTACK_LA48
#define	BSDP_PSSTRINGS	PS_STRINGS_LA48
#define	BSDP_SVWIDTH	SV_LP64
#else
#define	BSDP_EM		EM_386
#define	BSDP_BITS	"32"
#define	BSDP_MAXUSER	VM_MAXUSER_ADDRESS
#define	BSDP_USRSTACK	USRSTACK
#define	BSDP_PSSTRINGS	PS_STRINGS
#define	BSDP_SVWIDTH	SV_ILP32
#endif

register_t	bsdp_tls(struct thread *);
void	bsdp_fpu_drop(struct thread *);

/* c args, w of them 64-bit: two slots each on i386 */
#define	BSDP_SLOTS(c, w)	((c) + (sizeof(long) == 4 ? (w) : 0))

#define	BSDP_E(n, f, c)	{ .sy_narg = (c), .sy_call = (sy_call_t *)(f), \
			    .sy_auevent = AUE_NULL, .sy_thrcnt = SY_THR_STATIC }

void	bsdp_fill(struct sysent *, int);
void	bsdp_retval(struct thread *, int);
void	bsdp_fork_retval(struct thread *);
extern int bsdp_debug;
struct bsdp_reboot_args;
int	bsdp_obsd_reboot(struct thread *, struct bsdp_reboot_args *);
int	bsdp_nbsd_reboot(struct thread *, struct bsdp_reboot_args *);
#define	BSDP_PC_ONE	(-1)
int	bsdp_pathconf(struct thread *, const short *, int, const char *, int,
	    int, int);
int	bsdp_map_code(struct proc *, const void *, size_t, vm_offset_t *);
int	bsdp_altroot(struct thread *, const char *);
extern char bsdp_obsd_root[], bsdp_nbsd_root[], bsdp_dfly_root[];

#endif
