import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import input3d_verify_release as verifier

_guard = False
_events = []


def audit(event, args):
    if _guard and (event.startswith(("subprocess.", "os.exec", "os.spawn", "os.posix_spawn"))
                   or event in ("os.system", "_winapi.CreateProcess")):
        _events.append(event)
        raise RuntimeError("process execution forbidden")


sys.addaudithook(audit)


def indirect_launcher():
    subprocess.run([sys.executable, "-c", "raise SystemExit(99)"], check=True)


class StaticSafety(unittest.TestCase):
    def test_indirect_subprocess_intercepted(self):
        global _guard
        _events.clear()
        _guard = True
        try:
            with self.assertRaises(RuntimeError):
                indirect_launcher()
        finally:
            _guard = False
        self.assertIn("subprocess.Popen", _events)

    def test_shell_intercepted(self):
        global _guard
        _events.clear()
        _guard = True
        try:
            with self.assertRaises(RuntimeError):
                os.system("echo forbidden")
        finally:
            _guard = False
        self.assertIn("os.system", _events)

    def test_missing_iso(self):
        with tempfile.TemporaryDirectory() as temp:
            with self.assertRaises(ValueError):
                verifier.verify_release(Path(temp) / "missing.iso", Path(temp) / "missing.json")

    def test_invalid_manifest(self):
        with tempfile.TemporaryDirectory() as temp:
            iso, manifest = Path(temp) / "test.iso", Path(temp) / "test.json"
            iso.write_bytes(b"test")
            manifest.write_text("{invalid", encoding="utf-8")
            with self.assertRaises(ValueError):
                verifier.verify_release(iso, manifest)

    @unittest.skipUnless(os.environ.get("GXOS_TEST_ISO"), "set GXOS_TEST_ISO for artifact integration")
    def test_real_iso_without_processes(self):
        global _guard
        iso = Path(os.environ["GXOS_TEST_ISO"])
        _events.clear()
        _guard = True
        try:
            result = verifier.verify_release(iso, iso.with_suffix(".manifest.json"))
        finally:
            _guard = False
        self.assertEqual(_events, [])
        self.assertEqual(result["guestLaunch"], "none")

    @unittest.skipUnless(os.environ.get("GXOS_TEST_ISO"), "set GXOS_TEST_ISO for artifact integration")
    def test_invalid_manifest_and_corruption(self):
        iso = Path(os.environ["GXOS_TEST_ISO"])
        manifest = json.loads(iso.with_suffix(".manifest.json").read_text(encoding="utf-8-sig"))
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            copy = root / iso.name
            copy.write_bytes(b"corrupt")
            path = root / "manifest.json"
            path.write_text(json.dumps(manifest), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "size mismatch"):
                verifier.verify_release(copy, path)
            manifest["isoByteSize"] = 7
            path.write_text(json.dumps(manifest), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
                verifier.verify_release(copy, path)


if __name__ == "__main__":
    unittest.main()
