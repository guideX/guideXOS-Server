"""Verify the separate public-preview compatibility guest and its lifecycle."""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location(
    "compat", ROOT / "scripts/verify-rexx-recovery9r2-compat.py")
compat = importlib.util.module_from_spec(spec)
spec.loader.exec_module(compat)

ELF = "36df7f7579b3ff44e1569c38d737125680ea1dc5b99f8ffaab94daa1f5ccfa03"
MEDIA = "f2643920cb0ffc5ee3ce66e82d4fa7f9438cf72225295313355b5ef37288bf47"
DATA = "3bd271619dec39122b4b4845cfb566019d495778f29815e5a2dff2c5f0664ea8"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require(condition, message):
    if not condition:
        raise ValueError(message)


def main():
    parser = argparse.ArgumentParser()
    for name in ("run", "build", "media", "output"):
        parser.add_argument("--" + name, required=True, type=Path)
    args = parser.parse_args()
    try:
        record = json.loads((args.run / "run.json").read_text())
        build = json.loads((args.build / "build.json").read_text())
        media = json.loads((args.media / "media-manifest.json").read_text())
        require(record["scenario"] == "compat" and record["status"] == "SERIAL_OBSERVED",
                "incomplete compatibility run")
        require(digest(args.build / "bin/kernel.elf") == record["kernel_sha256"] == ELF and
                media["files_sha256"]["esp/kernel.elf"] == ELF and
                media["esp_tree_sha256"] == record["source_esp_tree_sha256"] == MEDIA,
                "candidate or media identity mismatch")
        pe = digest(args.build / "bin/kernel.pe")
        require(pe == build["sha256"]["bin/kernel.pe"], "PE build identity mismatch")
        require(record["data_image_initial_sha256"] == DATA, "unexpected data image")
        require(record["serial_sha256"] == digest(args.run / "serial.log"), "serial hash mismatch")
        require(record.get("reservation_released") and record.get("qemu_pid_exited") and
                record.get("quit_requested") and record.get("qac_exit_code") == 0 and
                not record.get("qac_degraded") and not record.get("cleanup_error"), "cleanup unverified")
        qac = (args.run / "qac.log").read_text(errors="replace")
        reservation = record["reservation"]
        for marker in (f"QAC exclusive reservation granted: id={reservation}",
                       f"QAC QEMU launched: reservation={reservation} pid={record['qemu_pid']}",
                       f"QAC reservation released: id={reservation}"):
            require(marker in qac, "missing QAC provenance")
        result = compat.verify((args.run / "serial.log").read_text(errors="replace"))
        report = {"result": "PASS", "scope": "separate public-preview compatibility profile",
                  "kernel_elf_sha256": ELF, "kernel_pe_sha256": pe, "media_sha256": MEDIA,
                  "initial_data_sha256": DATA, "serial_sha256": record["serial_sha256"],
                  "reservation": reservation, "lifecycle": result}
        args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    except (KeyError, ValueError) as exc:
        parser.exit(1, f"FAIL: {exc}\n")
    print("PASS lifecycle")


if __name__ == "__main__":
    main()
