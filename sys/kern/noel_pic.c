/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The Chamesle project
 */

/* the picture of the start: mag-boot's grey screen, C and wheel, kept until a program draws or asks */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/lock.h>
#include <sys/mutex.h>
#include <sys/noel.h>

#include <dev/vt/vt.h>

#define	GREY	0xdadada
#define	DARK	0x6e7278
#define	INK	0x3c3f44

int noel_pic;

static struct vt_window whole;		/* the driver cuts at a window's text; this one is the screen */
static uint32_t row[VT_FB_MAX_WIDTH];	/* no malloc this early */
static int dsize, phase;
static volatile int held;

/* as ring() in mag-boot: which ring of the C is at a point of 0 to 1330 each way, or -1 */
static int
ring(int x, int y)
{
	static const short r[3][2] = { { 471, 579 }, { 301, 409 }, { 131, 239 } };
	static const short ends[3][2] = { { 1607, 1585 }, { 1545, 1523 }, { 1538, 1517 } };
	static const short low[3][2] = { { 1396, 1375 }, { 1430, 1409 }, { 1464, 1443 } };
	const short *e;
	int ay, d, dx, dy, k, t, X, Y;

	X = 300 + y;
	Y = 1630 - x;
	dx = X - 902;
	dy = Y - 911;
	d = dx * dx + dy * dy;
	ay = abs(dy);
	for (k = 0; k < 3; k++) {
		if (dx <= 0) {
			if (d >= r[k][0] * r[k][0] && d <= r[k][1] * r[k][1])
				return (k);
		} else if (ay >= r[k][0] && ay <= r[k][1]) {
			t = dy < 0 ? r[k][1] + dy : ay - r[k][0];
			e = dy < 0 ? ends[k] : low[k];
			if (X <= e[0] - (e[0] - e[1]) * t / (r[k][1] - r[k][0]))
				return (k);
		}
	}
	return (-1);
}

static uint32_t
s_c(int x, int y)
{

	return (ring(x * 665 / dsize, y * 665 / dsize) < 0 ? GREY : DARK);
}

static uint32_t
s_wheel(int x, int y)
{
	static const short c[] = { 256, 222, 128, 0, -128, -222, -256, -222, -128, 0, 128, 222 };
	uint32_t p;
	int b, i, t, u, v;

	x -= dsize;
	y -= dsize;
	for (i = 0; i < 12; i++) {
		u = (x * c[i] + y * c[(i + 9) % 12]) / 256;
		v = (y * c[i] - x * c[(i + 9) % 12]) / 256;
		if (u < dsize * 9 / 20 || u > dsize * 19 / 20 || abs(v) * 11 > dsize)
			continue;
		t = 40 + (phase + 12 - i) % 12 * 17;
		for (p = 0, b = 0; b < 24; b += 8)
			p |= ((INK >> b & 255) * (256 - t) + (GREY >> b & 255) * t) >> 8 << b;
		return (p);
	}
	return (GREY);
}

/* a shape gives the colour at a point, in half pixels; without one it is all grey */
static int
draw(struct vt_device *vd, uint32_t (*shape)(int, int), int x0, int y0, int w, int h)
{
	uint32_t b, c, g, r;
	int error, i, x, y;

	for (y = 0; y < h; y++) {
		for (x = 0; x < w && (shape != NULL || y == 0); x++) {
			for (r = g = b = 0, i = 0; i < 4; i++) {
				c = shape ? shape(x * 2 + (i & 1), y * 2 + (i >> 1)) : GREY;
				r += c >> 16;
				g += c >> 8 & 255;
				b += c & 255;
			}
			row[x] = r / 4 | g / 4 << 8 | b / 4 << 16 | 0xffu << 24;
		}
		error = vd->vd_driver->vd_bitblt_argb(vd, &whole, (uint8_t *)row, w, 1, x0, y0 + y);
		if (error != 0)
			return (error);
	}
	return (0);
}

static void
wheel(struct vt_device *vd)
{

	dsize = vd->vd_height >= 1400 ? 72 : 36;
	draw(vd, s_wheel, (vd->vd_width - dsize) / 2, vd->vd_height * 3 / 4 - dsize / 2,
	    dsize, dsize);
}

/* at the first sight of a screen, and again for each driver that takes it over */
void
noel_pic_draw(struct vt_device *vd)
{
	int h = vd->vd_height, w = vd->vd_width;

	if (KERNEL_PANICKED())
		return;
	whole.vw_draw_area.tr_end.tp_row = h;
	whole.vw_draw_area.tr_end.tp_col = w;
	if ((vd->vd_flags & VDF_TEXTMODE) != 0 || w < 640 || h < 480 ||
	    vd->vd_driver->vd_bitblt_argb == NULL || draw(vd, NULL, 0, 0, w, h) != 0) {
		noel_pic = 0;
		vd->vd_flags &= ~VDF_SPLASH;
		return;
	}
	dsize = MIN(w, h) / 5;
	draw(vd, s_c, (w - dsize) / 2, h / 2 - dsize * 2 / 3, dsize, dsize);
	wheel(vd);
	noel_pic = 1;
	vd->vd_flags |= VDF_SPLASH;
}

void
noel_pic_tick(void)
{
	struct vt_device *vd = &vt_consdev;

	VT_LOCK(vd);
	if ((vd->vd_flags & VDF_SPLASH) == 0)	/* the console asked something */
		noel_pic = 0;
	if (noel_pic && held == 0 && !KERNEL_PANICKED()) {
		phase = (phase + 1) % 12;
		wheel(vd);
	}
	VT_UNLOCK(vd);
}

/* 1: a PCI device's memory goes off for a moment, and it may be the screen's; -1: it is back */
void
noel_pic_hold(int n)
{

	atomic_add_int(&held, n);
	if (n > 0 && noel_pic) {	/* wait for the wheel being drawn */
		VT_LOCK(&vt_consdev);
		VT_UNLOCK(&vt_consdev);
	}
}

/* back to the text, which was written all along */
void
noel_pic_end(void)
{
	struct vt_device *vd = &vt_consdev;

	if (!noel_pic)
		return;
	VT_LOCK(vd);
	noel_pic = 0;
	vd->vd_flags &= ~VDF_SPLASH;
	vd->vd_flags |= VDF_INVALID;
	VT_UNLOCK(vd);
	vt_resume_flush_timer(vd->vd_curwindow, 0);
}

/* a program reads from the first screen: a question or a prompt, let it be seen */
void
noel_pic_read(struct tty *tp)
{

	if (tp == vt_consdev.vd_windows[0]->vw_terminal->tm_tty)
		noel_pic_end();
}
