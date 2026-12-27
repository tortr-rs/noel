#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# Firmware for the laptops Chamesle runs on, into $obj/firmware (Noel loads
# /boot/firmware/NAME as it is). Taken from this machine's linux-firmware:
#   MSI Thin 15: AX211 Wi-Fi (so-a0-gf-a0), Raptor Lake-P graphics (adlp, tgl huc)
#   T480: 8265 Wi-Fi, Kaby Lake graphics (kbl)
set -e
fw=${LINUX_FIRMWARE:-/usr/lib/firmware}
out=${NOEL_OBJ:-$HOME/obj-noel}/firmware
rm -rf "$out" && mkdir -p "$out/i915"
take() {
	for f in "$@"; do
		[ -e "$f" ] || continue
		d=$out/${f#$fw/}
		case $f in
		*.zst) unzstd -q -f "$f" -o "${d%.zst}" ;;
		*) cp "$f" "$d" ;;
		esac
	done
}
take "$fw"/iwlwifi-so-a0-gf-a0* "$fw"/iwlwifi-8265-*
take "$fw"/i915/adlp_* "$fw"/i915/tgl_huc* "$fw"/i915/tgl_guc* "$fw"/i915/kbl_*
du -sh "$out"
