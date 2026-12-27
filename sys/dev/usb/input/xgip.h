/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * GIP, what an Xbox One or Series gamepad speaks: MS-GIPUSB.
 * Kept from the USB side so that it can be tested outside the kernel.
 */

#ifndef _XGIP_H_
#define	_XGIP_H_

#define	GIP_HDR		4	/* command, options, sequence, length */
#define	GIP_ACK		0x01
#define	GIP_HELLO	0x02
#define	GIP_POWER	0x05
#define	GIP_GUIDE	0x07
#define	GIP_LED		0x0a
#define	GIP_INPUT	0x20

#define	GIP_CLIENT(o)	((o) & 0x0f)
#define	GIP_WANTACK	0x10
#define	GIP_INTERNAL	0x20
#define	GIP_CHUNKED	0xc0

#define	GIP_INPUT_LEN	14	/* buttons, triggers and sticks */
#define	GIP_SHARE	18	/* where Series pads have the share button */
#define	GIP_ACK_LEN	13

struct xgip_input {
	uint16_t	buttons;
	uint16_t	trigger[2];	/* 0 to 1023 */
	int16_t		stick[4];	/* x, y, x, y; up is negative */
	bool		share;
};

/* The payload's length, or -1: not whole, in pieces, or not from the pad itself. */
static inline int
xgip_payload(const uint8_t *p, int len)
{
	if (len < GIP_HDR || (p[1] & GIP_CHUNKED) != 0 ||
	    GIP_CLIENT(p[1]) != 0 || (p[3] & 0x80) != 0 ||
	    p[3] > len - GIP_HDR)
		return (-1);
	return (p[3]);
}

static inline bool
xgip_input(const uint8_t *d, int len, struct xgip_input *in)
{
	int i;

	if (len < GIP_INPUT_LEN)
		return (false);
	in->buttons = d[0] | d[1] << 8;
	for (i = 0; i < 2; i++) {
		in->trigger[i] = d[2 + 2 * i] | d[3 + 2 * i] << 8;
		if (in->trigger[i] > 1023)
			in->trigger[i] = 1023;
	}
	for (i = 0; i < 4; i++) {
		in->stick[i] = (int16_t)(d[6 + 2 * i] | d[7 + 2 * i] << 8);
		if (i & 1)	/* ~ and not -, which has no 32768 */
			in->stick[i] = ~in->stick[i];
	}
	in->share = len > GIP_SHARE && (d[GIP_SHARE] & 1) != 0;
	return (true);
}

static inline void
xgip_ack(const uint8_t *p, uint8_t *a)
{
	memset(a, 0, GIP_ACK_LEN);
	a[0] = GIP_ACK;
	a[1] = GIP_INTERNAL;
	a[2] = p[2];
	a[3] = GIP_ACK_LEN - GIP_HDR;
	a[5] = p[0];
	a[6] = GIP_INTERNAL;
	a[7] = p[3];
}

#endif
