"""RFC 10049 two-pass chained measurement tests using signed local operators."""

from __future__ import annotations

import hashlib
import socket
import sys
import threading
import time
import unittest
from dataclasses import replace
from pathlib import Path

from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tests"))
import roughtime_v1 as rt  # noqa: E402
from test_roughtime_v1 import FIXTURE_TIME, OTHER_KEY, ROOT_KEY, make_response, parse_request_nonce  # noqa: E402

THIRD_KEY = Ed25519PrivateKey.from_private_bytes(bytes.fromhex("44" * 32))
ROOT_KEYS = (ROOT_KEY, OTHER_KEY, THIRD_KEY)
ORDER = (2, 0, 1)


class LocalOperator:
    def __init__(self, index: int, midpoint_for_request=None, *, mode="normal"):
        self.index = index
        self.key = ROOT_KEYS[index]
        self.midpoint_for_request = midpoint_for_request or (lambda _count: FIXTURE_TIME)
        self.mode = mode
        self.requests: list[bytes] = []
        self.responses: list[bytes] = []
        self.errors: list[str] = []
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.socket.bind(("127.0.0.1", 0))
        self.socket.settimeout(0.05)
        self.address = self.socket.getsockname()
        self.stopping = threading.Event()
        self.thread = threading.Thread(target=self._serve, daemon=True)
        self.thread.start()

    def _serve(self):
        while not self.stopping.is_set():
            try:
                request, peer = self.socket.recvfrom(2048)
            except socket.timeout:
                continue
            except OSError:
                return
            self.requests.append(request)
            count = len(self.requests)
            if self.mode == "drop-second" and count == 2:
                continue
            try:
                nonce = parse_request_nonce(request)
                response = make_response(
                    request, nonce, root_key=self.key,
                    midpoint=self.midpoint_for_request(count),
                    radius=31 if self.mode == "wide-radius" else 3,
                    response_signature_corrupt=(self.mode == "bad-signature"),
                )
                if self.mode == "replay-second" and count == 2:
                    response = self.responses[0]
                if self.mode == "malformed":
                    response = response[:-1]
                self.responses.append(response)
                self.socket.sendto(response, peer)
            except Exception as exc:  # pragma: no cover - surfaced to test teardown
                self.errors.append(str(exc))

    def close(self):
        self.stopping.set()
        self.socket.close()
        self.thread.join(timeout=1)


class ChainedMeasurementTests(unittest.TestCase):
    def setUp(self):
        self.operators = [LocalOperator(index) for index in range(3)]
        self.servers = self._server_list()
        self.nonce_calls = [0]
        self.random_calls = [0]

    def tearDown(self):
        for operator in self.operators:
            operator.close()
        self.assertEqual([error for item in self.operators for error in item.errors], [])

    def _server_list(self):
        return tuple(
            rt.MeasurementServer(
                name=f"Fixture Operator {index}",
                operator_identity=f"operator-{index}",
                server_ip="127.0.0.1",
                port=operator.address[1],
                server_public_key=operator.key.public_key().public_bytes_raw(),
            )
            for index, operator in enumerate(self.operators)
        )

    def _nonce(self, count):
        self.assertEqual(count, 32)
        value = bytes([(0x80 + self.nonce_calls[0]) & 0xFF]) * 32
        self.nonce_calls[0] += 1
        return value

    def _random(self, count):
        self.assertEqual(count, 32)
        value = bytes([(0x10 + self.random_calls[0]) & 0xFF]) * 32
        self.random_calls[0] += 1
        return value

    def run_measurement(self, *, servers=None, monotonic_ns=time.monotonic_ns):
        return rt.run_measurement(
            self.servers if servers is None else servers,
            timeout_seconds=0.15,
            nonce_source=self._nonce,
            random_source=self._random,
            order_source=lambda count: ORDER,
            monotonic_ns=monotonic_ns,
        )

    def test_valid_three_operator_two_pass_sequence_and_transcript(self):
        result = self.run_measurement()
        self.assertEqual(result.status, "success")
        self.assertTrue(result.causal_consistent)
        self.assertTrue(result.operator_agreement_consistent)
        self.assertEqual(result.operator_agreement_status, "agreement")
        self.assertFalse(result.production_time_authorized)
        self.assertFalse(result.production_tls_lease_issued)
        self.assertEqual(len(result.probes), 6)
        self.assertEqual(tuple(p.server_index for p in result.probes), ORDER * 2)
        self.assertEqual(rt.validate_measurement_transcript(self.servers, result.probes), ("success", True))
        for index, probe in enumerate(result.probes):
            self.assertEqual(len(probe.request_packet), 1036)
            self.assertGreaterEqual(len(probe.response_packet), 12)
            self.assertEqual(parse_request_nonce(probe.request_packet), bytes.fromhex(probe.nonce_hex))
            if index == 0:
                self.assertIsNone(probe.random_input_hex)
            else:
                expected = hashlib.sha512(
                    result.probes[index - 1].response_packet + bytes.fromhex(probe.random_input_hex)
                ).digest()[:32]
                self.assertEqual(bytes.fromhex(probe.nonce_hex), expected)
        self.assertEqual([len(operator.requests) for operator in self.operators], [2, 2, 2])

    def test_initial_and_chain_entropy_fail_closed(self):
        result = rt.run_measurement(self.servers, nonce_source=lambda _n: b"short")
        self.assertEqual(result.status, "secure-random-failure")
        self.assertEqual(result.probes, ())
        result = rt.run_measurement(
            self.servers, nonce_source=lambda n: b"N" * n,
            random_source=lambda n: b"R" * n, order_source=lambda _n: ORDER,
        )
        self.assertEqual(result.status, "secure-random-failure")
        self.assertEqual(len(result.probes), 2)

    def test_repeated_operator_key_or_endpoint_is_rejected(self):
        duplicate_operator = list(self.servers)
        duplicate_operator[2] = replace(duplicate_operator[2], operator_identity="operator-1")
        self.assertEqual(self.run_measurement(servers=duplicate_operator).status, "invalid-configuration")
        duplicate_key = list(self.servers)
        duplicate_key[2] = replace(duplicate_key[2], server_public_key=duplicate_key[1].server_public_key)
        self.assertEqual(self.run_measurement(servers=duplicate_key).status, "invalid-configuration")
        duplicate_endpoint = list(self.servers)
        duplicate_endpoint[2] = replace(duplicate_endpoint[2], port=duplicate_endpoint[1].port)
        self.assertEqual(self.run_measurement(servers=duplicate_endpoint).status, "invalid-configuration")

    def test_single_unavailable_operator_fails_full_measurement(self):
        self.operators[2].mode = "drop-second"
        result = self.run_measurement()
        self.assertEqual(result.status, "incomplete-measurement")
        self.assertFalse(result.causal_consistent)
        self.assertEqual(len(result.probes), 4)

    def test_replayed_response_fails_nonce_binding(self):
        self.operators[0].mode = "replay-second"
        result = self.run_measurement()
        self.assertEqual(result.status, "invalid-response")
        self.assertIn("nonce", result.reason)
        self.assertEqual(len(result.probes), 5)
        self.assertIsNone(result.probes[-1].evidence)

    def test_bad_signature_and_malformed_response_are_rejected(self):
        self.operators[2].mode = "bad-signature"
        result = self.run_measurement()
        self.assertEqual(result.status, "invalid-response")
        self.assertIn("signature", result.reason)
        self.operators[2].mode = "malformed"
        result = self.run_measurement()
        self.assertEqual(result.status, "invalid-response")
        self.assertGreater(len(result.probes[-1].response_packet), 0)

    def test_invalid_expected_key_is_rejected(self):
        tampered = list(self.servers)
        tampered[2] = replace(tampered[2], server_public_key=b"\x99" * 32)
        result = self.run_measurement(servers=tampered)
        self.assertEqual(result.status, "invalid-response")

    def test_excessive_uncertainty_is_rejected(self):
        self.operators[2].mode = "wide-radius"
        result = self.run_measurement()
        self.assertEqual(result.status, "invalid-response")
        self.assertIn("uncertainty", result.reason)
        self.assertEqual(len(result.probes), 1)
        self.assertGreater(result.probes[0].evidence.estimated_uncertainty_seconds, 30)

    def test_invalid_uncertainty_policy_is_rejected_before_probing(self):
        result = rt.run_measurement(self.servers, max_uncertainty_seconds=0)
        self.assertEqual(result.status, "invalid-configuration")
        self.assertTrue(all(not operator.requests for operator in self.operators))

    def test_offline_validation_enforces_uncertainty_policy(self):
        result = self.run_measurement()
        self.assertEqual(result.status, "success")
        self.assertEqual(rt.validate_measurement_transcript(
            self.servers, result.probes, max_uncertainty_seconds=2), ("invalid-response", False))

    def test_invalid_radius_policy_is_rejected(self):
        result = rt.run_measurement(self.servers, max_radius_seconds=0,
                                    nonce_source=self._nonce, random_source=self._random,
                                    order_source=lambda _n: ORDER)
        self.assertEqual(result.status, "invalid-response")

    def test_second_pass_only_causal_conflict_preserves_report_evidence(self):
        self.operators[0].midpoint_for_request = lambda count: FIXTURE_TIME + (1000 if count == 2 else 0)
        result = self.run_measurement()
        self.assertEqual(result.status, "causal-inconsistency")
        self.assertFalse(result.operator_agreement_consistent)
        report = result.malfeasance_report()
        self.assertEqual(len(report["responses"]), 6)
        self.assertEqual(len(report["responses"][0]["request"]), 1384)
        self.assertNotIn("rand", report["responses"][0])
        self.assertTrue(all("rand" in item for item in report["responses"][1:]))

    def test_late_substantially_earlier_server_is_causally_inconsistent(self):
        self.operators[1].midpoint_for_request = lambda _count: FIXTURE_TIME - 1000
        result = self.run_measurement()
        self.assertEqual(result.status, "causal-inconsistency")
        self.assertEqual(len(result.probes), 6)

    def test_later_server_disagreement_is_separate_from_causal_status(self):
        self.operators[1].midpoint_for_request = lambda count: FIXTURE_TIME + (1000 if count == 2 else 0)
        result = self.run_measurement()
        self.assertEqual(result.status, "success")
        self.assertTrue(result.causal_consistent)
        self.assertFalse(result.operator_agreement_consistent)
        self.assertEqual(result.operator_agreement_status, "disagreement")

    def test_transcript_tampering_and_reordering_are_detected_offline(self):
        result = self.run_measurement()
        changed_nonce = list(result.probes)
        changed_nonce[2] = replace(changed_nonce[2], nonce_hex="00" * 32)
        self.assertEqual(rt.validate_measurement_transcript(self.servers, changed_nonce)[0],
                         "nonce-chain-failure")
        reordered = list(result.probes)
        reordered[0], reordered[1] = reordered[1], reordered[0]
        self.assertEqual(rt.validate_measurement_transcript(self.servers, reordered)[0],
                         "malformed-transcript")
        self.assertEqual(rt.validate_measurement_transcript(self.servers, result.probes[:-1])[0],
                         "malformed-transcript")
        malformed = list(result.probes)
        malformed[5] = replace(malformed[5], response_packet=b"ROUGHTIM")
        self.assertEqual(rt.validate_measurement_transcript(self.servers, malformed)[0],
                         "invalid-response")

    def test_mixed_boot_monotonic_reset_is_rejected(self):
        result = self.run_measurement()
        mixed_boot = list(result.probes)
        mixed_boot[3] = replace(
            mixed_boot[3],
            sent_monotonic_ns=mixed_boot[2].received_monotonic_ns - 1,
            received_monotonic_ns=mixed_boot[2].received_monotonic_ns,
        )
        self.assertEqual(rt.validate_measurement_transcript(self.servers, mixed_boot)[0],
                         "monotonic-discontinuity")

    def test_total_duration_bound_is_enforced(self):
        class Clock:
            def __init__(self):
                self.value = 0
                self.calls = 0

            def __call__(self):
                value = self.value
                self.calls += 1
                if self.calls % 2 == 1:
                    self.value += 5_000_000_000
                return value

        result = self.run_measurement(monotonic_ns=Clock())
        self.assertIn(result.status, ("measurement-timeout", "invalid-response"))


if __name__ == "__main__":
    unittest.main()
