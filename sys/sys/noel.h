/* Noel's own start and crash screens */
#ifndef _SYS_NOEL_H_
#define	_SYS_NOEL_H_

/* attributes for cnvputs(): foreground | background << 4; 0 is the console's own */
#define	NV_GREY		0x07
#define	NV_RED		0x09
#define	NV_GREEN	0x0a
#define	NV_YELLOW	0x0b
#define	NV_BLUE		0x0c
#define	NV_WHITE	0x0f
#define	NV_ALARM	0x1f

extern int cn_quiet;		/* kernel messages do not go to the screen */
void	cnvputs(int, const char *);
int	cnvprintf(int, const char *, ...) __printflike(2, 3);

extern int noel_pic;		/* the picture of the start is on the screen */
struct tty;
struct vt_device;
void	noel_pic_draw(struct vt_device *);
void	noel_pic_tick(void);
void	noel_pic_hold(int);
void	noel_pic_end(void);
void	noel_pic_read(struct tty *);

extern const char *noel_attaching;

void	noel_start_cons(void);
void	noel_start_text(const char *, size_t);
void	noel_start_show(const char *);
void	noel_start_failed(const char *, int);
void	noel_start_root(void);
void	noel_start_done(void);

void	noel_trap(u_int, uintptr_t, uintptr_t);
void	noel_panic(const char *);
void	noel_panic_dump(int);
void	noel_panic_wait(int);

#endif
