# Chamesle on Noel: the architecture lock

These rules are permanent and not negotiable.

## What Noel is

Noel 1.0.0 (`sys/`) is a standalone UNIX kernel that replaces the Linux kernel underneath Chamesle OS. All of
Chamesle's userland stays intact: `c.h`, `rifle`, `mag`, OpenRC, `joey`, `peek`, and the prebuilt musl and glibc
software.

## Built-in Linuxulator and Wine

Noel has the Linuxulator built in natively: `linux64`, `linprocfs` and `linsysfs`. Linux binaries run out of the box.

Noel also has upstream Wine built in natively, so Windows `.exe` binaries run out of the box:

- It is git-cloned into `~/src/noel/wine` and compiled from source. Never take it from Arch or any other distro's
  packages.
- Wine's source in `~/src/noel/wine` is compiled directly into Noel by `build.sh`, as a built-in subsystem. It is
  never built as a separate, external Linux binary.
- It is never installed in `/usr/local`: `wine.tar` sits beside the kernel, and `imgact_pe` mounts it read-only on
  `wine/` there at boot. `kern.chamesle.pe_interpreter` is that `wine/bin/wine`.
- It is wired to `ntsync`.

## Init and packages

OpenRC stays the service manager, so every mag package's `*-openrc` service scripts work natively. `/etc/mag/repos`
and `/etc/mag/keys/` are enabled out of the box.

## Kernel and hardware plumbing

Noel provides the native drivers: drm-kmod, `i915kms`, `nvidia-drm`, `iwlwifi`, `/boot/firmware` and `pf`. It also
provides FreeBSD 15's native network and system binaries: `ifconfig`, `wpa_supplicant`, `dhclient`, `pfctl`,
`kbdcontrol`, `pwd_mkdb`, `ld-elf.so.1` and `libc.so.7`.

These are wired cleanly into OpenRC through `noel-fs`, `noel-modules`, `noel-net`, `noel-wifi`, `noel-pf` and
`noel-keymap`. Those services replace the Linux-only netlink and udev services.

## System tools

The `system` tools (`chamesle-install`, `chamesle-disk`, `chamesle-boot`, `chamesle-bootstrap`) stay clean and
Noel-compatible, with their UX unchanged.

## Strict discipline

- Never swap init systems.
- Never pull distro packages that were not asked for.
- Never rewrite tools that work.
- Never run QEMU test loops that were not asked for.
- Do only what is asked.

## Where things are

| what | where |
|---|---|
| the kernel | `sys/` (`sys/amd64/conf/NOEL`), built by `./build.sh` |
| the image | `tools/mkimg.sh`: Chamesle's live ISO root, with the Noel kernel in place of Linux |
| the ISO root it starts from | `$NOEL_OBJ/isoroot/root` (unpacked from the Chamesle ISO's `LiveOS/rootfs.sfs`) |
| FreeBSD 15's binaries and libraries | `tools/fbsdbase.sh`, from the release's `base.txz`, checked against its MANIFEST |
| the OpenRC services and their settings | `files/etc/init.d/noel-*`, `files/etc/conf.d/`, `files/etc/pf.conf` |
| the installer | `tools/chamesle-install`, the same dialog questions, on `noelctl` |
| noelctl | `tools/noelctl.c`, native on c.h: the GPT, mounts, the UEFI entry, kldload |
| Wine | `wine/` (upstream, from git), built from source; mkimg installs `$NOEL_OBJ/wine-install` into `/usr/local` |
| flashing the stick | `$NOEL_OBJ/write-stick.sh`, which writes only to the TransMemory USB stick and verifies it |
