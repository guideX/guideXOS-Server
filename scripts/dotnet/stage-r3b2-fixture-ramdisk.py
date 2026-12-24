#!/usr/bin/env python3
"""Add /WALL/C102.ELF to one isolated guideXOS FAT32 ramdisk copy.

usage: stage-r3b2-fixture-ramdisk.py <run-directory> <source-ramdisk>
                                     <expected-source-sha256> <fixture.elf>

Copies the source ramdisk to <run>/esp/ramdisk.img, creates the file there and
writes <run>/ramdisk-staging.json. Every pre-existing file must be unchanged;
the accepted Notes image in /APPS/GXOSAPP.ELF is left exactly as it was.
"""

import importlib.util
import json
import pathlib
import struct
import sys

HERE = pathlib.Path(__file__).resolve().parent
_spec = importlib.util.spec_from_file_location("stage_c187", HERE / "stage-c187-ramdisk.py")
c187 = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(c187)
TARGET = "/WALL/C102.ELF"
SHORT_NAME = b"C102    ELF"


def free_entry(fs, directory_cluster):
    """Offset of an unused 32-byte entry; extends the directory if full."""
    chain = fs.chain(directory_cluster)
    for cluster in chain:
        start = fs.cluster_offset(cluster)
        for position in range(start, start + fs.cluster_bytes, 32):
            if fs.data[position] == 0xE5:
                return position
            if fs.data[position] == 0x00:
                # End marker: the entry after it must also read as the end.
                following = position + 32
                if following < start + fs.cluster_bytes:
                    fs.data[following] = 0x00
                    return position
                break
    extra = fs.allocate_free_clusters(1, set(chain))[0]
    fs.set_fat_next(chain[-1], extra)
    fs.set_fat_next(extra, c187.FAT_EOC)
    start = fs.cluster_offset(extra)
    fs.data[start:start + fs.cluster_bytes] = bytes(fs.cluster_bytes)
    return start


def main(argv):
    if len(argv) != 5:
        raise SystemExit(__doc__)
    run, source, expected, fixture = (pathlib.Path(argv[1]).resolve(), pathlib.Path(argv[2]).resolve(),
                                      argv[3].upper(), pathlib.Path(argv[4]).resolve())
    target = run / "esp" / "ramdisk.img"
    if target.exists():
        raise SystemExit(f"refusing to overwrite {target}")
    original = source.read_bytes()
    if c187.sha256_bytes(original) != expected:
        raise SystemExit("source ramdisk hash mismatch")
    elf = fixture.read_bytes()
    if not elf.startswith(b"\x7fELF"):
        raise SystemExit("fixture is not an ELF image")
    target.write_bytes(original)

    fs = c187.GuideXosFat32(target)
    before = fs.snapshot_files()
    if TARGET in before:
        raise SystemExit(f"{TARGET} already exists in the source ramdisk")
    entry = free_entry(fs, fs.find_path("/WALL")[2])
    count = (len(elf) + fs.cluster_bytes - 1) // fs.cluster_bytes
    clusters = fs.allocate_free_clusters(count, set())
    for index, cluster in enumerate(clusters):
        fs.set_fat_next(cluster, clusters[index + 1] if index + 1 < count else c187.FAT_EOC)
        part = elf[index * fs.cluster_bytes:(index + 1) * fs.cluster_bytes]
        start = fs.cluster_offset(cluster)
        fs.data[start:start + fs.cluster_bytes] = part.ljust(fs.cluster_bytes, b"\0")
    record = bytearray(32)
    record[0:11] = SHORT_NAME
    record[11] = 0x20
    struct.pack_into("<H", record, 20, clusters[0] >> 16)
    struct.pack_into("<H", record, 26, clusters[0] & 0xFFFF)
    struct.pack_into("<I", record, 28, len(elf))
    fs.data[entry:entry + 32] = record
    fs.write_image()

    after = c187.GuideXosFat32(target).snapshot_files()
    added = after.pop(TARGET, None)
    if after != before or added is None or added["sha256"] != c187.sha256_bytes(elf):
        target.unlink()
        raise SystemExit("staging changed another file or did not round-trip")
    if c187.sha256_bytes(source.read_bytes()) != expected:
        raise SystemExit("source ramdisk was modified")
    report = {
        "result": "PASS",
        "sourceRamdisk": str(source),
        "sourceRamdiskSha256": expected,
        "ramdiskSha256": c187.sha256_bytes(target.read_bytes()),
        "targetPath": TARGET,
        "fixtureBytes": len(elf),
        "fixtureSha256": added["sha256"],
        "preservedFiles": len(before),
        "notesImageSha256": before["/APPS/GXOSAPP.ELF"]["sha256"],
    }
    (run / "ramdisk-staging.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
