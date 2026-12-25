#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/module.h>

int	openbsd_init(void);
int	openbsd_fini(void);
int	netbsd_init(void);
int	netbsd_fini(void);
#ifdef __amd64__
int	dragonfly_init(void);
int	dragonfly_fini(void);
#else
#define	dragonfly_init()	0
#define	dragonfly_fini()	0
#endif

static int
bsdpers_modevent(module_t mod, int type, void *data)
{
	int error;

	switch (type) {
	case MOD_LOAD:
		if ((error = openbsd_init()) != 0)
			return (error);
		if ((error = netbsd_init()) != 0) {
			openbsd_fini();
			return (error);
		}
		if ((error = dragonfly_init()) != 0) {
			netbsd_fini();
			openbsd_fini();
			return (error);
		}
		return (0);
	case MOD_UNLOAD:
		if ((error = dragonfly_fini()) != 0)
			return (error);
		if ((error = netbsd_fini()) != 0) {
			(void)dragonfly_init();
			return (error);
		}
		if ((error = openbsd_fini()) != 0) {
			(void)dragonfly_init();
			netbsd_init();
			return (error);
		}
		return (0);
	}
	return (EOPNOTSUPP);
}

static moduledata_t bsdpers_mod = { "bsdpers", bsdpers_modevent, NULL };
DECLARE_MODULE(bsdpers, bsdpers_mod, SI_SUB_EXEC, SI_ORDER_ANY);
MODULE_VERSION(bsdpers, 1);
