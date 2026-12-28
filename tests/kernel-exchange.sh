#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Run the same Linux exchange as BOOT, with this candidate package.
set -euo pipefail
export LC_ALL=C
out=$(mktemp -d)
trap 'if ! mountpoint -q "$out/media/mnt"; then rm -rf -- "$out"; fi' EXIT
id=$1
module=$2
test -f "$module" && test ! -L "$module"
mkdir "$out/$id"
cp "$module" "$out/$id/"
sha256sum "$module"
common=$PWD/exchange-headers/include
cd exchange-boot
cc -std=c11 -O2 -Wall -Wextra -Werror -I"$common" tests/released_media.c -o "$out/create" -ldl
cc -std=c11 -O2 -Wall -Wextra -Werror -I"$common" -fno-tree-loop-distribute-patterns \
    tests/common_v2_media_test.c src/core/common_v2_{elf,module,memory}.c -o "$out/check"
bash tests/native/prepare.sh "$out" "$id"
# Retain only the metadata needed to diagnose a refused clean checkpoint.
cp --sparse=always "$out/media/provider.img" "$out/before.img"
if bash tests/native/linux.sh "$out" "$id" provider; then
    test -s "$out/media/provider-back.img"
    exit 0
fi
if mountpoint -q "$out/media/mnt"; then exit 1; fi
python3 - "$out/before.img" "$out/media/provider.img" <<'PY'
import sys
from struct import unpack_from
with open(sys.argv[1], "rb") as original, open(sys.argv[2], "rb") as changed:
    header = original.read(512)
    block = unpack_from(">I", header, 4)[0]
    agsize, count = unpack_from(">II", header, 84)
    assert block == 4096 and count == 4
    for group in range(count):
        for index in range(4):
            pos = (group * agsize + index) * block
            original.seek(pos)
            changed.seek(pos)
            a, b = original.read(block), changed.read(block)
            if a == b:
                continue
            diff = [f"{n}:{a[n:n+4].hex()}>{b[n:n+4].hex()}"
                    for n in range(0, block, 4) if a[n:n+4] != b[n:n+4]]
            print("Allocation group", group, "block", index, "words", len(diff), *diff[:64])
    for inode in (64, 67, 68):
        changed.seek(inode * 512)
        print("Inode", inode, changed.read(232).hex())
PY
exit 1
