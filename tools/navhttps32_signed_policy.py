"""Offline signed time policy contract. No production trust anchors are provisioned.

The caller must supply independently provisioned owner keys, a protected version
floor and revocation state, and an independently authenticated time interval.
This module never issues time, TLS or CRL authorization.
"""
import hashlib
import json
from dataclasses import dataclass

from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey

CONTEXT = b'guideXOS time policy v1\x00'
FIELDS = {'schema', 'profile', 'version', 'not_before', 'expires', 'revoked',
          'revoked_keys', 'quorum', 'maximum_age_seconds', 'maximum_uncertainty_seconds',
          'maximum_delay_ms', 'maximum_chain_seconds', 'operators'}


def canonical(policy):
    return json.dumps(policy, sort_keys=True, separators=(',', ':'),
                      ensure_ascii=True, allow_nan=False).encode('ascii')


def _unique(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError('duplicate field')
        result[key] = value
    return result


def _integer(value, low, high):
    if type(value) is not int or not low <= value <= high:
        raise ValueError('integer outside policy bounds')


def _hex(value):
    if not isinstance(value, str) or len(value) != 64 or any(c not in '0123456789abcdef' for c in value):
        raise ValueError('invalid key')
    return bytes.fromhex(value)


@dataclass(frozen=True)
class ReviewContext:
    # Supplied by a trusted caller. Never read these values from the envelope.
    profile: str
    owner_keys: tuple  # (raw 32-byte Ed25519 public keys)
    minimum_version: int
    revoked_owner_keys: tuple  # raw public keys
    revoked_source_keys: tuple  # lowercase hex public keys
    earliest: int
    latest: int


def verify(payload, signature, owner_key, context):
    """Return verified policy data for offline review, or raise ValueError.

    A successful result is not a production time lease. The trusted caller must
    enforce the version floor durably and independently establish operator review.
    """
    if not isinstance(payload, bytes) or len(payload) > 16384 or len(signature) != 64:
        raise ValueError('invalid envelope')
    if context.profile not in ('production', 'fixture') or owner_key not in context.owner_keys \
            or owner_key in context.revoked_owner_keys or len(owner_key) != 32:
        raise ValueError('unauthorized owner')
    try:
        Ed25519PublicKey.from_public_bytes(owner_key).verify(signature, CONTEXT + payload)
    except (InvalidSignature, ValueError) as exc:
        raise ValueError('invalid signature') from exc
    try:
        policy = json.loads(payload.decode('ascii'), object_pairs_hook=_unique)
        if not isinstance(policy, dict) or set(policy) != FIELDS or canonical(policy) != payload:
            raise ValueError('noncanonical policy')
        if policy['schema'] != 'gxos-time-policy-v1' or policy['profile'] != context.profile:
            raise ValueError('schema or profile mismatch')
        _integer(context.minimum_version, 1, 2**63 - 1)
        _integer(policy['version'], context.minimum_version, 2**63 - 1)
        for field in ('not_before', 'expires'):
            _integer(policy[field], 0, 253402300799)
        _integer(context.earliest, 0, 253402300799)
        _integer(context.latest, context.earliest, 253402300799)
        if not policy['not_before'] <= context.earliest <= context.latest < policy['expires']:
            raise ValueError('policy outside validity interval')
        if policy['revoked'] is not False:
            raise ValueError('policy revoked')
        for field, low, high in [('quorum', 2, 2), ('maximum_age_seconds', 1, 300),
                ('maximum_uncertainty_seconds', 1, 30), ('maximum_delay_ms', 1, 2000),
                ('maximum_chain_seconds', 1, 20)]:
            _integer(policy[field], low, high)
        revoked = policy['revoked_keys']
        if not isinstance(revoked, list) or len(revoked) > 128 or revoked != sorted(set(revoked)):
            raise ValueError('invalid revocation list')
        for key in revoked:
            _hex(key)
        operators = policy['operators']
        if not isinstance(operators, list) or len(operators) != 3:
            raise ValueError('three operators required')
        identities, keys, endpoints = set(), set(), set()
        for op in operators:
            if not isinstance(op, dict) or set(op) != {'id', 'key', 'host', 'port'}:
                raise ValueError('invalid operator')
            identity, key, host = op['id'], op['key'], op['host']
            if not isinstance(identity, str) or not 1 <= len(identity) <= 64 or any(
                    c not in 'abcdefghijklmnopqrstuvwxyz0123456789-' for c in identity):
                raise ValueError('invalid operator identity')
            raw = _hex(key)
            if raw == bytes(32) or key in revoked or key in context.revoked_source_keys:
                raise ValueError('revoked or invalid source key')
            if not isinstance(host, str) or not 1 <= len(host) <= 253 or any(
                    c not in 'abcdefghijklmnopqrstuvwxyz0123456789.-' for c in host) or any(
                    not label or len(label) > 63 or label.startswith('-') or label.endswith('-')
                    for label in host.split('.')):
                raise ValueError('invalid host')
            _integer(op['port'], 1, 65535)
            endpoint = (host, op['port'])
            if identity in identities or key in keys or endpoint in endpoints:
                raise ValueError('duplicate operator, key or endpoint')
            identities.add(identity)
            keys.add(key)
            endpoints.add(endpoint)
        if [op['id'] for op in operators] != sorted(identities):
            raise ValueError('operators must be sorted by identity')
    except (TypeError, KeyError, UnicodeError, RecursionError) as exc:
        raise ValueError('invalid policy') from exc
    return policy


def digest(payload):
    return hashlib.sha256(payload).hexdigest()


def verify_production(payload, signature, owner_key):
    """Production is closed until an owner provisions the release trust boundary.

    No caller-supplied fixture context can reach this entry point. Provisioning
    also requires protected rollback/revocation state and authenticated time.
    """
    raise ValueError('production owner trust and protected state not provisioned')


def evaluate_fixture(payload, signature, owner_key, context, servers, probes, now_ns, resolved_hosts):
    """Apply verified fixture limits to a complete independently rechecked chain.

    resolved_hosts is the trusted test resolver's host-to-IPv4 mapping. This
    entry point cannot authorize production, even with a production profile.
    """
    import navhttps31_time_authorization as reference
    import roughtime_v1 as rt

    if context.profile != 'fixture':
        raise ValueError('fixture profile required')
    doc = verify(payload, signature, owner_key, context)
    if len(servers) != 3:
        raise ValueError('source count')
    by_id = {s.operator_identity: s for s in servers}
    if len(by_id) != 3:
        raise ValueError('duplicate source')
    for op in doc['operators']:
        source = by_id.get(op['id'])
        if source is None or source.server_public_key.hex() != op['key'] or \
                source.port != op['port'] or source.server_ip != resolved_hosts.get(op['host']):
            raise ValueError('source binding mismatch')
    result = reference.assess(servers, probes, now_ns)
    if not result['candidate_eligible']:
        raise ValueError('chain rejected: ' + result['reason'])
    if probes[-1].received_monotonic_ns - probes[0].sent_monotonic_ns > doc['maximum_chain_seconds'] * 10**9:
        raise ValueError('chain duration')
    for p in probes:
        age = now_ns - p.received_monotonic_ns
        source = servers[p.server_index]
        evidence = rt.verify_response(p.response_packet, p.request_packet, bytes.fromhex(p.nonce_hex),
            source.server_public_key, source=rt._source_text((source.server_ip, source.port)),
            sent_monotonic_ns=p.sent_monotonic_ns, received_monotonic_ns=p.received_monotonic_ns)
        if not 0 <= age <= doc['maximum_age_seconds'] * 10**9 or \
                evidence.measured_transport_delay_ns > doc['maximum_delay_ms'] * 10**6 or \
                evidence.estimated_uncertainty_seconds > doc['maximum_uncertainty_seconds']:
            raise ValueError('response limits')
    return result  # All production authorization flags remain false.
