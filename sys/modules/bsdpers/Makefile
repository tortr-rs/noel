.PATH: ${SRCTOP}/sys/compat/bsdpers

KMOD=	bsdpers
SRCS=	bsdpers_mod.c bsdpers_subr.c openbsd_sysvec.c netbsd_sysvec.c \
	vnode_if.h

.if ${MACHINE_CPUARCH} == "amd64"
SRCS+=	dragonfly_sysvec.c
.endif

.include <bsd.kmod.mk>
