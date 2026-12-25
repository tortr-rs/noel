#ifndef _SYS_CHAMESLE_H_
#define	_SYS_CHAMESLE_H_

#define	CHAMESLE_FARADAY_OFF	0
#define	CHAMESLE_FARADAY_ON	1
#define	CHAMESLE_FARADAY_STATUS	2

#define	CHAMESLE_FOOBAR_MAGIC	0x666f6f62U	/* "foob" */

#define	CHAMESLE_ORIGIN_ATTR	"chamesle.origin"	/* system namespace */

#ifdef _KERNEL
struct thread;
struct vnode;

extern int chamesle_faraday;
extern int chamesle_origin_enabled;

void	chamesle_origin_stamp(struct vnode *, struct thread *);
void	chamesle_family(struct vnode *, char *, size_t);
bool	chamesle_path_real(const char *);
#endif

#endif
