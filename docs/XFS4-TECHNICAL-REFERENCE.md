# XFS version 4: technical reference

## 1. Scope and evidence

This provider owns legacy non-CRC XFS version 4. Version 5 with CRC-enabled metadata is assigned to Filesystem-XFS5. The inherited combined reader is the extraction baseline; this reference does not claim an independent build or complete V4 implementation. Native V4 geometry and feature choices remain within this provider. XFS uses allocation groups, B-trees, extent mapping and a metadata transaction log, not an ext-style allocation bitmap.

## 2. Native superblock

Ordinary superblock integers are big-endian. A superblock begins at volume byte zero and at each allocation-group start. Verify the version bits and native feature combination before admitting V4.

| Offset | Native field |
|---:|---|
| 0 | XFSB magic (0x58465342) |
| 4 | Block bytes |
| 8, 16, 24 | 64-bit data/realtime block counts and realtime extent count |
| 32 | UUID |
| 48, 56 | Internal log start, root inode |
| 64, 72 | Realtime bitmap/summary inode |
| 80, 84, 88 | Realtime extent size, blocks per AG, AG count |
| 92, 96 | Realtime bitmap blocks, log blocks |
| 100, 102, 104, 106 | 16-bit version, sector size, inode size, inodes per block |
| 108–119 | Volume label |
| 120–124 | Geometry exponents |
| 128, 136, 144, 152 | Inode and block counters (64-bit) |
| 200, 204 | Features2 and historical duplicate |

Validate geometry, the last shortened AG, sector alignment and power-of-two dimensions. Do not require V5 CRC fields, metadata UUIDs or V5-specific feature masks in a V4 header.

## 3. Addressing and allocation-group metadata

Let A be the AG-block exponent, G the actual blocks per group and B the filesystem block size. Encoded fsblock x decodes into AG = x >> A and relative block = x & (2^A−1). Its physical linear block is AG × G + relative, not necessarily x. For G=100000, A=17, AG 2 and relative block 300, the encoded value is 262444; the physical block is 200300.

An encoded inode number packs its AG above A+inopblog low bits. Resolve the group-relative block and in-block index and verify the inode chunk in the inode allocation tree before reading. At each AG start the AGF, AGI and AGFL follow the superblock at sector-relative offsets 1, 2 and 3. The block-number and count-ordered free-space trees must describe the same free ranges; AGFL is an allocation-tree reserve. Check duplicate and overlapping extents and actual group boundaries. The inode allocation tree uses 64-inode chunks with a free mask; validate the native unlinked inode buckets before reclamation.

## 4. Native inode and data mapping

Legacy inode magic IN occupies offset 0; mode is at 2, inode version at 4, data format at 5, UID/GID at 8/12, link count at 16, timestamps at 32/40/48, size at 56, allocated blocks at 64 and fork metadata near 76–83. The legacy inode core is 100 bytes. Local, extent, B-tree and device formats have distinct interpretation. V5 inode-v3 CRC/owner extensions are not the V4 inode format.

An ordinary extent is two big-endian 64-bit words w0,w1. Unwritten = bit 63 of w0; logical start = (w0>>9) & (2^54−1); encoded startblock = ((w0&0x1ff)<<43)|(w1>>21); block count = w1 & (2^21−1). Unwritten ranges and absent mappings read as zero; do not expose stale payload. Validate ordering, length, group bounds and EOF. Legacy ordinary B-tree headers are 16 bytes with short pointers and 24 with long pointers. Keys, pointers and records must use the correct format-specific geometry and level validation.

## 5. Directories and transaction semantics

Shortform directories reside within the inode; larger directories use native block, leaf and node structures. Legacy Dir2 data headers are 16 bytes, not V5 Dir3's 64 bytes. Live data records hold a 64-bit inode, name length, name, optional native filetype and trailing offset tag; align to eight bytes. Free entries begin with 0xffff and a length. Validate entry tags, names and hash-tree candidates. Hash collisions are not name equality.

V4 uses a native metadata journal. Inspect log state before admitting a stable reader; do not claim recovery of arbitrary dirty media or implement V5-only reverse-map/reflink semantics as native V4 features. Writable operations must preserve transaction, free-space and inode-tree invariants. Native formatting publishes consistent AG geometry, allocation roots, root inode and log; independent images and fault-injection must qualify native mutation and recovery.

## 6. Common V2 and qualification

Target the independent native V4 reader, formatter and applicable full filesystem operations. Hosted and freestanding readers share format semantics and use bounded partition-relative host I/O. No external mkfs, kernel VFS, FUSE, legacy ABI or fabricated success may be used in production. Validate non-CRC images with independent original tools as test oracles, compare file payloads and check metadata mutations; separate exact-revision implementation, runtime, release and BOOT evidence.

## References

- [Pinned combined reader](https://github.com/Infiltrator-Projects/Filesystem-XFS5/blob/fe41bcf3ebc3f726075a9a3705873a2b11964189/native/xfs_reader.c)
- [Inherited technical reference](https://github.com/Infiltrator-Projects/Filesystem-XFS5/blob/fe41bcf3ebc3f726075a9a3705873a2b11964189/docs/XFS-TECHNICAL-REFERENCE.md)
- [Linux v6.12 libxfs definitions](https://github.com/torvalds/linux/tree/v6.12/fs/xfs/libxfs)
- [Common V2 ABI](https://github.com/Infiltrator-Projects/Libraries/blob/main/docs/FILESYSTEM_COMMON_ABI_V2.md)
