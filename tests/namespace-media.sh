#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
reader=$(realpath "${1:?Common V2 media test}")
carrier=$(realpath "${2:?XFS carrier}")
firmware=${3:-}
if [[ -n "$firmware" ]]; then firmware=$(realpath "$firmware"); fi
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
mkdir -p source/{many,boot}
if [[ -n ${TEST_KERNEL:-} ]]; then cp -- "$TEST_KERNEL" source/boot/vmlinuz
else dd if=/dev/urandom of=source/boot/vmlinuz bs=1M count=3 status=none; fi
if [[ -n ${TEST_INITRAMFS:-} ]]; then cp -- "$TEST_INITRAMFS" source/boot/initramfs
else dd if=/dev/urandom of=source/boot/initramfs bs=128K count=1 status=none; fi
printf 'XFS sample file\n' > source/boot/inline
{
    printf 'boot\n0 0\nd--755 0 0\nboot d--755 0 0\n'
    for name in vmlinuz initramfs inline; do
        printf '%s ---644 0 0 %s/source/boot/%s\n' "$name" "$work" "$name"
    done
    printf '$\nmany d--755 0 0\n'
    for ((i=0;i<512;i++)); do
        printf '%d\n' "$i" > "source/many/file-$i"
        printf 'file-%d ---644 0 0 %s/source/many/file-%d\n' "$i" "$work" "$i"
    done
    printf '$\n$\n'
} > proto
cp -- "$carrier" "reader.so"
if [[ -n "$firmware" ]]; then cmp "$firmware" reader.so; fi
truncate -s 320M v4.img
mkfs.xfs -q -f -m crc=0 -p proto v4.img
sha256sum v4.img > v4.sha256
for module in "$carrier" "$work/reader.so"; do
    for sector in 512 4096; do
        "$reader" "$module" v4.img "$work/source" "$sector" clean
    done
done
sha256sum -c v4.sha256
