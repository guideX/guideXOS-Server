"""Isolated signed fixtures for the NAVHTTPS31 host authorization reference."""
from dataclasses import replace
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from navhttps31_time_authorization import assess
import test_roughtime_measurement as measurement_fixture


class AuthorizationReferenceTests(unittest.TestCase):
    def setUp(self):
        self.fixture = measurement_fixture.ChainedMeasurementTests()
        self.fixture.setUp()
        self.result = self.fixture.run_measurement()
        self.servers = self.fixture.servers
        self.probes = self.result.probes
        self.now = self.probes[-1].received_monotonic_ns

    def tearDown(self):
        self.fixture.tearDown()

    def test_signed_fixture_qualifies_candidate_only(self):
        result = assess(self.servers, self.probes, self.now)
        self.assertTrue(result["candidate_eligible"])
        self.assertFalse(result["production_authorized"])
        self.assertFalse(result["tls_lease"])
        self.assertFalse(result["crl_authorized"])

    def test_duplicate_operator_key_and_endpoint_rejected(self):
        for field in ("operator_identity", "server_public_key", "port"):
            servers = list(self.servers)
            servers[2] = replace(servers[2], **{field: getattr(servers[1], field)})
            self.assertFalse(assess(servers, self.probes, self.now)["candidate_eligible"])

    def test_unknown_key_rejected(self):
        servers = list(self.servers)
        servers[0] = replace(servers[0], server_public_key=b"\x99" * 32)
        self.assertFalse(assess(servers, self.probes, self.now)["candidate_eligible"])

    def test_stale_and_future_evidence_rejected(self):
        for now in (self.now - 1, self.now + 300_000_000_001):
            self.assertEqual(assess(self.servers, self.probes, now)["reason"], "stale-or-future")

    def test_replay_and_signature_tampering_rejected(self):
        for packet in (self.probes[0].response_packet,
                       self.probes[5].response_packet[:-1] + bytes([self.probes[5].response_packet[-1] ^ 1])):
            probes = list(self.probes)
            probes[5] = replace(probes[5], response_packet=packet)
            self.assertFalse(assess(self.servers, probes, self.now)["candidate_eligible"])

    def test_incomplete_and_reordered_evidence_rejected(self):
        probes = list(self.probes)
        probes[0], probes[1] = probes[1], probes[0]
        for altered in (probes, self.probes[:-1]):
            self.assertFalse(assess(self.servers, altered, self.now)["candidate_eligible"])

    def test_clock_disagreement_rejected(self):
        self.fixture.operators[1].midpoint_for_request = lambda count: measurement_fixture.FIXTURE_TIME + (1000 if count > 2 else 0)
        result = self.fixture.run_measurement()
        self.assertFalse(assess(self.servers, result.probes, self.now + 1_000_000_000)["candidate_eligible"])
