/* the native side of linux.c */
#include <sys/types.h>
#include <sys/mman.h>
#include <sys/umtx.h>
#include <fcntl.h>
#include <time.h>

int
main(int argc, char **argv)
{
	struct timespec ts = { 3, 0 };
	u_int *p;

	if (argc < 3 || (p = mmap(0, 4096, PROT_READ | PROT_WRITE, MAP_SHARED,
	    open(argv[2], O_RDWR), 0)) == MAP_FAILED)
		return (2);
	if (argv[1][0] == 'w')
		return (_umtx_op(p, UMTX_OP_WAIT_UINT, 0, (void *)sizeof(ts), &ts) != 0);
	return (_umtx_op(p, UMTX_OP_WAKE, 1, 0, 0) != 0);
}
