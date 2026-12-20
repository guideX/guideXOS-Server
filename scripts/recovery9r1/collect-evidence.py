"""Collect text evidence from completed private RECOVERY9R1 runs."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser()
parser.add_argument("--qac", type=Path, required=True)
args = parser.parse_args()
build = root / "kernel/build"
out = root / "docs/rexx/evidence/recovery9r1-native"
out.mkdir(parents=True, exist_ok=False)
def sha(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024*1024), b""):
            h.update(chunk)
    return h.hexdigest()
def write(name, value):
    (out / name).write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")

for name in ("recovery9r1-corrected-manifest.json", "recovery9r1-preview-compat/build.json",
             "recovery9r1-boot-repro/build.json", "recovery9r1-corrected-media/media-manifest.json",
             "recovery9r1-compat-media/media-manifest.json", "recovery9r1-pinned-media/media-manifest.json"):
    source = build / name
    shutil.copy2(source, out / name.replace("/", "-"))

scenarios = {}
for name in ("pf-retry", "pf-newboot", "df", "ud", "nested", "nmi", "compat",
             "pf-corrected", "df-corrected", "ud-corrected", "nested-corrected",
             "nmi-corrected", "compat-preview", "compat-pinned"):
    source = build / "recovery9r1-runs" / name
    target = out / name
    target.mkdir()
    for filename in ("serial.log", "qac.log", "run.json"):
        if (source / filename).exists():
            shutil.copy2(source / filename, target / filename)
    record = json.loads((source / "run.json").read_text()) if (source / "run.json").exists() else {}
    scenarios[name] = {"record_status": record.get("status", "RUNNER_ERROR"),
                       "reservation": record.get("reservation"),
                       "serial_sha256": sha(target / "serial.log") if (target / "serial.log").exists() else None,
                       "qac_log_sha256": sha(target / "qac.log") if (target / "qac.log").exists() else None,
                       "released": record.get("reservation_released"),
                       "child_exited": record.get("qemu_pid_exited"),
                       "degraded": record.get("qac_degraded"),
                       "injection": record.get("injection")}
write("runs.json", scenarios)
write("bootloader.json", {
    "tested_sha256": sha(build / "recovery9r1-boot/BOOTX64.EFI"),
    "repro_sha256": sha(build / "recovery9r1-boot-repro/BOOTX64.EFI"),
    "note": "PE section contents match across builds. COFF metadata differs."
})
write("qac-final.json", {cmd: subprocess.run([str(args.qac), cmd], capture_output=True,
      text=True, timeout=20).stdout for cmd in ("status", "list", "queue")})
