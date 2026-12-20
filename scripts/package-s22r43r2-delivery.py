"""Package the committed S22R43R2 qualification and verify every delivered file."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BRANCH = "codex/s22r43r2"

def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()

def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("artifacts", type=Path)
    parser.add_argument("output", type=Path)
    a = parser.parse_args()
    if git("branch", "--show-current") != BRANCH or git("status", "--porcelain"):
        raise RuntimeError("A clean qualification branch is required")
    build = json.loads((a.artifacts/"build-verification-v2.json").read_text(encoding="utf-8-sig"))
    guests = json.loads((a.artifacts/"guest-verification-v2.json").read_text())
    if build["status"] != "PASS" or build["isoSha256"] != guests["isoSha256"]:
        raise RuntimeError("Build and guest identities differ")
    image = a.artifacts/"final-image-v2"
    if sha(image/"S22R43R2-SECURITY-NOT-PUBLIC.iso") != guests["isoSha256"]:
        raise RuntimeError("ISO identity differs")
    a.output.mkdir(parents=True, exist_ok=False)
    shutil.copytree(image, a.output/"image")
    for profile in ("fxsave", "xsave"):
        src = a.artifacts/(profile+"-v2")
        summary = json.loads((src/"summary.json").read_text())
        if (summary["isoSha256"] != guests["isoSha256"] or
                summary["outcome"] != "SCENARIOS_COMPLETED" or
                not summary["reservationReleased"] or summary["qacExitCode"] != 0):
            raise RuntimeError("Incomplete guest run: "+profile)
        dst = a.output/"guest"/profile
        dst.mkdir(parents=True)
        for p in src.iterdir():
            if p.is_file() and p.suffix in (".json", ".log", ".ppm") and p.name != "pointer.ppm":
                shutil.copy2(p, dst/p.name)
        shutil.copy2(a.artifacts/(profile+"-counter-verification-v2.json"),
                     dst/"counter-verification.json")
    for name in ("build-verification-v2.json", "guest-verification-v2.json"):
        shutil.copy2(a.artifacts/name, a.output/name)
    for p in (a.artifacts/"hosted-v2").rglob("*"):
        if p.is_file() and p.suffix in (".json", ".log", ".txt"):
            target = a.output/"hosted"/p.relative_to(a.artifacts/"hosted-v2")
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(p, target)
    for name in ("RELEASE_S22R43R2_PROTECTED_GRAPHICAL_SECURITY.md",
                 "QUALIFICATION_S22R43R2_RESOURCE_ACCOUNTING.md",
                 "QUALIFICATION_S22R42_S22R43R2_UPDATE.md"):
        shutil.copy2(ROOT/"docs"/name, a.output/name)
    bundle = a.output/"S22R43R2-recovery.bundle"
    git("bundle", "create", str(bundle.resolve()), "refs/heads/"+BRANCH)
    git("bundle", "verify", str(bundle.resolve())
    )
    entries = [{"path": p.relative_to(a.output).as_posix(), "bytes": p.stat().st_size,
                "sha256": sha(p)} for p in sorted(a.output.rglob("*")) if p.is_file()]
    inventory = {"branchHead": git("rev-parse", "HEAD"), "main": git("rev-parse", "main"),
                 "buildSource": build["source"], "isoSha256": guests["isoSha256"],
                 "outcome": "S22R43R2_PROTECTED_GRAPHICAL_SECURITY_ACCEPTED", "files": entries}
    (a.output/"SHA256-INVENTORY.json").write_text(json.dumps(inventory, indent=2)+"\n")
    for entry in entries:
        p = a.output/entry["path"]
        if p.stat().st_size != entry["bytes"] or sha(p) != entry["sha256"]:
            raise RuntimeError("Inventory mismatch: "+entry["path"])
    print("Verified", len(entries), "files and complete recovery bundle")

if __name__ == "__main__":
    main()
