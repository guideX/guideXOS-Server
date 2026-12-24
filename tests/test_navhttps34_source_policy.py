"""NAVHTTPS34 disabled source-policy candidate and live transcript checks."""

from __future__ import annotations

import base64
import hashlib
import json
import sys
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import roughtime_v1 as rt  # noqa: E402

POLICY_PATH = ROOT / "assets/time/roughtime-source-policy-candidate-navhttps34-v2.json"
EVIDENCE_PATH = ROOT / "docs/evidence/navhttps34-live/host-measurement.json"


class NavHttps34SourcePolicyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.policy = json.loads(POLICY_PATH.read_text(encoding="utf-8"))
        cls.evidence_bytes = EVIDENCE_PATH.read_bytes()
        cls.evidence = json.loads(cls.evidence_bytes)

    def test_candidate_has_separate_discovery_verification_eligibility_and_approval_states(self):
        policy = self.policy
        self.assertEqual(policy["candidate_id"], "NAVHTTPS34-RT-POLICY-2")
        self.assertEqual(policy["version"], 2)
        self.assertEqual(policy["authorization"]["state"], "disabled-unapproved")
        self.assertFalse(policy["authorization"]["production_trust_enabled"])
        self.assertFalse(policy["authorization"]["policy_signing_key_provisioned"])
        self.assertEqual(policy["authorization"]["signature_status"], "not-signed")
        self.assertEqual(len(policy["candidate_sources"]), 3)
        for source in policy["candidate_sources"]:
            self.assertTrue(source["source_state"]["discovered"])
            self.assertTrue(source["source_state"]["verified"])
            self.assertTrue(source["source_state"]["technically_eligible"])
            self.assertFalse(source["source_state"]["production_approved"])

    def test_three_operator_groups_keys_and_numeric_endpoints_are_distinct(self):
        sources = self.policy["candidate_sources"]
        self.assertEqual(len({item["operator_identity"] for item in sources}), 3)
        self.assertEqual(len({item["operator_group"] for item in sources}), 3)
        self.assertEqual(len({item["public_key_sha256"] for item in sources}), 3)
        self.assertEqual(
            len({(item["candidate_endpoint"]["ipv4"], item["candidate_endpoint"]["port"])
                 for item in sources}),
            3,
        )

    def test_public_key_fingerprints_and_key_identities_match_published_keys(self):
        for source in self.policy["candidate_sources"]:
            key = base64.b64decode(source["public_key_base64"], validate=True)
            self.assertEqual(len(key), 32)
            self.assertEqual(hashlib.sha256(key).hexdigest(), source["public_key_sha256"])
            self.assertEqual(
                hashlib.sha512(b"\xff" + key).digest()[:32].hex(),
                source["roughtime_key_identity"],
            )

    def test_policy_bounds_match_the_six_response_candidate(self):
        source_policy = self.policy["source_policy"]
        self.assertEqual(source_policy["required_distinct_operator_groups"], 3)
        self.assertEqual(source_policy["minimum_validated_response_count"], 6)
        self.assertIn("3-of-3", source_policy["quorum_rule"])
        self.assertEqual(source_policy["maximum_uncertainty_seconds"], 30)
        self.assertEqual(source_policy["maximum_request_duration_ms"], 2000)
        self.assertEqual(source_policy["maximum_measurement_duration_ms"], 20000)
        self.assertEqual(source_policy["maximum_evidence_lifetime_seconds"], 300)
        self.assertEqual(source_policy["maximum_retries"], 0)
        self.assertIn("A -> B -> C -> A -> B -> C", source_policy["measurement_sequence"])

    def test_live_transcript_hash_keys_endpoints_and_packets_match_candidate(self):
        evidence = self.evidence
        expected_hash = self.policy["measurement_evidence"]["sha256"]
        self.assertEqual(hashlib.sha256(self.evidence_bytes).hexdigest(), expected_hash)
        self.assertEqual(len(evidence["probes"]), 6)
        self.assertEqual(evidence["result"]["status"], "success")
        self.assertTrue(evidence["result"]["causal_consistent"])
        self.assertTrue(evidence["result"]["operator_agreement_consistent"])
        self.assertFalse(evidence["production_authorized"])
        self.assertFalse(evidence["production_tls_lease_issued"])

        source_by_group = {item["operator_group"]: item for item in self.policy["candidate_sources"]}
        self.assertEqual(set(evidence["sources"]), set(source_by_group))
        servers = []
        for group, item in source_by_group.items():
            observed = evidence["sources"][group]
            self.assertEqual(observed["selected_ipv4"], item["candidate_endpoint"]["ipv4"])
            self.assertIn(item["candidate_endpoint"]["ipv4"], observed["ipv4_answers"])
            self.assertEqual(observed["host"], item["candidate_endpoint"]["hostname"])
            self.assertEqual(item["candidate_endpoint"]["port"], 5319)
            self.assertEqual(observed["public_key_sha256"], item["public_key_sha256"])
            self.assertEqual(observed["roughtime_key_id"], item["roughtime_key_identity"])
            self.assertEqual(observed["sha256"], item["provenance"]["page_sha256"])
            key = base64.b64decode(item["public_key_base64"], validate=True)
            servers.append(rt.MeasurementServer(
                name=group,
                operator_identity=group,
                server_ip=observed["selected_ipv4"],
                port=item["candidate_endpoint"]["port"],
                server_public_key=key,
            ))
        servers_by_group = {server.operator_identity: index for index, server in enumerate(servers)}

        probes = []
        for entry in evidence["probes"]:
            request = base64.b64decode(entry["request_packet_base64"], validate=True)
            response = base64.b64decode(entry["response_packet_base64"], validate=True)
            self.assertEqual(hashlib.sha256(request).hexdigest(), entry["request_sha256"])
            self.assertEqual(hashlib.sha256(response).hexdigest(), entry["response_sha256"])
            server_index = servers_by_group[entry["operator_identity"]]
            self.assertEqual(server_index, entry["server_index"])
            probes.append(rt.MeasurementProbe(
                sequence_index=entry["sequence_index"],
                server_index=server_index,
                server_name=entry["server_name"],
                operator_identity=entry["operator_identity"],
                server_public_key_hex=entry["server_public_key_hex"],
                nonce_hex=entry["nonce_hex"],
                random_input_hex=entry["random_input_hex"],
                request_packet=request,
                response_packet=response,
                sent_monotonic_ns=entry["sent_monotonic_ns"],
                received_monotonic_ns=entry["received_monotonic_ns"],
                evidence=rt.TimeEvidence(**entry["evidence"]),
            ))
        self.assertEqual(
            rt.validate_measurement_transcript(servers, probes, max_uncertainty_seconds=30),
            ("success", True),
        )


if __name__ == "__main__":
    unittest.main()
