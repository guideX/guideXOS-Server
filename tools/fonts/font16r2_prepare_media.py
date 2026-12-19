"""Make a new disposable FAT32 image with a replacement root kernel.

The source is opened read-only. The destination must not exist. Only the
kernel chain, its directory entry, FAT mirrors and valid FSInfo hints change.
"""
import argparse
import hashlib
import mmap
import shutil
import struct
from pathlib import Path


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for data in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(data)
    return h.hexdigest()


def prepare(source, output, kernel, source_hash, old_kernel_hash):
    if source.resolve() == output.resolve() or digest(source) != source_hash.lower():
        raise ValueError("source identity mismatch")
    with source.open("rb") as src, output.open("xb") as dst:
        shutil.copyfileobj(src, dst, 1024 * 1024)
    with output.open("r+b") as stream, mmap.mmap(stream.fileno(), 0) as m:
        u16 = lambda p: struct.unpack_from("<H", m, p)[0]
        u32 = lambda p: struct.unpack_from("<I", m, p)[0]
        put32 = lambda p, v: struct.pack_into("<I", m, p, v)
        bps, spc, reserved, copies = u16(11), m[13], u16(14), m[16]
        fat_size, root, total = u32(36), u32(44), u32(32)
        if (m[510:512] != b"\x55\xaa" or bps != 512 or not spc or
                not reserved or not copies or not fat_size or total * bps > len(m)):
            raise ValueError("unsupported FAT32 geometry")
        first_data = reserved + copies * fat_size
        clusters = (total - first_data) // spc
        cluster_bytes = bps * spc
        fat_base = reserved * bps
        def valid(c):
            return 2 <= c < clusters + 2 and c * 4 < fat_size * bps
        def entry(c, copy=0):
            return u32(fat_base + copy * fat_size * bps + c * 4) & 0x0fffffff
        def offset(c):
            return (first_data + (c - 2) * spc) * bps
        def chain(c):
            result, seen = [], set()
            while c < 0x0ffffff8:
                if not valid(c) or c in seen:
                    raise ValueError("invalid cluster chain")
                seen.add(c)
                result.append(c)
                c = entry(c)
            return result
        root_chain = chain(root)
        matches = []
        for c in root_chain:
            for pos in range(offset(c), offset(c) + cluster_bytes, 32):
                if m[pos] == 0:
                    break
                if m[pos:pos+11] == b"KERNEL  ELF" and m[pos+11] != 0x0f:
                    matches.append(pos)
            else:
                continue
            break
        if len(matches) != 1:
            raise ValueError("root kernel entry missing or ambiguous")
        pos = matches[0]
        head = (u16(pos+20) << 16) | u16(pos+26)
        old_size = u32(pos+28)
        old_chain = chain(head)
        old_data = b"".join(m[offset(c):offset(c)+cluster_bytes] for c in old_chain)[:old_size]
        if len(old_data) != old_size or hashlib.sha256(old_data).hexdigest() != old_kernel_hash.lower():
            raise ValueError("original kernel identity mismatch")
        data = kernel.read_bytes()
        needed = (len(data) + cluster_bytes - 1) // cluster_bytes
        if not needed or needed < len(old_chain):
            raise ValueError("replacement must retain the existing chain")
        selected = list(old_chain)
        for c in range(2, clusters + 2):
            if len(selected) >= needed:
                break
            if valid(c) and entry(c) == 0:
                selected.append(c)
        if len(selected) != needed:
            raise ValueError("insufficient free clusters")
        for index, c in enumerate(selected):
            value = selected[index+1] if index+1 < len(selected) else 0x0fffffff
            for copy in range(copies):
                if entry(c, copy) != entry(c):
                    raise ValueError("FAT mirrors disagree")
            for copy in range(copies):
                p = fat_base + copy * fat_size * bps + c * 4
                put32(p, (u32(p) & 0xf0000000) | value)
            chunk = data[index*cluster_bytes:(index+1)*cluster_bytes]
            m[offset(c):offset(c)+cluster_bytes] = chunk.ljust(cluster_bytes, b"\0")
        put32(pos+28, len(data))
        fsinfo, backup = u16(48), u16(50)
        extra = len(selected) - len(old_chain)
        for sector in (fsinfo, backup + fsinfo):
            if sector >= reserved:
                continue
            p = sector * bps
            if u32(p) == 0x41615252 and u32(p+484) == 0x61417272:
                free = u32(p+488)
                if free != 0xffffffff:
                    put32(p+488, max(0, free-extra))
                put32(p+492, 0xffffffff)
        m.flush()
        reread = b"".join(m[offset(c):offset(c)+cluster_bytes] for c in chain(head))[:len(data)]
        if reread != data:
            raise ValueError("replacement readback failed")
    return digest(output)


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    for name in ("source", "output", "kernel"):
        p.add_argument("--" + name, type=Path, required=True)
    p.add_argument("--source-sha256", required=True)
    p.add_argument("--old-kernel-sha256", required=True)
    args = p.parse_args()
    print(prepare(args.source, args.output, args.kernel, args.source_sha256, args.old_kernel_sha256))
