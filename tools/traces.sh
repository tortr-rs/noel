#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 The Chamesle Project
# traces.sh ROOT WORD...: the files under ROOT that have a WORD in them. nothing personal goes into a release
r=$1; shift
for w; do set -- "$@" -e "$w"; shift; done
find "$r" -path "$r/var/cache/mag/pkg" -prune -o -type f -size +0 -print0 | xargs -0 -n 40 -P 6 env LC_ALL=C /usr/bin/fgrep -la "$@" --
exit 0
