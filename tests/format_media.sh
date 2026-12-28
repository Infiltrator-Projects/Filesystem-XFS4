#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
for sector in 512 4096; do
    "$1" "$2" "$work/$sector.img" 4 "$sector"
    if [ "$#" -gt 2 ]; then
        "$3" -n -f "$work/$sector.img"
    elif command -v xfs_repair >/dev/null; then
        xfs_repair -n -f "$work/$sector.img"
    fi
    IFS_TEST_INTERRUPT=1 "$1" "$2" "$work/$sector-fault.img" 4 "$sector"
done
