#ifndef _LINUX_SIGNALFD_H_
#define	_LINUX_SIGNALFD_H_

int	linux_signalfd_common(struct thread *, int, const sigset_t *, int);

#endif
