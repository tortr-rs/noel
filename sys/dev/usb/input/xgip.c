/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Xbox One and Series gamepads on a cable, whoever made them.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/module.h>
#include <sys/mutex.h>

#include <dev/evdev/evdev.h>
#include <dev/evdev/input.h>
#include <dev/usb/usb.h>
#include <dev/usb/usbdi.h>
#include <dev/usb/usbdi_util.h>

#include <dev/usb/input/xgip.h>

#define	XGIP_LEN	64

enum { XGIP_IN, XGIP_OUT, XGIP_NXFER };

#define	XGIP_DO_POWER	0x01
#define	XGIP_DO_LED	0x02
#define	XGIP_DO_ACK	0x04

struct xgip_softc {
	struct mtx		mtx;
	struct usb_xfer		*xfer[XGIP_NXFER];
	struct evdev_dev	*evdev;
	uint8_t			todo;
	uint8_t			seq;
	uint8_t			ack[GIP_ACK_LEN];
};

/* The bits of a report's first two bytes; 8 to 11 are the cross. */
static const uint16_t xgip_keys[16] = {
	[2] = BTN_START, [3] = BTN_SELECT,
	[4] = BTN_A, [5] = BTN_B, [6] = BTN_X, [7] = BTN_Y,
	[12] = BTN_TL, [13] = BTN_TR, [14] = BTN_THUMBL, [15] = BTN_THUMBR,
};
#define	XGIP_UP		0x0100
#define	XGIP_DOWN	0x0200
#define	XGIP_LEFT	0x0400
#define	XGIP_RIGHT	0x0800

static const uint16_t xgip_sticks[4] = { ABS_X, ABS_Y, ABS_RX, ABS_RY };

static usb_callback_t xgip_in_callback, xgip_out_callback;

static const struct usb_config xgip_config[XGIP_NXFER] = {
	[XGIP_IN] = {
		.type = UE_INTERRUPT,
		.endpoint = UE_ADDR_ANY,
		.direction = UE_DIR_IN,
		.bufsize = XGIP_LEN,
		.flags = { .pipe_bof = 1, .short_xfer_ok = 1 },
		.callback = xgip_in_callback,
	},
	[XGIP_OUT] = {
		.type = UE_INTERRUPT,
		.endpoint = UE_ADDR_ANY,
		.direction = UE_DIR_OUT,
		.bufsize = XGIP_LEN,
		.flags = { .pipe_bof = 1 },
		.callback = xgip_out_callback,
	},
};

static const STRUCT_USB_HOST_ID xgip_devs[] = {
	{ USB_IFACE_CLASS(UICLASS_VENDOR), USB_IFACE_SUBCLASS(0x47),
	  USB_IFACE_PROTOCOL(0xd0) },
};

static void
xgip_do(struct xgip_softc *sc, uint8_t what)
{
	sc->todo |= what;
	usbd_transfer_start(sc->xfer[XGIP_OUT]);
}

static void
xgip_report(struct xgip_softc *sc, const uint8_t *d, int len)
{
	struct xgip_input in;
	int i;

	if (!xgip_input(d, len, &in))
		return;
	for (i = 0; i < nitems(xgip_keys); i++)
		if (xgip_keys[i] != 0)
			evdev_push_key(sc->evdev, xgip_keys[i],
			    (in.buttons >> i) & 1);
	evdev_push_key(sc->evdev, KEY_RECORD, in.share);
	evdev_push_abs(sc->evdev, ABS_HAT0X,
	    !!(in.buttons & XGIP_RIGHT) - !!(in.buttons & XGIP_LEFT));
	evdev_push_abs(sc->evdev, ABS_HAT0Y,
	    !!(in.buttons & XGIP_DOWN) - !!(in.buttons & XGIP_UP));
	evdev_push_abs(sc->evdev, ABS_Z, in.trigger[0]);
	evdev_push_abs(sc->evdev, ABS_RZ, in.trigger[1]);
	for (i = 0; i < nitems(xgip_sticks); i++)
		evdev_push_abs(sc->evdev, xgip_sticks[i], in.stick[i]);
	evdev_sync(sc->evdev);
}

static void
xgip_packet(struct xgip_softc *sc, const uint8_t *p, int len)
{
	if ((len = xgip_payload(p, len)) < 0)
		return;
	if ((p[1] & GIP_WANTACK) != 0) {
		xgip_ack(p, sc->ack);
		xgip_do(sc, XGIP_DO_ACK);
	}
	switch (p[0]) {
	case GIP_HELLO:		/* it was reset, or wakes up */
		xgip_do(sc, XGIP_DO_POWER | XGIP_DO_LED);
		break;
	case GIP_GUIDE:
		if (len < 1)
			break;
		evdev_push_key(sc->evdev, BTN_MODE, p[GIP_HDR] & 1);
		evdev_sync(sc->evdev);
		break;
	case GIP_INPUT:
		xgip_report(sc, p + GIP_HDR, len);
		break;
	}
}

static void
xgip_in_callback(struct usb_xfer *xfer, usb_error_t error)
{
	struct xgip_softc *sc = usbd_xfer_softc(xfer);
	uint8_t p[XGIP_LEN];
	int len;

	usbd_xfer_status(xfer, &len, NULL, NULL, NULL);
	switch (USB_GET_STATE(xfer)) {
	case USB_ST_TRANSFERRED:
		len = MIN(len, sizeof(p));
		usbd_copy_out(usbd_xfer_get_frame(xfer, 0), 0, p, len);
		xgip_packet(sc, p, len);
		/* FALLTHROUGH */
	case USB_ST_SETUP:
again:
		usbd_xfer_set_frame_len(xfer, 0, usbd_xfer_max_len(xfer));
		usbd_transfer_submit(xfer);
		break;
	default:
		if (error == USB_ERR_CANCELLED)
			break;
		usbd_xfer_set_stall(xfer);
		goto again;
	}
}

static void
xgip_out_callback(struct usb_xfer *xfer, usb_error_t error)
{
	static const uint8_t power[] = { GIP_POWER, GIP_INTERNAL, 0, 1, 0 };
	static const uint8_t led[] = { GIP_LED, GIP_INTERNAL, 0, 3, 0, 1, 20 };
	struct xgip_softc *sc = usbd_xfer_softc(xfer);
	uint8_t p[XGIP_LEN];
	int len;

	switch (USB_GET_STATE(xfer)) {
	case USB_ST_TRANSFERRED:
	case USB_ST_SETUP:
again:
		if (sc->todo & XGIP_DO_ACK) {	/* keeps the pad's number */
			sc->todo &= ~XGIP_DO_ACK;
			memcpy(p, sc->ack, len = sizeof(sc->ack));
		} else if (sc->todo & XGIP_DO_POWER) {
			sc->todo &= ~XGIP_DO_POWER;
			memcpy(p, power, len = sizeof(power));
		} else if (sc->todo & XGIP_DO_LED) {
			sc->todo &= ~XGIP_DO_LED;
			memcpy(p, led, len = sizeof(led));
		} else
			break;
		if (p[0] != GIP_ACK) {
			if (++sc->seq == 0)	/* 0 is not a number */
				sc->seq = 1;
			p[2] = sc->seq;
		}
		usbd_copy_in(usbd_xfer_get_frame(xfer, 0), 0, p, len);
		usbd_xfer_set_frame_len(xfer, 0, len);
		usbd_transfer_submit(xfer);
		break;
	default:
		if (error == USB_ERR_CANCELLED)
			break;
		usbd_xfer_set_stall(xfer);
		goto again;
	}
}

static int
xgip_probe(device_t dev)
{
	struct usb_attach_arg *uaa = device_get_ivars(dev);

	/* the others are its sound and its attachments */
	if (uaa->usb_mode != USB_MODE_HOST || uaa->info.bIfaceNum != 0)
		return (ENXIO);
	return (usbd_lookup_id_by_uaa(xgip_devs, sizeof(xgip_devs), uaa));
}

static int
xgip_detach(device_t dev)
{
	struct xgip_softc *sc = device_get_softc(dev);

	usbd_transfer_unsetup(sc->xfer, XGIP_NXFER);
	if (sc->evdev != NULL)
		evdev_free(sc->evdev);
	mtx_destroy(&sc->mtx);
	return (0);
}

static int
xgip_attach(device_t dev)
{
	struct usb_attach_arg *uaa = device_get_ivars(dev);
	struct xgip_softc *sc = device_get_softc(dev);
	int i;

	device_set_usb_desc(dev);
	mtx_init(&sc->mtx, "xgip", NULL, MTX_DEF);
	if (usbd_transfer_setup(uaa->device, &uaa->info.bIfaceIndex, sc->xfer,
	    xgip_config, XGIP_NXFER, sc, &sc->mtx) != 0)
		goto fail;

	sc->evdev = evdev_alloc();
	evdev_set_name(sc->evdev, device_get_desc(dev));
	evdev_set_phys(sc->evdev, device_get_nameunit(dev));
	evdev_set_id(sc->evdev, BUS_USB, uaa->info.idVendor,
	    uaa->info.idProduct, uaa->info.bcdDevice);
	evdev_set_serial(sc->evdev, usb_get_serial(uaa->device));
	evdev_support_event(sc->evdev, EV_SYN);
	evdev_support_event(sc->evdev, EV_KEY);
	evdev_support_event(sc->evdev, EV_ABS);
	for (i = 0; i < nitems(xgip_keys); i++)
		if (xgip_keys[i] != 0)
			evdev_support_key(sc->evdev, xgip_keys[i]);
	evdev_support_key(sc->evdev, BTN_MODE);
	evdev_support_key(sc->evdev, KEY_RECORD);
	for (i = 0; i < nitems(xgip_sticks); i++)
		evdev_support_abs(sc->evdev, xgip_sticks[i], -32768, 32767,
		    16, 128, 0);
	evdev_support_abs(sc->evdev, ABS_Z, 0, 1023, 0, 0, 0);
	evdev_support_abs(sc->evdev, ABS_RZ, 0, 1023, 0, 0, 0);
	evdev_support_abs(sc->evdev, ABS_HAT0X, -1, 1, 0, 0, 0);
	evdev_support_abs(sc->evdev, ABS_HAT0Y, -1, 1, 0, 0, 0);
	if (evdev_register_mtx(sc->evdev, &sc->mtx) != 0)
		goto fail;

	mtx_lock(&sc->mtx);
	usbd_transfer_start(sc->xfer[XGIP_IN]);
	xgip_do(sc, XGIP_DO_POWER | XGIP_DO_LED);
	mtx_unlock(&sc->mtx);
	return (0);

fail:
	xgip_detach(dev);
	return (ENXIO);
}

static device_method_t xgip_methods[] = {
	DEVMETHOD(device_probe, xgip_probe),
	DEVMETHOD(device_attach, xgip_attach),
	DEVMETHOD(device_detach, xgip_detach),
	DEVMETHOD_END
};

static driver_t xgip_driver = {
	.name = "xgip",
	.methods = xgip_methods,
	.size = sizeof(struct xgip_softc),
};

DRIVER_MODULE(xgip, uhub, xgip_driver, NULL, NULL);
MODULE_DEPEND(xgip, usb, 1, 1, 1);
MODULE_DEPEND(xgip, evdev, 1, 1, 1);
MODULE_VERSION(xgip, 1);
USB_PNP_HOST_INFO(xgip_devs);
