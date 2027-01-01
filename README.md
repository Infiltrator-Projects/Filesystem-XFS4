# Filesystem-XFS4

## Offline engineering handbook

The [XFS version 4 handbook](docs/XFS4.pdf) explores **Legacy allocation-group metadata**. Its 43 pages include a worked image, annotated source, field tables, I/O traces, recovery exercises and a linked index.

The lab pins the provider source at [2f1c1182114a](https://github.com/Infiltrator-Projects/Filesystem-XFS4/tree/2f1c1182114ae1c0808b811f889cb2648cc9fb74). It exercises the stated geometry. The project’s qualification limits still apply.

Save the original PDF and extract the attached `workshop.zip`. With the Linux development tools listed in the lab, run these commands from the checkout root using a fresh study directory.

```sh
mkdir study
pdfdetach -save 1 -o study/workshop.zip docs/XFS4.pdf
cd study
unzip -q workshop.zip
sh run.sh
python3 construct.py empty
python3 construct.py example
cmp example.img specimen.img
```

The Python constructors use the recorded sector placements for this example. The separate compiled exercise calculates the layout through the formatter. Both work on new regular files without network access. See `START.txt` and `ORIGIN` in the attachment for prerequisites and source revisions.

The standalone `XFS4.so` Common V2 provider owns XFS version 4 (module ID `xfs4`, selector 4). XFS5 belongs to [Filesystem-XFS5](https://github.com/Infiltrator-Projects/Filesystem-XFS5). Both use the XFSB signature. The low four bits of the on-disk version select the provider.

The reader handles classic metadata, directory and file extents, and clean internal logs. Hosted formatting creates four equal allocation groups, 4096-byte blocks, 512-byte sectors and inodes, an internal 64 MiB log, classic free space trees and v2 inodes. Use a power-of-two volume from 512 MiB through 16 GiB. The host may expose 512-byte or 4096-byte sectors. The default is 1 GiB.

Offline changes, consistency checking and relocation require the verified four-group geometry, a shortform root and the supported extent layout. The writer requires exclusive durable access. Unsupported layouts cannot be edited. A marked interrupted relocation requires explicit recovery. BOOT uses the same module read-only.

GitHub Actions runs Common V2 contract, lifecycle and interrupted-operation tests, reads independent `mkfs.xfs -m crc=0` images and checks the writer's media with `xfs_repair -n`. The package supplies one module and the technical manual.

The shared reader, packaging and test infrastructure were adapted from [Filesystem-XFS5 at c34e038](https://github.com/Infiltrator-Projects/Filesystem-XFS5/tree/c34e038d8ec6ef897ef5cef5c2acebf9ed2cd597). See the [XFS4 technical reference](docs/XFS4-TECHNICAL-REFERENCE.md) and [licence](LICENSE).

## Clean Linux unmounts

The offline writer accepts a clean Linux unmount on provider-created XFS4 volumes within the four-group, shortform-root profile. It verifies the last unmount record, compares all three backup superblocks, and checks the active counters against file extents and both free-space trees. A regular file can have an empty extent-format attribute fork. Nonempty attributes, replay and general updates to arbitrary mkfs.xfs images are outside this profile.

The release check uses disposable images, Linux file creation, an offline replacement and a second Linux mount. It also tests a 4 KiB host transfer, xfs_repair in read-only mode and write refusal on damaged copies.

## Offline inode identity

Within the single inode chunk, shortform directory entries can refer to live regular files in any slot order. Removing a file leaves surviving inode numbers and generations intact. A new file can reuse the freed slot. The writer checks for duplicate references, verifies the free mask against the inode tree and limits inline extent records to the data fork when an empty attribute fork is present. This does not add support for additional inode chunks or nonempty attribute forks.

## Classic 256-byte inodes

The offline editor also accepts a clean Linux unmount on an independently created four-group `mkfs.xfs -m crc=0` volume with 256-byte inodes, a 64 MiB internal log at AG 2 block 4, root inode 128 and a single inode chunk. The 16 KiB chunk, allocation-group freelists, old formatter backups and live file ownership are checked before any write. The editor preserves the inode width and does not move the log. Other metadata arrangements remain outside the writable profile. The release check requires writes originating in Linux and in the provider, Linux remounts, BOOT readback, preservation of the untouched file, rejection of an inconsistent backup and a read-only `xfs_repair` check.
