import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from datetime import datetime, timezone

from cryptography import x509


ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "tests" / "fixtures"
CHAIN = FIXTURES / "navhttps24" / "g5-self-signed-path.pem"
ANCHOR = FIXTURES / "navhttps24" / "g5-root.pem"
CRL_LEAF = FIXTURES / "navhttps25" / "leaf-issuer-ca1.crl"
CRL_INTERMEDIATE = FIXTURES / "navhttps25" / "intermediate-issuer-g5.crl"


def _run(args, *, cwd=None):
    result = subprocess.run(args, cwd=cwd, text=True, capture_output=True, check=False)
    if result.returncode:
        raise RuntimeError(
            f"command failed ({result.returncode}): {args}\n{result.stdout}\n{result.stderr}"
        )
    return result


def _make_synthetic_crls(openssl, output_dir):
    output_dir.mkdir(parents=True, exist_ok=True)
    (output_dir / "newcerts").mkdir()
    (output_dir / "index.txt").write_text("", encoding="ascii")
    (output_dir / "serial").write_text("1000\n", encoding="ascii")
    (output_dir / "crlnumber").write_text("1000\n", encoding="ascii")
    config = output_dir / "openssl.cnf"
    config_lines = [
        "[ ca ]", "default_ca = CA_default", "[ CA_default ]", "dir = .",
        "database = $dir/index.txt", "new_certs_dir = $dir/newcerts",
        "certificate = $dir/ca.pem", "private_key = $dir/ca.key",
        "serial = $dir/serial", "crlnumber = $dir/crlnumber", "default_md = sha384",
        "default_days = 3650", "default_crl_days = 7", "policy = policy_any",
        "crl_extensions = crl_ext", "[ policy_any ]", "commonName = supplied",
        "[ crl_ext ]", "authorityKeyIdentifier = keyid:always",
    ]
    config.write_text("\n".join(config_lines) + "\n", encoding="ascii")
    _run(
        [openssl, "ecparam", "-name", "secp384r1", "-genkey", "-noout", "-out", "ca.key"],
        cwd=output_dir,
    )
    _run(
        [
            openssl, "req", "-new", "-x509", "-key", "ca.key", "-sha384",
            "-out", "ca.pem", "-days", "3650", "-subj", "/CN=NAVHTTPS25 Synthetic CRL Test CA",
            "-addext", "basicConstraints=critical,CA:TRUE",
            "-addext", "keyUsage=critical,keyCertSign,cRLSign",
        ],
        cwd=output_dir,
    )
    outputs = []
    for number in (1, 2):
        pem = f"crl-{number}.pem"
        der = output_dir / f"crl-{number}.der"
        _run([openssl, "ca", "-config", str(config), "-gencrl", "-batch", "-out", pem], cwd=output_dir)
        _run([openssl, "crl", "-in", pem, "-outform", "DER", "-out", str(der)], cwd=output_dir)
        outputs.append(der)
    (output_dir / "ca.key").unlink()
    return outputs


class Navhttps25RevocationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cmake = shutil.which("cmake")
        ninja = shutil.which("ninja")
        openssl = shutil.which("openssl")
        if not cmake or not ninja or not openssl:
            raise unittest.SkipTest("NAVHTTPS25 host qualification needs cmake, ninja, and openssl")

        cls.output_root = ROOT / "out" / "navhttps25-20261201"
        cls.build_dir = cls.output_root / "crl-test-build"
        cls.output_root.mkdir(parents=True, exist_ok=True)
        output_root = cls.output_root.resolve()
        for stale_key in cls.output_root.glob("synthetic-crls-*/ca.key"):
            if stale_key.parent.resolve().parent != output_root:
                raise RuntimeError("refusing to clean synthetic key outside NAVHTTPS25 output root")
            stale_key.unlink()
        _run(
            [
                cmake, "-S", str(ROOT / "tests" / "navhttps25"),
                "-B", str(cls.build_dir), "-G", "Ninja",
                f"-DGUIDEXOS_REPO_ROOT={ROOT}",
                f"-DMBEDTLS_ROOT={ROOT / 'third_party' / 'mbedtls'}",
                "-DCMAKE_BUILD_TYPE=Debug",
            ],
            cwd=ROOT,
        )
        _run([cmake, "--build", str(cls.build_dir), "--target", "navhttps25_crl_verifier"], cwd=ROOT)
        cls.exe = cls.build_dir / "navhttps25_crl_verifier.exe"
        cls.synthetic_dir = Path(tempfile.mkdtemp(prefix="synthetic-crls-", dir=cls.output_root))
        cls.synthetic_crls = _make_synthetic_crls(openssl, cls.synthetic_dir)

    def _invoke(self, mode, crl_a="-", crl_b="-", time_authenticated="1"):
        return subprocess.run(
            [
                str(self.exe), mode, str(CHAIN), str(ANCHOR), str(crl_a), str(crl_b),
                time_authenticated,
            ],
            cwd=ROOT,
            text=True,
            capture_output=True,
            check=False,
        )

    def test_required_missing_crls_are_unavailable_after_chain_pass(self):
        result = self._invoke("missing")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_BASELINE_NO_CRL=PASS", result.stdout)
        self.assertIn("NAVHTTPS25_STATUS=UNAVAILABLE", result.stdout)

    def test_pinned_digicert_crls_fail_closed_when_mbedtls_cannot_parse_them(self):
        evidence = json.loads((FIXTURES / "navhttps25" / "status-evidence.json").read_text(encoding="utf-8"))
        self.assertEqual(
            evidence["crls"][0]["sha256"],
            "d64f8bc074c8e7c5a24192d2909b503be101107c20b5d2346a008a7a907242c2",
        )
        result = self._invoke("pinned-crl", CRL_LEAF, CRL_INTERMEDIATE)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_STATUS=INVALID", result.stdout)
        self.assertNotIn("NAVHTTPS25_STATUS=GOOD", result.stdout)

    def test_captured_crl_names_serials_and_fixture_freshness(self):
        leaf = x509.load_der_x509_certificate((FIXTURES / "navhttps24" / "presented-0.der").read_bytes())
        intermediate = x509.load_der_x509_certificate((FIXTURES / "navhttps24" / "presented-1.der").read_bytes())
        root = x509.load_der_x509_certificate((FIXTURES / "navhttps24" / "presented-2.der").read_bytes())
        leaf_crl = x509.load_der_x509_crl(CRL_LEAF.read_bytes())
        intermediate_crl = x509.load_der_x509_crl(CRL_INTERMEDIATE.read_bytes())
        evaluation_time = datetime(2026, 12, 1, 12, 0, tzinfo=timezone.utc)

        self.assertEqual(leaf_crl.issuer.public_bytes(), intermediate.subject.public_bytes())
        self.assertEqual(intermediate_crl.issuer.public_bytes(), root.subject.public_bytes())
        self.assertFalse(any(entry.serial_number == leaf.serial_number for entry in leaf_crl))
        self.assertFalse(any(entry.serial_number == intermediate.serial_number for entry in intermediate_crl))
        for crl in (leaf_crl, intermediate_crl):
            self.assertLessEqual(crl.last_update_utc, evaluation_time)
            self.assertGreater(crl.next_update_utc, evaluation_time)

    def test_authenticated_time_is_required(self):
        result = self._invoke("missing-time", time_authenticated="0")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_STATUS=UNAVAILABLE", result.stdout)
        self.assertIn("authenticated-time-missing", result.stdout)

    def test_explicit_authorization_is_required(self):
        result = self._invoke("no-authorization")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_STATUS=UNAVAILABLE", result.stdout)
        self.assertIn("authorization-missing", result.stdout)

    def test_wrong_issuer_crls_do_not_satisfy_required_evidence(self):
        first, second = self.synthetic_crls
        result = self._invoke("wrong-issuer", first, second)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_BASELINE_NO_CRL=PASS", result.stdout)
        self.assertIn("NAVHTTPS25_STATUS=UNAVAILABLE", result.stdout)

    def test_malformed_and_oversized_crls_are_invalid(self):
        with tempfile.TemporaryDirectory(prefix="navhttps25-invalid-crl-") as directory:
            malformed = Path(directory) / "malformed.der"
            malformed.write_bytes(b"not a CRL")
            result = self._invoke("malformed", malformed)
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            self.assertIn("NAVHTTPS25_STATUS=INVALID", result.stdout)

            oversized = Path(directory) / "oversized.der"
            oversized.write_bytes(b"x" * (64 * 1024 + 1))
            result = self._invoke("oversized", oversized)
            self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
            self.assertIn("NAVHTTPS25_STATUS=INVALID", result.stdout)

    def test_crl_append_allocation_failure_preserves_prior_list_and_recovery(self):
        first, second = self.synthetic_crls
        result = subprocess.run(
            [str(self.exe), "append-failure", str(CHAIN), str(ANCHOR), str(first), str(second), "1"],
            cwd=ROOT,
            text=True,
            capture_output=True,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_APPEND_FAILURE=PASS", result.stdout)
        self.assertIn("prior_crl_preserved=1 verification_after_failure=0", result.stdout)
        self.assertIn("NAVHTTPS25_APPEND_RECOVERY=PASS crls=2", result.stdout)


if __name__ == "__main__":
    unittest.main()
