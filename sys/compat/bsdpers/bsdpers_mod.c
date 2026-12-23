#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/module.h>

int	openbsd_init(void);
int	openbsd_fini(void);
int	netbsd_init(void);
int	netbsd_fini(void);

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
		return (0);
	case MOD_UNLOAD:
		if ((error = netbsd_fini()) != 0)
			return (error);
		if ((error = openbsd_fini()) != 0) {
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
