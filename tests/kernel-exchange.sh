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
exchange=$PWD
cc -std=c11 -O2 -Wall -Wextra -Werror -I"$common" tests/released_media.c -o "$out/create" -ldl
cc -std=c11 -O2 -Wall -Wextra -Werror -I"$common" -fno-tree-loop-distribute-patterns \
    tests/common_v2_media_test.c src/core/common_v2_{elf,module,memory}.c -o "$out/check"
bash tests/native/prepare.sh "$out" "$id"
# Retain only the metadata needed to diagnose a refused clean checkpoint.
cp --sparse=always "$out/media/provider.img" "$out/before.img"
if bash tests/native/linux.sh "$out" "$id" provider; then
    test -s "$out/media/provider-back.img"
    cd "$out/media"
    "$out/create" --exchange provider.img "$module" "$id" 4096 wide.img \
        /PROOF.BIN driver.bin /NEW.BIN created.bin
    "$out/check" "$module" "$id" wide.img driver.bin /PROOF.BIN 4096
    "$out/check" "$module" "$id" wide.img keep.bin /KEEP.BIN 4096
    "$out/check" "$module" "$id" wide.img created.bin /NEW.BIN 4096
    xfs_repair -n -f wide.img
    # Only disposable, unmounted copies are damaged here. A refusal must
    # leave the entire seeded destination unchanged.
    for damage in replica unmount; do
        cp --sparse=always provider.img "$damage.img"
        python3 - "$damage" <<'PY'
import sys
from struct import unpack_from
kind = sys.argv[1]
with open(kind + ".img", "r+b") as disk:
    header = disk.read(512)
    block = unpack_from(">I", header, 4)[0]
    ag = unpack_from(">I", header, 84)[0]
    assert block == 4096
    if kind == "replica":
        # A wrong free inode count in just one secondary superblock.
        disk.seek(ag * block + 136)
        disk.write((62).to_bytes(8, "big"))
    else:
        base = unpack_from(">Q", header, 48)[0] * block
        length = unpack_from(">I", header, 96)[0] * block
        assert length == 64 * 1024**2
        disk.seek(base)
        log = disk.read(length)
        candidates = []
        for pos in range(0, length, 512):
            if log[pos:pos+4] == bytes.fromhex("feedbabe") and unpack_from(">I", log, pos+40)[0]:
                lsn = unpack_from(">Q", log, pos+16)[0]
                assert (lsn & 0xffffffff) * 512 == pos
                candidates.append((lsn, pos))
        lsn, pos = max(candidates)
        assert lsn > 1 << 32
        size = unpack_from(">I", log, pos+320)[0]
        flag = (pos + ((size+32767)//32768)*512 + 9) % length
        assert log[flag] == 0x20
        disk.seek(base + flag)
        disk.write(b"\\x00")
PY
        if "$out/create" --exchange "$damage.img" "$module" "$id" 512 "$damage-back.img" \
              /PROOF.BIN driver.bin /NEW.BIN created.bin > "$damage.log" 2>&1; then
            echo "::error::Accepted $damage corruption"
            exit 1
        fi
        cat "$damage.log"
        grep -Eq 'FAILED:mount:-(3|8):0' "$damage.log"
        cmp "$damage.img" "$damage-back.img"
        echo "KERNEL_DAMAGE_REFUSAL_PASS $id $damage"
    done
    # A separately formatted V4 image has a 16 KiB inode chunk. Its
    # first data block can immediately follow the last 256-byte inode.
    rmdir mnt
    cd "$exchange"
    bash tests/native/linux.sh "$out" "$id" native
    cd "$out/media"
    test "$(od -An --endian=big -tu2 -j104 -N2 native.img)" -eq 256
    "$out/create" --exchange native.img "$module" "$id" 4096 compact.img \
        /PROOF.BIN driver.bin /NEW.BIN created.bin
    "$out/check" "$module" "$id" compact.img driver.bin /PROOF.BIN 4096
    "$out/check" "$module" "$id" compact.img keep.bin /KEEP.BIN 4096
    "$out/check" "$module" "$id" compact.img created.bin /NEW.BIN 4096
    xfs_repair -n -f compact.img
    python3 - <<'PY'
from struct import unpack_from
with open("native.img", "rb") as src, open("compact.img", "rb") as dst:
    sb = src.read(512)
    assert unpack_from(">Q", sb, 56)[0] == 128
    # The unrelated file and its original physical blocks must survive.
    for f in (src, dst):
        f.seek(132 * 256)
    before = src.read(256)
    assert before == dst.read(256)
    at = (unpack_from(">Q", before, 108)[0] >> 21) * 4096
    size = unpack_from(">Q", before, 56)[0]
    assert 0 < size < 65536
    src.seek(at)
    dst.seek(at)
    assert src.read(size) == dst.read(size) == open("keep.bin", "rb").read()
PY
    cp --sparse=always native.img bad-replica.img
    # The middle backup has no final root number. A plausible but
    # incorrect inode reference must never be treated as that sentinel.
    python3 - <<'PY'
from struct import unpack_from
with open("bad-replica.img", "r+b") as image:
    ag = unpack_from(">I", image.read(512), 84)[0]
    image.seek(2 * ag * 4096 + 56)
    image.write((129).to_bytes(8, "big"))
PY
    if "$out/create" --exchange bad-replica.img "$module" "$id" 512 refused.img \
            /PROOF.BIN driver.bin /NEW.BIN created.bin > refusal.log 2>&1; then
        echo "::error::Accepted inconsistent mkfs backup"
        exit 1
    fi
    grep -Eq 'FAILED:mount:-(3|8):0' refusal.log
    cmp bad-replica.img refused.img
    echo "XFS4 native 256-byte inode preservation and backup refusal PASS"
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
