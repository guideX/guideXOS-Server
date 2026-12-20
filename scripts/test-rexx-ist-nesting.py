#!/usr/bin/env python3
"""Negative controls for the R5 offline IST verifier. Uses disposable copies."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile
from unittest.mock import patch

import rexx_ist_model as ist


def expect_rejection(label, operation):
    try:
        operation()
    except ValueError as error:
        print(f"PASS {label}: {error}")
        return
    raise RuntimeError(f"Verifier accepted {label}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--object", type=Path, required=True)
    parser.add_argument("--image", type=Path, required=True)
    args = parser.parse_args()
    listing = subprocess.check_output(["nm", "--defined-only", str(args.image)], encoding="utf-8")
    import re
    symbols = {name: int(address, 16) for address, name in
               re.findall(r"^([0-9a-f]+) [tTbBdDrR] (\S+)$", listing, re.M)}
    ist.audit_entry(args.object, False, "objdump", "nm", args.image, symbols)
    with tempfile.TemporaryDirectory() as temp:
        temp = Path(temp)
        altered = temp / "altered.o"
        subprocess.run(["objcopy", "--redefine-sym",
                        "gxos_exception_dispatch_active=unreviewed_gate",
                        str(args.object), str(altered)], check=True)
        raw = temp / "original.bin"
        subprocess.run(["objcopy", "-O", "binary", "--only-section=.text",
                        str(args.object), str(raw)], check=True)
        expect_rejection("changed relocation", lambda: ist.verify_linked_entry(
            altered, args.image, raw.read_bytes(), "objdump", symbols, False))
        corrupted = temp / "corrupted.pe"
        shutil.copyfile(args.image, corrupted)
        # Find the entry file offset using the same PE section metadata.
        sections = subprocess.check_output(["objdump", "-h", str(corrupted)], encoding="utf-8")
        match = re.search(r"^\s*\d+ \.text\s+[0-9a-f]+\s+([0-9a-f]+)\s+[0-9a-f]+\s+([0-9a-f]+)",
                          sections, re.M)
        if not match:
            raise RuntimeError("Missing PE text section")
        vma, offset = (int(x, 16) for x in match.groups())
        with corrupted.open("r+b") as stream:
            stream.seek(offset + symbols["gxos_ist_entry_begin"] - vma)
            value = stream.read(1)
            stream.seek(-1, 1)
            stream.write(bytes([value[0] ^ 1]))
        expect_rejection("changed linked entry", lambda: ist.audit_entry(
            args.object, False, "objdump", "nm", corrupted, symbols))
        expect_rejection("wrong profile", lambda: ist.audit_entry(
            args.object, True, "objdump", "nm", args.image, symbols))
    with patch.object(ist, "admit", lambda cs, in_entry, busy: not busy):
        expect_rejection("missing early/late RIP guard", lambda: ist.model(False))
    with patch.object(ist, "LANDING", 0):
        expect_rejection("overlapping work and landing", lambda: ist.model(False))


if __name__ == "__main__":
    main()
