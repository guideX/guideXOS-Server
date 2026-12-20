"""Offline validation of the recorded two-operator diagnostic transcript."""

import base64
from dataclasses import asdict
import hashlib
import json
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import roughtime_v1 as rt


class Navhttps30HostReportTests(unittest.TestCase):
    def test_recorded_chain_and_replay(self):
        report = json.loads((ROOT / "docs/evidence/navhttps30-host-operators.json").read_text())
        policy = json.loads((ROOT / "assets/time/roughtime-source-policy-candidate-navhttps29-v1.json").read_text())
        keys = {
            address["address"].rsplit(":", 1)[0]: base64.b64decode(server["publicKey"], validate=True)
            for server in policy["rfc10049_server_list"]["servers"]
            for address in server["addresses"] if address["protocol"] == "udp"
        }
        self.assertFalse(report["production_authorized"])
        self.assertEqual(report["required_operators"], 3)
        chain = report["chain"]
        self.assertEqual(len(chain), 4)
        self.assertEqual({row["host"] for row in chain[:2]}, set(keys))
        self.assertEqual([row["host"] for row in chain[:2]], [row["host"] for row in chain[2:]])
        previous = None
        previous_received = 0
        nonces = set()
        evidence = []
        for index, row in enumerate(chain):
            self.assertEqual(row["status"], "verified")
            nonce = bytes.fromhex(row["nonce"])
            self.assertNotIn(nonce, nonces)
            nonces.add(nonce)
            if index:
                random_input = bytes.fromhex(row["random_input"])
                self.assertEqual(len(random_input), 32)
                self.assertEqual(nonce, hashlib.sha512(previous + random_input).digest()[:32])
            else:
                self.assertIsNone(row["random_input"])
            request = base64.b64decode(row["request"], validate=True)
            response = base64.b64decode(row["response"], validate=True)
            key = keys[row["host"]]
            self.assertEqual(request, rt.build_request_with_nonce(key, nonce))
            self.assertGreaterEqual(row["sent_ns"], previous_received)
            verified = rt.verify_response(response, request, nonce, key, source=row["host"],
                sent_monotonic_ns=row["sent_ns"], received_monotonic_ns=row["received_ns"])
            self.assertEqual(asdict(verified), row["evidence"])
            self.assertLessEqual(verified.estimated_uncertainty_seconds, 30)
            evidence.append(verified)
            previous = response
            previous_received = row["received_ns"]
        self.assertTrue(rt.intervals_are_causally_consistent(evidence))
        self.assertLessEqual(chain[-1]["received_ns"] - chain[0]["sent_ns"], 20_000_000_000)
        first, repeated = chain[0], chain[2]
        with self.assertRaises(rt.RoughtimeError):
            rt.verify_response(base64.b64decode(first["response"]), base64.b64decode(repeated["request"]),
                bytes.fromhex(repeated["nonce"]), keys[repeated["host"]], source=repeated["host"],
                sent_monotonic_ns=repeated["sent_ns"], received_monotonic_ns=repeated["received_ns"])


if __name__ == "__main__":
    unittest.main()
