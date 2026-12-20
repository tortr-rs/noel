/*
 * Noel: run a Windows program (PE: "MZ", then "PE\0\0" at e_lfanew) with
 * the interpreter in kern.chamesle.pe_interpreter, Wine by default:
 *
 *	./app.exe a b    is run as    /usr/local/bin/wine /path/to/app.exe a b
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/exec.h>
#include <sys/imgact.h>
#include <sys/kernel.h>
#include <sys/proc.h>
#include <sys/sbuf.h>
#include <sys/sysctl.h>
#include <sys/vnode.h>

SYSCTL_DECL(_kern_chamesle);

static char pe_interp[MAXPATHLEN] = "/usr/local/bin/wine";
SYSCTL_STRING(_kern_chamesle, OID_AUTO, pe_interpreter, CTLFLAG_RWTUN,
    pe_interp, sizeof(pe_interp), "Program that runs Windows .exe files");

static bool
is_pe(const unsigned char *h)
{
	uint32_t off;

	if (h[0] != 'M' || h[1] != 'Z')
		return (false);
	off = h[0x3c] | h[0x3d] << 8 | h[0x3e] << 16 | (uint32_t)h[0x3f] << 24;
	if (off < 0x40 || off > PAGE_SIZE - 4)
		return (false);
	return (h[off] == 'P' && h[off + 1] == 'E' && h[off + 2] == 0 &&
	    h[off + 3] == 0);
}

static int
imgact_pe(struct image_params *imgp)
{
	struct sbuf *sb;
	const char *fname;
	size_t ilen, flen, old0;
	char *d;
	int error;

	if (!is_pe((const unsigned char *)imgp->image_header))
		return (-1);
	if (imgp->interpreted || pe_interp[0] != '/')
		return (ENOEXEC);
	imgp->interpreted |= IMGACT_PE;

	sb = NULL;
	if (imgp->args->fname != NULL)
		fname = imgp->args->fname;
	else {				/* fexecve(2) */
		sb = sbuf_new_auto();
		sbuf_printf(sb, "/dev/fd/%d", imgp->args->fd);
		sbuf_finish(sb);
		fname = sbuf_data(sb);
	}

	/* argv[0] gives way to "interpreter\0fname\0" */
	ilen = strlen(pe_interp) + 1;
	flen = strlen(fname) + 1;
	old0 = imgp->args->argc > 0 ? strlen(imgp->args->begin_argv) + 1 : 0;
	error = exec_args_adjust_args(imgp->args, old0, ilen + flen);
	if (error == 0) {
		d = imgp->args->begin_argv;
		memcpy(d, pe_interp, ilen);
		memcpy(d + ilen, fname, flen);
		imgp->args->argc += old0 > 0 ? 1 : 2;
		imgp->interpreter_name = imgp->args->begin_argv;
	}
	if (sb != NULL)
		sbuf_delete(sb);
	return (error);
}

static struct execsw pe_execsw = {
	.ex_imgact = imgact_pe,
	.ex_name = "PE (Wine)"
};
EXEC_SET(pe, pe_execsw);
