import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from datetime import datetime, timedelta, timezone

from cryptography import x509
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.x509.oid import ExtendedKeyUsageOID, NameOID, ObjectIdentifier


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


def _der_tlv(tag, payload):
    length = len(payload)
    if length < 128:
        encoded_length = bytes([length])
    else:
        encoded = length.to_bytes((length.bit_length() + 7) // 8, "big")
        encoded_length = bytes([0x80 | len(encoded)]) + encoded
    return bytes([tag]) + encoded_length + payload


def _make_synthetic_path(output_dir, *, leaf_dp_reasons=None, leaf_cdp_issuer=False):
    output_dir.mkdir(parents=True, exist_ok=True)
    root_key = ec.derive_private_key(0x102030405060708090A0B0C0D0E0F, ec.SECP384R1())
    issuer_key = ec.derive_private_key(0x2030405060708090A0B0C0D0E0F10, ec.SECP384R1())
    leaf_key = ec.derive_private_key(0x30405060708090A0B0C0D0E0F1020, ec.SECP384R1())
    root_name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "NAVHTTPS26 Synthetic Root")])
    issuer_name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "NAVHTTPS26 Synthetic Issuer")])
    leaf_name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "NAVHTTPS26 Synthetic Leaf")])
    valid_from = datetime(2026, 11, 1, 0, 0, 0)
    valid_to = datetime(2027, 12, 31, 23, 59, 59)

    root = (
        x509.CertificateBuilder()
        .subject_name(root_name)
        .issuer_name(root_name)
        .public_key(root_key.public_key())
        .serial_number(0x2601)
        .not_valid_before(valid_from)
        .not_valid_after(valid_to)
        .add_extension(x509.BasicConstraints(ca=True, path_length=1), critical=True)
        .add_extension(
            x509.KeyUsage(False, False, False, False, False, True, True, False, False),
            critical=True,
        )
        .add_extension(x509.SubjectKeyIdentifier.from_public_key(root_key.public_key()), critical=False)
        .add_extension(x509.AuthorityKeyIdentifier.from_issuer_public_key(root_key.public_key()), critical=False)
        .sign(root_key, hashes.SHA384())
    )
    issuer = (
        x509.CertificateBuilder()
        .subject_name(issuer_name)
        .issuer_name(root_name)
        .public_key(issuer_key.public_key())
        .serial_number(0x2602)
        .not_valid_before(valid_from)
        .not_valid_after(valid_to)
        .add_extension(x509.BasicConstraints(ca=True, path_length=0), critical=True)
        .add_extension(
            x509.KeyUsage(False, False, False, False, False, True, True, False, False),
            critical=True,
        )
        .add_extension(x509.SubjectKeyIdentifier.from_public_key(issuer_key.public_key()), critical=False)
        .add_extension(x509.AuthorityKeyIdentifier.from_issuer_public_key(root_key.public_key()), critical=False)
        .add_extension(
            x509.CRLDistributionPoints(
                [x509.DistributionPoint(
                    full_name=[x509.UniformResourceIdentifier("http://crl.navhttps26.test/root.crl")],
                    relative_name=None,
                    reasons=None,
                    crl_issuer=None,
                )]
            ),
            critical=False,
        )
        .sign(root_key, hashes.SHA384())
    )
    leaf_dp = x509.DistributionPoint(
        full_name=[x509.UniformResourceIdentifier("http://crl.navhttps26.test/issuer.crl")],
        relative_name=None,
        reasons=leaf_dp_reasons,
        crl_issuer=[x509.DirectoryName(issuer_name)] if leaf_cdp_issuer else None,
    )
    leaf = (
        x509.CertificateBuilder()
        .subject_name(leaf_name)
        .issuer_name(issuer_name)
        .public_key(leaf_key.public_key())
        .serial_number(0x2603)
        .not_valid_before(valid_from)
        .not_valid_after(valid_to)
        .add_extension(x509.BasicConstraints(ca=False, path_length=None), critical=True)
        .add_extension(
            x509.KeyUsage(True, False, False, False, False, False, False, False, False),
            critical=True,
        )
        .add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]), critical=False)
        .add_extension(
            x509.SubjectAlternativeName([
                x509.DNSName("digicert-tls-ecc-p384-root-g5.chain-demos.digicert.com")
            ]),
            critical=False,
        )
        .add_extension(x509.SubjectKeyIdentifier.from_public_key(leaf_key.public_key()), critical=False)
        .add_extension(x509.AuthorityKeyIdentifier.from_issuer_public_key(issuer_key.public_key()), critical=False)
        .add_extension(x509.CRLDistributionPoints([leaf_dp]), critical=False)
        .sign(issuer_key, hashes.SHA384())
    )

    chain_path = output_dir / "chain.pem"
    root_path = output_dir / "root.pem"
    chain_path.write_bytes(
        leaf.public_bytes(serialization.Encoding.PEM) + issuer.public_bytes(serialization.Encoding.PEM)
    )
    root_path.write_bytes(root.public_bytes(serialization.Encoding.PEM))
    return {
        "chain": chain_path,
        "root": root_path,
        "leaf": leaf,
        "root_name": root_name,
        "issuer_name": issuer_name,
        "issuer_key": issuer_key,
        "root_key": root_key,
    }


def _make_synthetic_crl_pair(output_dir, path, *, idp_mode="matching", revoked_serial=None,
                             other_serial=None, stale=False, future=False,
                             wrong_signature=False, wrong_issuer=False,
                             unknown_critical=False):
    output_dir.mkdir(parents=True, exist_ok=True)
    now = datetime(2026, 12, 1, 12, 0, 0)
    this_update = now - timedelta(hours=1)
    next_update = now + timedelta(days=7)
    if stale:
        next_update = now - timedelta(seconds=1)
    if future:
        this_update = now + timedelta(seconds=1)

    uri = "http://crl.navhttps26.test/issuer.crl"
    idp_extension = None
    if idp_mode == "duplicate":
        uri_tlv = _der_tlv(0x86, uri.encode("ascii"))
        full_name = _der_tlv(0xA0, uri_tlv)
        point = _der_tlv(0xA0, full_name)
        idp_der = _der_tlv(0x30, point + point)
        idp_extension = x509.UnrecognizedExtension(ObjectIdentifier("2.5.29.28"), idp_der)
    elif idp_mode == "malformed":
        idp_extension = x509.UnrecognizedExtension(
            ObjectIdentifier("2.5.29.28"), _der_tlv(0x30, _der_tlv(0xA1, b"\x05\x00"))
        )
    elif idp_mode == "matching" or idp_mode == "mismatch" or idp_mode in {
        "only-user", "only-ca", "indirect", "limited-reasons", "relative"
    }:
        full_name = [x509.UniformResourceIdentifier(
            "http://crl.navhttps26.test/different.crl" if idp_mode == "mismatch" else uri
        )]
        relative_name = None
        if idp_mode == "relative":
            full_name = None
            relative_name = x509.RelativeDistinguishedName([
                x509.NameAttribute(NameOID.COMMON_NAME, "issuer-crl")
            ])
        idp_extension = x509.IssuingDistributionPoint(
            full_name=full_name,
            relative_name=relative_name,
            only_contains_user_certs=idp_mode == "only-user",
            only_contains_ca_certs=idp_mode == "only-ca",
            only_some_reasons=frozenset({x509.ReasonFlags.key_compromise})
                if idp_mode == "limited-reasons" else None,
            indirect_crl=idp_mode == "indirect",
            only_contains_attribute_certs=False,
        )

    crl_builder = (
        x509.CertificateRevocationListBuilder()
        .issuer_name(
            x509.Name([x509.NameAttribute(NameOID.COMMON_NAME,
                "NAVHTTPS26 Synthetic Issuer " if wrong_issuer else "NAVHTTPS26 Synthetic Issuer")])
        )
        .last_update(this_update)
        .next_update(next_update)
    )
    if idp_extension is not None:
        crl_builder = crl_builder.add_extension(idp_extension, critical=True)
    if unknown_critical:
        crl_builder = crl_builder.add_extension(
            x509.UnrecognizedExtension(ObjectIdentifier("1.2.3.4.5.26"), b"\x05\x00"),
            critical=True,
        )
    for serial in (revoked_serial, other_serial):
        if serial is not None:
            revoked = (
                x509.RevokedCertificateBuilder()
                .serial_number(serial)
                .revocation_date(now - timedelta(days=1))
                .add_extension(x509.CRLReason(x509.ReasonFlags.key_compromise), critical=False)
                .build()
            )
            crl_builder = crl_builder.add_revoked_certificate(revoked)
    leaf_crl = crl_builder.sign(path["issuer_key"], hashes.SHA384())

    root_crl = (
        x509.CertificateRevocationListBuilder()
        .issuer_name(path["root_name"])
        .last_update(now - timedelta(hours=1))
        .next_update(now + timedelta(days=7))
        .sign(path["root_key"], hashes.SHA384())
    )
    leaf_bytes = leaf_crl.public_bytes(serialization.Encoding.DER)
    if wrong_signature:
        damaged = bytearray(leaf_bytes)
        damaged[-1] ^= 1
        leaf_bytes = bytes(damaged)
    leaf_path = output_dir / "issuer.crl"
    root_path = output_dir / "root.crl"
    leaf_path.write_bytes(leaf_bytes)
    root_path.write_bytes(root_crl.public_bytes(serialization.Encoding.DER))
    return leaf_path, root_path


class Navhttps25RevocationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cmake = shutil.which("cmake")
        ninja = shutil.which("ninja")
        openssl = shutil.which("openssl")
        if not cmake or not ninja or not openssl:
            raise unittest.SkipTest("NAVHTTPS25 host qualification needs cmake, ninja, and openssl")

        configured_output_root = os.environ.get("NAVHTTPS25_OUTPUT_ROOT")
        if configured_output_root:
            cls.output_root = Path(configured_output_root).resolve()
        else:
            # The historical output directory contains qualification evidence.
            # Default test runs must never overwrite its generated fixtures.
            temporary_output = tempfile.TemporaryDirectory(prefix="navhttps25-")
            cls.addClassCleanup(temporary_output.cleanup)
            cls.output_root = Path(temporary_output.name).resolve()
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

    def _invoke(self, mode, crl_a="-", crl_b="-", time_authenticated="1",
                chain=CHAIN, anchor=ANCHOR):
        return subprocess.run(
            [
                str(self.exe), mode, str(chain), str(anchor), str(crl_a), str(crl_b),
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

    def test_pinned_digicert_crls_produce_good_with_supported_idp_scope(self):
        evidence = json.loads((FIXTURES / "navhttps25" / "status-evidence.json").read_text(encoding="utf-8"))
        self.assertEqual(
            evidence["crls"][0]["sha256"],
            "d64f8bc074c8e7c5a24192d2909b503be101107c20b5d2346a008a7a907242c2",
        )
        result = self._invoke("pinned-crl", CRL_LEAF, CRL_INTERMEDIATE)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_STATUS=GOOD", result.stdout)

    def test_authentic_idp_is_critical_uri_full_name_with_default_scope(self):
        leaf_crl = x509.load_der_x509_crl(CRL_LEAF.read_bytes())
        idp_extension = leaf_crl.extensions.get_extension_for_class(
            x509.IssuingDistributionPoint
        )
        idp = idp_extension.value
        self.assertTrue(idp_extension.critical)
        self.assertIsNone(idp.relative_name)
        self.assertEqual(
            [name.value for name in idp.full_name],
            [
                "http://crl3.digicert.com/DigiCertG5TLSECCSHA3842021CA1-1.crl",
                "http://crl4.digicert.com/DigiCertG5TLSECCSHA3842021CA1-1.crl",
            ],
        )
        self.assertFalse(idp.only_contains_user_certs)
        self.assertFalse(idp.only_contains_ca_certs)
        self.assertIsNone(idp.only_some_reasons)
        self.assertFalse(idp.indirect_crl)
        self.assertFalse(idp.only_contains_attribute_certs)

        leaf = x509.load_der_x509_certificate(
            (FIXTURES / "navhttps24" / "presented-0.der").read_bytes()
        )
        points = leaf.extensions.get_extension_for_class(
            x509.CRLDistributionPoints
        ).value
        leaf_uris = {
            name.value
            for point in points
            for name in (point.full_name or [])
            if isinstance(name, x509.UniformResourceIdentifier)
        }
        self.assertEqual(leaf_uris, {name.value for name in idp.full_name})
        self.assertTrue(all(point.reasons is None and point.crl_issuer is None for point in points))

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

    def test_valid_scoped_crls_cannot_authorize_without_authenticated_time(self):
        authorized = self._invoke("pinned-crl", CRL_LEAF, CRL_INTERMEDIATE)
        self.assertEqual(authorized.returncode, 0, authorized.stdout + authorized.stderr)
        self.assertIn("NAVHTTPS25_STATUS=GOOD", authorized.stdout)
        denied = self._invoke("pinned-crl", CRL_LEAF, CRL_INTERMEDIATE, time_authenticated="0")
        self.assertEqual(denied.returncode, 1, denied.stdout + denied.stderr)
        self.assertIn("NAVHTTPS25_STATUS=UNAVAILABLE", denied.stdout)
        self.assertIn("authenticated-time-missing", denied.stdout)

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

    def _synthetic_chain_and_crls(self, name, **kwargs):
        case_dir = self.output_root / "synthetic-navhttps26" / name
        path = _make_synthetic_path(case_dir, **kwargs.pop("path_options", {}))
        leaf_crl, root_crl = _make_synthetic_crl_pair(case_dir, path, **kwargs)
        return path, leaf_crl, root_crl

    def test_synthetic_matching_idp_and_leaf_intermediate_coverage_are_good(self):
        path, leaf_crl, root_crl = self._synthetic_chain_and_crls("matching")
        result = self._invoke("synthetic-matching", leaf_crl, root_crl,
                              chain=path["chain"], anchor=path["root"])
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_STATUS=GOOD", result.stdout)
        self.assertIn("crls=2 entries=0,0", result.stdout)

    def test_synthetic_mismatched_distribution_point_is_invalid(self):
        path, leaf_crl, root_crl = self._synthetic_chain_and_crls("mismatch", idp_mode="mismatch")
        result = self._invoke("synthetic-mismatch", leaf_crl, root_crl,
                              chain=path["chain"], anchor=path["root"])
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_STATUS=INVALID", result.stdout)

    def test_unsupported_idp_scope_encodings_are_invalid(self):
        for mode in ("only-user", "only-ca", "indirect", "limited-reasons", "relative"):
            with self.subTest(idp_mode=mode):
                path, leaf_crl, root_crl = self._synthetic_chain_and_crls(
                    "unsupported-" + mode, idp_mode=mode
                )
                result = self._invoke("synthetic-" + mode, leaf_crl, root_crl,
                                      chain=path["chain"], anchor=path["root"])
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                self.assertIn("NAVHTTPS25_STATUS=INVALID", result.stdout)

    def test_duplicate_malformed_idp_and_unknown_critical_extension_are_invalid(self):
        for mode, options in (
            ("duplicate-idp", {"idp_mode": "duplicate"}),
            ("malformed-idp", {"idp_mode": "malformed"}),
            ("unknown-critical", {"unknown_critical": True}),
        ):
            with self.subTest(case=mode):
                path, leaf_crl, root_crl = self._synthetic_chain_and_crls(mode, **options)
                result = self._invoke("synthetic-" + mode, leaf_crl, root_crl,
                                      chain=path["chain"], anchor=path["root"])
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                self.assertIn("NAVHTTPS25_STATUS=INVALID", result.stdout)

    def test_invalid_signature_is_rejected_after_parse(self):
        path, leaf_crl, root_crl = self._synthetic_chain_and_crls(
            "invalid-signature", wrong_signature=True
        )
        result = self._invoke("synthetic-invalid-signature", leaf_crl, root_crl,
                              chain=path["chain"], anchor=path["root"])
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_STATUS=INVALID", result.stdout)

    def test_similarly_named_wrong_issuer_der_is_unavailable(self):
        path, leaf_crl, root_crl = self._synthetic_chain_and_crls(
            "wrong-issuer-der", wrong_issuer=True
        )
        result = self._invoke("synthetic-wrong-issuer", leaf_crl, root_crl,
                              chain=path["chain"], anchor=path["root"])
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_STATUS=UNAVAILABLE", result.stdout)

    def test_wrong_serial_is_good_and_explicit_revoked_serial_is_revoked(self):
        other = 0x26FE
        path, leaf_crl, root_crl = self._synthetic_chain_and_crls(
            "wrong-serial", other_serial=other
        )
        result = self._invoke("synthetic-wrong-serial", leaf_crl, root_crl,
                              chain=path["chain"], anchor=path["root"])
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_STATUS=GOOD", result.stdout)

        path, leaf_crl, root_crl = self._synthetic_chain_and_crls(
            "revoked-serial", revoked_serial=0x2603
        )
        result = self._invoke("synthetic-revoked", leaf_crl, root_crl,
                              chain=path["chain"], anchor=path["root"])
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_STATUS=REVOKED", result.stdout)

    def test_stale_and_future_crls_are_invalid(self):
        for name, options in (("stale", {"stale": True}), ("future", {"future": True})):
            with self.subTest(case=name):
                path, leaf_crl, root_crl = self._synthetic_chain_and_crls(name, **options)
                result = self._invoke("synthetic-" + name, leaf_crl, root_crl,
                                      chain=path["chain"], anchor=path["root"])
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                self.assertIn("NAVHTTPS25_STATUS=INVALID", result.stdout)

    def test_missing_intermediate_crl_is_unavailable(self):
        path, leaf_crl, _ = self._synthetic_chain_and_crls("missing-intermediate")
        result = self._invoke("synthetic-missing-intermediate", leaf_crl, "-",
                              chain=path["chain"], anchor=path["root"])
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("NAVHTTPS25_STATUS=UNAVAILABLE", result.stdout)

    def test_certificate_reason_partition_and_crl_issuer_forms_are_rejected(self):
        for name, options in (
            ("cert-limited-reasons", {"path_options": {
                "leaf_dp_reasons": frozenset({x509.ReasonFlags.key_compromise})
            }}),
            ("cert-crl-issuer", {"path_options": {"leaf_cdp_issuer": True}}),
        ):
            with self.subTest(case=name):
                path, leaf_crl, root_crl = self._synthetic_chain_and_crls(name, **options)
                result = self._invoke("synthetic-" + name, leaf_crl, root_crl,
                                      chain=path["chain"], anchor=path["root"])
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                self.assertIn("NAVHTTPS25_STATUS=INVALID", result.stdout)


if __name__ == "__main__":
    unittest.main()
