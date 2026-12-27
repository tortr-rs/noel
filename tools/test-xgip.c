/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 The Chamesle Project */
/* cc -I../sys/dev/usb/input test-xgip.c && ./a.out : what an Xbox pad says */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "xgip.h"

int
main(void)
{
	uint8_t p[64] = { GIP_INPUT, 0, 7, 0x2c, 0x10, 0x01, 0xff, 0x03,
	    0xff, 0xff, 0x00, 0x80, 0x00, 0x80, 0xff, 0x7f, 0, 0, [22] = 1 };
	uint8_t g[] = { GIP_GUIDE, 0x30, 9, 2, 1, 0x5b };
	uint8_t want[] = { 1, 0x20, 9, 9, 0, 7, 0x20, 2, 0, 0, 0, 0, 0 };
	uint8_t a[GIP_ACK_LEN];
	struct xgip_input in;

	assert(xgip_payload(p, 48) == 0x2c);
	assert(xgip_input(p + GIP_HDR, 0x2c, &in));
	assert(in.buttons == 0x0110 && in.share);
	assert(in.trigger[0] == 1023 && in.trigger[1] == 1023);
	assert(in.stick[0] == -32768 && in.stick[1] == 32767);
	assert(in.stick[2] == 32767 && in.stick[3] == -1);

	assert(xgip_input(p + GIP_HDR, GIP_INPUT_LEN, &in) && !in.share);
	assert(!xgip_input(p + GIP_HDR, GIP_INPUT_LEN - 1, &in));
	assert(xgip_payload(p, 47) == -1);	/* says more than came */
	assert(xgip_payload(p, 3) == -1 && xgip_payload(p, 0) == -1);
	p[1] = 0x01;				/* a headset on the pad */
	assert(xgip_payload(p, 48) == -1);
	p[1] = 0x80;				/* in pieces */
	assert(xgip_payload(p, 48) == -1);

	xgip_ack(g, a);
	assert(memcmp(a, want, sizeof(want)) == 0);
	puts("ok");
	return (0);
}
