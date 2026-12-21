"""Offline policy tests. Ephemeral keys exist only in this isolated test process."""
from dataclasses import replace
from pathlib import Path
import sys
import unittest

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import navhttps32_signed_policy as policy


def public(key):
    return key.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)


class SignedPolicyTests(unittest.TestCase):
    def setUp(self):
        self.owner = Ed25519PrivateKey.generate()
        self.key = public(self.owner)
        self.context = policy.ReviewContext('fixture', (self.key,), 4, (), (), 100, 101)
        self.doc = dict(schema='gxos-time-policy-v1', profile='fixture', version=4,
            not_before=90, expires=110, revoked=False, revoked_keys=[], quorum=2,
            maximum_age_seconds=300, maximum_uncertainty_seconds=30,
            maximum_delay_ms=2000, maximum_chain_seconds=20,
            operators=[dict(id=chr(97+i), key=public(Ed25519PrivateKey.generate()).hex(),
                host=f'{chr(97+i)}.example', port=5319) for i in range(3)])

    def signed(self, doc=None):
        payload = policy.canonical(self.doc if doc is None else doc)
        return payload, self.owner.sign(policy.CONTEXT + payload), self.key

    def test_valid_fixture(self):
        self.assertEqual(policy.verify(*self.signed(), self.context), self.doc)

    def test_tampering_and_unsigned(self):
        payload, sig, key = self.signed()
        for p, s in ((payload + b' ', sig), (payload, bytes(64)), (payload, b'')):
            with self.assertRaises(ValueError):
                policy.verify(p, s, key, self.context)

    def test_unauthorized_and_revoked_owner(self):
        for context in (replace(self.context, owner_keys=()),
                        replace(self.context, revoked_owner_keys=(self.key,))):
            with self.assertRaises(ValueError):
                policy.verify(*self.signed(), context)

    def test_rollback_expiry_and_future(self):
        for context in (replace(self.context, minimum_version=5),
                        replace(self.context, latest=110), replace(self.context, earliest=89),
                        replace(self.context, earliest=102)):
            with self.assertRaises(ValueError):
                policy.verify(*self.signed(), context)

    def test_duplicate_identity_key_endpoint(self):
        for field in ('id', 'key', 'host'):
            original = self.doc['operators'][2][field]
            self.doc['operators'][2][field] = self.doc['operators'][1][field]
            with self.assertRaises(ValueError):
                policy.verify(*self.signed(), self.context)
            self.doc['operators'][2][field] = original

    def test_key_substitution_requires_owner_signature(self):
        payload, sig, key = self.signed()
        self.doc['operators'][0]['key'] = public(Ed25519PrivateKey.generate()).hex()
        with self.assertRaises(ValueError):
            policy.verify(policy.canonical(self.doc), sig, key, self.context)

    def test_revocation(self):
        key = self.doc['operators'][0]['key']
        with self.assertRaises(ValueError):
            policy.verify(*self.signed(), replace(self.context, revoked_source_keys=(key,)))
        self.doc['revoked_keys'] = [key]
        with self.assertRaises(ValueError):
            policy.verify(*self.signed(), self.context)
        self.doc['revoked_keys'] = []
        self.doc['revoked'] = True
        with self.assertRaises(ValueError):
            policy.verify(*self.signed(), self.context)

    def test_profile_separation(self):
        with self.assertRaises(ValueError):
            policy.verify(*self.signed(), replace(self.context, profile='production'))
        self.doc['profile'] = 'production'
        with self.assertRaises(ValueError):
            policy.verify_production(*self.signed())

    def test_bounds_and_noncanonical(self):
        self.doc['maximum_age_seconds'] = 301
        with self.assertRaises(ValueError):
            policy.verify(*self.signed(), self.context)
        payload = b'{"x":1,"x":2}'
        with self.assertRaises(ValueError):
            policy.verify(payload, self.owner.sign(policy.CONTEXT + payload), self.key, self.context)


class SignedChainTests(unittest.TestCase):
    def setUp(self):
        import test_roughtime_measurement as fixtures
        self.fixture = fixtures.ChainedMeasurementTests()
        self.fixture.setUp()
        self.addCleanup(self.fixture.tearDown)
        self.servers = self.fixture.servers
        self.probes = self.fixture.run_measurement().probes
        self.now = self.probes[-1].received_monotonic_ns
        self.owner = Ed25519PrivateKey.generate()
        self.key = public(self.owner)
        self.context = policy.ReviewContext('fixture', (self.key,), 1, (), (), 100, 101)
        self.hosts = {f'operator-{i}.example': s.server_ip for i, s in enumerate(self.servers)}
        self.doc = dict(schema='gxos-time-policy-v1', profile='fixture', version=1,
            not_before=90, expires=110, revoked=False, revoked_keys=[], quorum=2,
            maximum_age_seconds=300, maximum_uncertainty_seconds=30,
            maximum_delay_ms=2000, maximum_chain_seconds=20,
            operators=[dict(id=s.operator_identity, key=s.server_public_key.hex(),
                host=f'operator-{i}.example', port=s.port) for i, s in enumerate(self.servers)])

    def evaluate(self, now=None):
        payload = policy.canonical(self.doc)
        return policy.evaluate_fixture(payload, self.owner.sign(policy.CONTEXT + payload), self.key,
            self.context, self.servers, self.probes, self.now if now is None else now, self.hosts)

    def test_signed_chain_never_authorizes_production(self):
        result = self.evaluate()
        self.assertTrue(result['candidate_eligible'])
        self.assertFalse(result['production_authorized'])

    def test_stale_chain_and_tighter_limits(self):
        with self.assertRaises(ValueError):
            self.evaluate(self.now + 301 * 10**9)
        self.doc['maximum_age_seconds'] = 1
        with self.assertRaises(ValueError):
            self.evaluate(self.now + 2 * 10**9)

    def test_endpoint_and_key_binding(self):
        self.hosts['operator-0.example'] = '192.0.2.1'
        with self.assertRaises(ValueError):
            self.evaluate()
        self.hosts['operator-0.example'] = self.servers[0].server_ip
        self.doc['operators'][0]['key'] = public(Ed25519PrivateKey.generate()).hex()
        with self.assertRaises(ValueError):
            self.evaluate()
