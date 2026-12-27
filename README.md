Noel
====

The kernel of Chamesle. It started from FreeBSD's sys/ (stable/15, see UPSTREAM) and runs
the programs of several systems at once, natively, except Windows', which run with Wine:

- FreeBSD's: FreeBSD 15's binaries and packages, and c.h's FreeBSD ABI
- Linux's: linux64, linprocfs and linsysfs, built in
- OpenBSD's, NetBSD's and DragonFly's: bsdpers.ko, below
- Windows .exe files, 32 and 64-bit: imgact_pe runs them with Noel's own Wine, wine.tar beside the kernel, which the kernel mounts
  read-only on wine/ there at boot (kern.chamesle.pe_interpreter names another interpreter)

They run side by side. A program in /compat/NAME gets that system's libraries, chosen at exec by where it lives, and sees
the real /, /home, /tmp and /dev like every other one.

From the first moment to the desktop the screen is mag-boot's: grey, with the C and a wheel that turns while the kernel
starts. Text comes when something asks for it, a question or a crash. Drivers load by themselves when their hardware is
plugged in; Xbox One and Series pads have Noel's own, xgip.ko, over USB.

Noel's own system calls start at 700, chamesle_faraday and chamesle_origin among them. /dev/fb0 is efifb.

Building
--------

    ./build.sh [amd64|i386] [targets]   on a Linux host, with FreeBSD's make.py (FREEBSD_SRC has its host tools)
    ./build.sh amd64 wine               Wine from wine/ for Noel (tools/wine.sh), as wine.tar

    JOBS=6 sh tools/kernel.sh           on Chamesle or FreeBSD: the kernel and its modules

By hand on FreeBSD: `config -d DIR NOEL-HOST` in sys/amd64/conf (NOEL with every module), then make
in DIR with SRCTOP, MAKESYSPATH and SYSDIR pointing at a FreeBSD tree whose sys/ is this one. The i386 kernel is
the same with sys/i386/conf/NOEL and MACHINE=i386, CC="cc --target=i386-unknown-freebsd15.0".

    tools/release.sh     Chamesle's release, on FreeBSD or Noel, as root: tools/liveroot.sh makes the root (our libc
                         under every libc name, rifle, mag as init, FreeBSD's tools for the hardware,
                         live/ over it) and from it the stick, chamesle-VERSION-amd64.img, for UEFI and BIOS,
                         and Chamesle's own packages, the desktop (Carbine) among them
    tools/mkimg.sh       the older bootable image: mag-boot, the kernel and its modules, Chamesle's root
    tools/qemu.sh        boots it in QEMU and checks what it prints
    tests/smoke/run.sh   the kernel alone in QEMU, with a raw-syscall PID 1

OpenBSD, NetBSD and DragonFly
-----------------------------

sys/compat/bsdpers builds bsdpers.ko, in the kernel, with nothing in between: an OpenBSD personality and a NetBSD one, amd64 and i386, and a
DragonFly one. A binary is picked by the vendor in its ELF note. Their syscall numbers are their own,
openbsd_syscall.h and netbsd_syscall.h copied from their trees; the calls whose structures or flags differ
(stat, dirent, statfs/statvfs, kevent, siginfo, sigaction, open/mmap/socket flags, sysctl names, 64-bit time_t
on i386) have code of their own. Signals come with their own frames: OpenBSD's sigcontext and trampoline, NetBSD's
ucontext through the trampoline libc gives __sigaction_sigtramp. Threads are __tfork and futex on OpenBSD,
_lwp_create, _lwp_park/unpark and _lwp_ctl on NetBSD. NetBSD's posix_spawn, epoll, memfd_create and semtimedop
are there too.

Dynamic binaries find ld.so, ld.elf_so and their libraries under /compat/openbsd and /compat/netbsd, which
absolute paths try first, as /compat/linux does for Linux (compat.bsdpers.openbsd_root, netbsd_root).
compat.bsdpers.debug=1 names a call that is not there, 2 shows every call.

    tests/bsdpers/run.sh OBSD NBSD            OBSD has bin/ from OpenBSD's base set, NBSD rescue/ from NetBSD's
    ODYN=dir NDYN=dir                         their ld.so, libc and /usr/bin, for the dynamic tests
    ARCH=i386 RESCUE=i386-rescue              the i386 kernel, booted by BIOS

It boots Noel in QEMU and runs OpenBSD 8.0's and NetBSD 11.1's own programs: 65 of 65 on amd64 and on i386
(2026-12-23).

Layout
------

    sys/        the kernel; sys/compat/bsdpers is the OpenBSD, NetBSD and DragonFly personalities
    live/       what Chamesle puts over the base: services, settings, the installer (chamesle-install; its window is
                Carbine's), chamesle-desktop, chamesle-wifi
    tools/      the image, the packages of the base (mkpkgs.py), Wine, GPU drivers, firmware
    files/      OpenRC services for Noel: noel-fs, noel-modules, noel-net, noel-wifi, noel-pf, noel-keymap
    tests/      smoke and bsdpers; tools/umtx tests threads and futexes of every system in a VM

The kernel is FreeBSD's license (COPYRIGHT); the Linux drivers built with it stay GPLv2, as separate modules.

Name and logo
-------------

The code is free to use, change and share under its license. The Chamesle name, the layered C logo and Taupi
stand for the Chamesle Project: please give your own version its own name and logo.
