"""Package the committed qualification and its managed guest evidence."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--runs", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--tally-iso", required=True, type=Path)
    parser.add_argument("--viewer-iso", required=True, type=Path)
    parser.add_argument("--build-evidence", required=True, type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    def git(*values):
        return subprocess.check_output(["git", *values], cwd=root, text=True).strip()
    if git("branch", "--show-current") != "codex/s22r43r1" or git("status", "--porcelain"):
        raise RuntimeError("Package requires the clean qualification branch")
    args.output.mkdir(parents=True, exist_ok=False)
    for path, expected in (
        (args.tally_iso, "4f1a74b6c573e2b2172ce6dde633e2fb11ccdd2bfe446d3d9bfea85969b2cab1"),
        (args.viewer_iso, "6dfa1937f16568069977b6829d2457411ae340e8ab6f12afb3a8f2b155938e2f"),
    ):
        if digest(path) != expected:
            raise RuntimeError("Unexpected ISO identity")
        shutil.copy2(path, args.output / path.name)
    for name in ("tally-fxsave-final", "tally-xsave-final", "legacy-verified-fxsave",
                 "legacy-verified-xsave", "viewer-verified-fxsave", "viewer-verified-xsave",
                 "viewer-legacy-verified-fxsave", "viewer-legacy-verified-xsave"):
        source = args.runs / name
        summary = json.loads((source / "summary.json").read_text())
        if (not summary.get("reservationReleased") or summary.get("qacExitCode") != 0
                or not summary.get("sourceDataUnchanged") or not summary.get("liveChildIdentity")):
            raise RuntimeError("Unreleased reservation in " + name)
        gates = summary.get("gates", {})
        required = ("legacyFocus" if "legacy" in name else
                    "viewerLifecycle" if name.startswith("viewer") else "closeRelaunch")
        if not gates.get(required):
            raise RuntimeError("Missing scenario evidence in " + name)
        target = args.output / "guest" / name
        target.mkdir(parents=True)
        for path in source.iterdir():
            if path.is_file() and path.suffix in (".json", ".log", ".ppm") and path.name != "pointer.ppm":
                shutil.copy2(path, target / path.name)
    hosted = args.runs / "hosted"
    for path in hosted.rglob("*"):
        if path.is_file() and path.suffix in (".json", ".log", ".txt"):
            target = args.output / "hosted" / path.relative_to(hosted)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, target)
    build = args.output / "build-evidence"
    build.mkdir()
    shutil.copy2(args.runs / "build-verification.json", build / "build-verification.json")
    for name in ("final-census.json", "counter-verification.json"):
        shutil.copy2(root / "docs/evidence/s22r43r1" / name, args.output / name)
    for name in ("default-build-identity.txt", "diagnostic-build-identity.txt",
                 "default-build-id.txt", "diagnostic-build-id.txt",
                 "diagnostic-iso-report.json", "diagnostic-fat-report.json",
                 "counter-manifest.json", "SHA256-INVENTORY.json"):
        shutil.copy2(args.build_evidence / name, build / name)
    for name in ("RELEASE_S22R43R1_PROTECTED_GRAPHICAL_QUALIFICATION.md",
                 "QUALIFICATION_S22R43R1_TALLY_COUNTER.md", "QUALIFICATION_S22R42R1_S22R43R1_UPDATE.md"):
        shutil.copy2(root / "docs" / name, args.output / name)
    bundle = args.output / "S22R43R1-recovery.bundle"
    git("bundle", "create", str(bundle.resolve()), "refs/heads/codex/s22r43r1")
    git("bundle", "verify", str(bundle.resolve()))
    files = [{"path": p.relative_to(args.output).as_posix(), "bytes": p.stat().st_size,
              "sha256": digest(p)} for p in sorted(args.output.rglob("*")) if p.is_file()]
    inventory = {"branchHead": git("rev-parse", "HEAD"), "main": git("rev-parse", "main"),
                 "outcome": "S22R43R1_PROTECTED_GRAPHICAL_APP_PARTIAL", "files": files}
    (args.output / "SHA256-INVENTORY.json").write_text(json.dumps(inventory, indent=2)+"\n")
    for entry in files:
        path = args.output / entry["path"]
        if path.stat().st_size != entry["bytes"] or digest(path) != entry["sha256"]:
            raise RuntimeError("Inventory verification failed: " + entry["path"])
    print(f"Verified {len(files)} entries and complete recovery bundle")


if __name__ == "__main__":
    main()
