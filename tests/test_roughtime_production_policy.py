"""Structural checks for the NAVHTTPS28 source-policy candidate only."""

from __future__ import annotations

import base64
import hashlib
import json
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
POLICY_PATH = ROOT / "assets/time/roughtime-source-policy-candidate-navhttps28-v1.json"
NAVHTTPS29_POLICY_PATH = ROOT / "assets/time/roughtime-source-policy-candidate-navhttps29-v1.json"


class ProductionPolicyCandidateTests(unittest.TestCase):
    def test_candidate_is_incomplete_and_cannot_approve_public_time(self):
        policy = json.loads(POLICY_PATH.read_text(encoding="utf-8"))
        self.assertEqual(policy["format"], "guidexos.roughtime-source-policy-candidate.v1")
        self.assertEqual(policy["status"], "incomplete")
        self.assertEqual(policy["approval_state"], "not-approved")
        self.assertFalse(policy["production_trust_enabled"])
        self.assertEqual(
            set(policy["source_state_definitions"]),
            {"discovered", "verified", "eligible", "approved"},
        )
        self.assertEqual(policy["source_policy"]["required_independent_operator_count"], 3)
        self.assertEqual(len(policy["source_assessments"]), 2)
        self.assertTrue(all(source["source_state"] == "eligible" for source in policy["source_assessments"]))
        self.assertTrue(all(source["verification_state"] == "verified" for source in policy["source_assessments"]))
        self.assertTrue(all(source["production_approved"] is False for source in policy["source_assessments"]))
        research = policy["research_only_candidates"]
        self.assertEqual({source["name"] for source in research}, {
            "Cloudflare Roughtime", "roughtime.se", "roughtime.int08h.com",
        })
        self.assertTrue(all(source["source_state"] == "discovered" for source in research))
        self.assertTrue(all(source["production_approved"] is False for source in research))

    def test_rfc_server_entries_are_v1_ed25519_and_distinct_by_key_and_operator(self):
        policy = json.loads(POLICY_PATH.read_text(encoding="utf-8"))
        servers = policy["rfc10049_server_list"]["servers"]
        assessments = policy["source_assessments"]
        self.assertEqual(len(servers), 2)
        self.assertEqual({server["version"] for server in servers}, {1})
        self.assertEqual({server["publicKeyType"] for server in servers}, {"ed25519"})
        self.assertEqual(len({item["operator_identity"] for item in assessments}), 2)
        self.assertEqual(len({item["operator_group"] for item in assessments}), 2)

        public_keys = []
        keys_by_name = {}
        identities_by_name = {}
        for server in servers:
            key = base64.b64decode(server["publicKey"], validate=True)
            self.assertEqual(len(key), 32)
            public_keys.append(key)
            keys_by_name[server["name"]] = hashlib.sha256(key).hexdigest()
            identities_by_name[server["name"]] = hashlib.sha512(b"\xff" + key).digest()[:32].hex()
            addresses = server["addresses"]
            self.assertTrue(addresses)
            for address in addresses:
                self.assertIn(address["protocol"], {"udp", "tcp"})
                self.assertTrue(address["address"].endswith(":5319"))
        self.assertEqual(len(set(public_keys)), 2)
        self.assertEqual(len({hashlib.sha512(b"\xff" + key).digest()[:32] for key in public_keys}), 2)
        for assessment in assessments:
            name = assessment["name"]
            self.assertEqual(assessment["public_key_sha256"], keys_by_name[name])
            self.assertEqual(assessment["roughtime_key_identity"], identities_by_name[name])

    def test_navhttps29_candidate_requires_six_chained_responses_but_is_unapproved(self):
        policy = json.loads(NAVHTTPS29_POLICY_PATH.read_text(encoding="utf-8"))
        self.assertEqual(policy["candidate_id"], "NAVHTTPS29-RT-POLICY-1")
        self.assertEqual(policy["status"], "incomplete")
        self.assertEqual(policy["approval_state"], "not-approved")
        self.assertFalse(policy["production_trust_enabled"])
        source_policy = policy["source_policy"]
        self.assertEqual(source_policy["required_independent_operator_count"], 3)
        self.assertEqual(source_policy["minimum_validated_response_count"], 6)
        self.assertEqual(source_policy["maximum_uncertainty_seconds"], 30)
        self.assertEqual(source_policy["maximum_request_duration_ms"], 2000)
        self.assertEqual(source_policy["maximum_measurement_duration_ms"], 20000)
        self.assertEqual(source_policy["maximum_retries"], 0)
        self.assertEqual(len(policy["source_assessments"]), 2)
        self.assertTrue(all(item["source_state"] == "eligible" for item in policy["source_assessments"]))
        self.assertTrue(all(item["verification_state"] == "verified" for item in policy["source_assessments"]))
        self.assertTrue(all(item["production_approved"] is False for item in policy["source_assessments"]))
        for item in policy["source_assessments"]:
            self.assertRegex(item["provenance_page_sha256"], r"\A[0-9a-f]{64}\Z")
            self.assertEqual(item["provenance_retrieved_utc_date"], "2026-12-18")
        self.assertEqual(len(policy["rfc10049_server_list"]["servers"]), 2)
        self.assertEqual(policy["required_additional_source"]["source_state"], "discovered")
        self.assertTrue(all(item["production_approved"] is False for item in policy["research_only_candidates"]))
        cloudflare = next(item for item in policy["research_only_candidates"] if item["name"] == "Cloudflare Roughtime")
        self.assertIn("timed out", cloudflare["reason"])
        aiden = next(item for item in policy["research_only_candidates"] if item["name"] == "Aiden time services")
        self.assertIn("key is not published", aiden["reason"])


if __name__ == "__main__":
    unittest.main()
