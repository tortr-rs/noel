/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 The Chamesle Project */
/*
 * noelctl: what Chamesle on Noel needs and the Linux tools cannot do there.
 *   noelctl gpt DISK ESPMB	a new GPT: ESP (efiboot), then freebsd-ufs
 *				(noelroot) to the end of the disk
 *   noelctl part DISK N	partition N's first sector and sector count
 *   noelctl boot DISK	a UEFI entry "Chamesle" for DISK's ESP,
 *				first in BootOrder
 *   noelctl list		the disks: name, size, and "chamesle" on
 *				the live stick (a noellive partition)
 *   noelctl mount DEV DIR [TYPE]	mount a file system, UFS by default
 *   noelctl umount DIR
 *   noelctl ro | rw	remount / read-only or read-write
 *   noelctl kldload FILE...	load kernel modules
 */
#include "c.h"

#define DIOCGSECTORSIZE	0x40046480
#define DIOCGMEDIASIZE	0x40086481

struct gpthdr {
	char sig[8];
	uint32_t rev, hdrsize, crc, rsvd;
	uint64_t self, alt, first, last;
	uint8_t guid[16];
	uint64_t table;
	uint32_t nent, entsize, tablecrc;
};

struct gptent {
	uint8_t type[16], guid[16];
	uint64_t start, end, attr;
	uint16_t name[36];
};

struct efivar {
	uint16_t *name;
	size_t namesize;
	uint8_t vendor[16];
	uint32_t attrib;
	void *data;
	size_t datasize;
};

/* the GUIDs as they are on disk: the first three fields little-endian */
static const uint8_t T_ESP[16] = { 0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11,
    0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b };
static const uint8_t T_UFS[16] = { 0xb6, 0x7c, 0x6e, 0x51, 0xcf, 0x6e, 0xd6, 0x11,
    0x8f, 0xf8, 0x00, 0x02, 0x2d, 0x09, 0x71, 0x2b };
static const uint8_t V_EFI[16] = { 0x61, 0xdf, 0xe4, 0x8b, 0xca, 0x93, 0xd2, 0x11,
    0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c };

#define EFIIOC(n)	(0xc0000000ul | sizeof(struct efivar) << 16 | 'E' << 8 | (n))
#define EFIIOC_VAR_GET	EFIIOC(4)
#define EFIIOC_VAR_SET	EFIIOC(6)

static uint32_t ssz;

static void __attribute__((noreturn))
die(const char *m)
{
	fprintf(stderr, "noelctl: %s: %s\n", m, strerror(errno));
	exit(1);
}

static uint32_t
crc32(const void *p, size_t n)
{
	const uint8_t *b = p;
	uint32_t c = 0xffffffff;
	int k;

	while (n--) {
		c ^= *b++;
		for (k = 0; k < 8; k++)
			c = c >> 1 ^ (0xedb88320 & -(c & 1));
	}
	return ~c;
}

static void
rnd(uint8_t *g)
{
	int fd = open("/dev/random", O_RDONLY);

	if (fd < 0 || read(fd, g, 16) != 16)
		die("/dev/random");
	close(fd);
	g[7] = (g[7] & 0x0f) | 0x40;
	g[8] = (g[8] & 0x3f) | 0x80;
}

static void
at(int fd, uint64_t lba, void *p, size_t n, int wr)
{
	if (lseek(fd, (off_t)(lba * ssz), SEEK_SET) < 0)
		die("seek");
	if ((wr ? write(fd, p, n) : read(fd, p, n)) != (ssize_t)n)
		die(wr ? "write" : "read");
}

static int
opendisk(const char *d, int wr, uint64_t *sectors)
{
	char path[64];
	off_t sz;
	int fd;

	snprintf(path, sizeof path, "%s%s", d[0] == '/' ? "" : "/dev/", d);
	fd = open(path, wr ? O_RDWR : O_RDONLY);
	if (fd < 0 && wr && errno == EPERM) {
		/* GEOM keeps writers off a disk it has in use: kern.geom.debugflags 16 lets this one through */
		int on = 16;

		sys6(SYS___sysctlbyname, (long)"kern.geom.debugflags", 20, 0, 0, (long)&on, sizeof on);
		fd = open(path, O_RDWR);
	}
	if (fd < 0)
		die(path);
	if (ioctl(fd, DIOCGSECTORSIZE, &ssz) < 0 || ioctl(fd, DIOCGMEDIASIZE, &sz) < 0) {
		struct stat st;	/* an image file */

		if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode))
			die("disk size");
		ssz = 512;
		sz = st.st_size;
	}
	*sectors = (uint64_t)sz / ssz;
	return fd;
}

static void
name(uint16_t *w, const char *s)
{
	while ((*w++ = (uint8_t)*s++))
		;
}

static int
gpt(const char *d, long espmb)
{
	struct gptent e[128];
	struct gpthdr h;
	uint8_t *s;
	uint64_t n, esp, tl, last;
	int fd;

	fd = opendisk(d, 1, &n);
	tl = 16384 / ssz;
	last = n - 2 - tl;
	esp = (uint64_t)espmb * 1024 * 1024 / ssz;
	memset(e, 0, sizeof e);
	memcpy(e[0].type, T_ESP, 16);
	rnd(e[0].guid);
	e[0].start = 1024 * 1024 / ssz;
	e[0].end = e[0].start + esp - 1;
	name(e[0].name, "efiboot");
	memcpy(e[1].type, T_UFS, 16);
	rnd(e[1].guid);
	e[1].start = e[0].end + 1;
	e[1].end = (last + 1) / (1048576 / ssz) * (1048576 / ssz) - 1;	/* MiB aligned */
	name(e[1].name, "noelroot");

	s = calloc(1, ssz);
	s[446 + 4] = 0xee;	/* protective MBR: one partition, the whole disk */
	s[446 + 1] = 0; s[446 + 2] = 2; s[446 + 3] = 0;
	s[446 + 5] = s[446 + 6] = s[446 + 7] = 0xff;
	s[446 + 8] = 1;
	memset(s + 446 + 12, 0xff, 4);
	if (n - 1 < 0xffffffff) {
		uint32_t c = (uint32_t)(n - 1);
		memcpy(s + 446 + 12, &c, 4);
	}
	s[510] = 0x55; s[511] = 0xaa;
	at(fd, 0, s, ssz, 1);

	memset(&h, 0, sizeof h);
	memcpy(h.sig, "EFI PART", 8);
	h.rev = 0x10000;
	h.hdrsize = 92;
	h.first = 2 + tl;
	h.last = last;
	rnd(h.guid);
	h.nent = 128;
	h.entsize = sizeof e[0];
	h.tablecrc = crc32(e, sizeof e);

	h.self = 1; h.alt = n - 1; h.table = 2;
	memset(s, 0, ssz);
	memcpy(s, &h, 92);
	((struct gpthdr *)s)->crc = crc32(s, 92);
	at(fd, 2, e, sizeof e, 1);
	at(fd, 1, s, ssz, 1);

	h.self = n - 1; h.alt = 1; h.table = n - 1 - tl;
	memset(s, 0, ssz);
	memcpy(s, &h, 92);
	((struct gpthdr *)s)->crc = crc32(s, 92);
	at(fd, n - 1 - tl, e, sizeof e, 1);
	at(fd, n - 1, s, ssz, 1);
	fsync(fd);
	close(fd);
	return 0;
}

static int
readgpt(const char *d, struct gptent *e)
{
	static uint8_t sec[4096];
	struct gpthdr h;
	uint64_t n;
	int fd;

	fd = opendisk(d, 0, &n);
	at(fd, 1, sec, ssz, 0);		/* a disk reads in whole sectors only */
	memcpy(&h, sec, sizeof h);
	if (memcmp(h.sig, "EFI PART", 8) || h.entsize != sizeof *e || h.nent > 128) {
		fprintf(stderr, "noelctl: %s: no GPT\n", d);
		exit(1);
	}
	at(fd, h.table, e, 128 * sizeof *e, 0);
	close(fd);
	return h.nent;
}

static int
part(const char *d, int i)
{
	struct gptent e[128];

	if (i < 1 || i > readgpt(d, e) || !e[i - 1].start) {
		fprintf(stderr, "noelctl: %s: no partition %d\n", d, i);
		return 1;
	}
	printf("%llu %llu\n", (unsigned long long)e[i - 1].start,
	    (unsigned long long)(e[i - 1].end - e[i - 1].start + 1));
	return 0;
}

static int
var(int fd, unsigned long op, const char *nm, void *data, size_t *len)
{
	struct efivar v;
	uint16_t w[16];

	name(w, nm);
	memset(&v, 0, sizeof v);
	v.name = w;
	v.namesize = (strlen(nm) + 1) * 2;
	memcpy(v.vendor, V_EFI, 16);
	v.attrib = 7;	/* non-volatile, boot and runtime */
	v.data = data;
	v.datasize = *len;
	if (ioctl(fd, op, &v) < 0)
		return -1;
	*len = v.datasize;
	return 0;
}

static int
boot(const char *d)
{
	static const char *file = "\\EFI\\BOOT\\BOOTX64.EFI", *desc = "Chamesle";
	struct gptent e[128];
	uint8_t opt[512], *p, old[512], ord[512];
	uint16_t num, *o;
	size_t len, fl;
	char nm[16];
	int fd, i, n;

	n = readgpt(d, e);
	for (i = 0; i < n && memcmp(e[i].type, T_ESP, 16); i++)
		;
	if (i == n) {
		fprintf(stderr, "noelctl: %s: no ESP\n", d);
		return 1;
	}
	if ((fd = open("/dev/efi", O_RDWR)) < 0)
		die("/dev/efi");

	/* the load option: attributes, the length of the path, the name, the path */
	p = opt + 6;
	name((uint16_t *)p, desc);
	p += (strlen(desc) + 1) * 2;
	fl = p - opt;
	*p++ = 4; *p++ = 1; *p++ = 42; *p++ = 0;	/* hard drive */
	memcpy(p, &(uint32_t){ i + 1 }, 4); p += 4;
	memcpy(p, &e[i].start, 8); p += 8;
	memcpy(p, &(uint64_t){ e[i].end - e[i].start + 1 }, 8); p += 8;
	memcpy(p, e[i].guid, 16); p += 16;
	*p++ = 2; *p++ = 2;				/* GPT, GUID signature */
	*p++ = 4; *p++ = 4;				/* file path */
	len = (strlen(file) + 1) * 2 + 4;
	*p++ = len & 0xff; *p++ = len >> 8;
	name((uint16_t *)p, file);
	p += len - 4;
	*p++ = 0x7f; *p++ = 0xff; *p++ = 4; *p++ = 0;	/* end */
	memcpy(opt, &(uint32_t){ 1 }, 4);
	memcpy(opt + 4, &(uint16_t){ (uint16_t)(p - opt - fl) }, 2);

	/* the first free Boot#### */
	for (num = 0; num < 0xffff; num++) {
		snprintf(nm, sizeof nm, "Boot%04X", num);
		len = sizeof old;
		if (var(fd, EFIIOC_VAR_GET, nm, old, &len) < 0 && errno == ENOENT)
			break;
	}
	len = p - opt;
	if (var(fd, EFIIOC_VAR_SET, nm, opt, &len) < 0)
		die(nm);

	/* BootOrder: ours, then the rest as it was */
	o = (uint16_t *)ord;
	o[0] = num;
	len = sizeof ord - 2;
	if (var(fd, EFIIOC_VAR_GET, "BootOrder", ord + 2, &len) < 0)
		len = 0;
	len += 2;
	if (var(fd, EFIIOC_VAR_SET, "BootOrder", ord, &len) < 0)
		die("BootOrder");
	printf("%s: Chamesle, on %s partition %d, first in BootOrder\n", nm, d, i + 1);
	close(fd);
	return 0;
}

static int
list(void)
{
	static const char *kinds[] = { "nda", "nvd", "ada", "da", "vtbd", 0 };
	static uint8_t sec[4096];
	struct gpthdr h;
	struct gptent e[128];
	char path[32], label[40];
	off_t sz;
	int fd, i, j, k, ours;

	for (k = 0; kinds[k]; k++)
		for (i = 0; i < 16; i++) {
			snprintf(path, sizeof path, "/dev/%s%d", kinds[k], i);
			if ((fd = open(path, O_RDONLY)) < 0)
				continue;
			if (ioctl(fd, DIOCGSECTORSIZE, &ssz) < 0 || ioctl(fd, DIOCGMEDIASIZE, &sz) < 0) {
				close(fd);
				continue;
			}
			ours = 0;
			if (ssz <= sizeof sec && lseek(fd, ssz, SEEK_SET) >= 0 && read(fd, sec, ssz) == (ssize_t)ssz &&
			    (memcpy(&h, sec, sizeof h), 1) &&
			    !memcmp(h.sig, "EFI PART", 8) && h.entsize == sizeof e[0] && h.nent <= 128 &&
			    lseek(fd, (off_t)(h.table * ssz), SEEK_SET) >= 0 &&
			    read(fd, e, sizeof e) == sizeof e)
				for (j = 0; j < (int)h.nent; j++) {
					int c;

					for (c = 0; c < 36 && e[j].name[c]; c++)
						label[c] = (char)e[j].name[c];
					label[c] = 0;
					if (!strcmp(label, "noellive"))
						ours = 1;
				}
			printf("%s%d\t%.1f GB%s\n", kinds[k], i, (double)sz / 1e9, ours ? "\tchamesle" : "");
			close(fd);
		}
	return 0;
}


int
main(int argc, char **argv)
{
	if (argc >= 3 && !strcmp(argv[1], "kldload")) {
		int i, bad = 0;

		for (i = 2; i < argc; i++) {
			long r = sys1(SYS_kldload, argv[i]);

			if (r < 0 && r != -EEXIST) {
				fprintf(stderr, "noelctl: kldload %s: %s\n", argv[i], strerror((int)-r));
				bad = 1;
			}
		}
		return bad;
	}
	if (argc == 2 && !strcmp(argv[1], "list"))
		return list();
	if ((argc == 4 || argc == 5) && !strcmp(argv[1], "mount")) {
		if (mount(argv[2], argv[3], argc == 5 ? argv[4] : "ufs", 0, 0) < 0)
			die(argv[3]);
		return 0;
	}
	if (argc == 3 && !strcmp(argv[1], "umount")) {
		if (fail(sys2(SYS_unmount, argv[2], 0)) < 0)
			die(argv[2]);
		return 0;
	}
	if (argc == 2 && (!strcmp(argv[1], "ro") || !strcmp(argv[1], "rw"))) {
		sync();
		/* read-only by force: a running system has files open for writing */
		if (mount("", "/", "", 32 | (argv[1][1] == 'o'), argv[1][1] == 'o' ? "force" : 0) < 0)
			die("/");
		return 0;
	}
	if (argc == 4 && !strcmp(argv[1], "gpt"))
		return gpt(argv[2], atol(argv[3]));
	if (argc == 4 && !strcmp(argv[1], "part"))
		return part(argv[2], atoi(argv[3]));
	if (argc == 3 && !strcmp(argv[1], "boot"))
		return boot(argv[2]);
	fprintf(stderr, "usage: noelctl kldload FILE... | list | gpt DISK ESPMB | part DISK N | boot DISK | mount DEV DIR [TYPE] | umount DIR | ro | rw\n");
	return 2;
}
