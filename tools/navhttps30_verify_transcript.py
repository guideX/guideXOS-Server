"""Independently verify the guest's six-response chain against fixture packets."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tests'))
from roughtime_navhttps30_fixture import KEYS
import roughtime_v1 as rt


def verify(serial, fixture):
    entries = [dict(re.findall(r'(\w+)=([0-9A-Fa-f]+|none|[0-9A-Fa-f]+-[0-9A-Fa-f]+)', line))
               for line in serial.splitlines() if '[NAVHTTPS30-TRANSCRIPT]' in line]
    packets = [json.loads(line) for line in fixture.splitlines() if line.startswith('{')]
    positive = [p for p in packets if p.get('event') == 'exchange' and p['case'] == 'positive']
    if len(entries) != 6 or len(positive) != 10:
        raise ValueError('expected six guest entries and ten fixture exchanges including the initial round')
    chain = positive[4:]
    seen = set()
    for i, (entry, packet) in enumerate(zip(entries, chain)):
        request = base64.b64decode(packet['request'], validate=True)
        response = base64.b64decode(packet['response'], validate=True)
        nonce = bytes.fromhex(entry['nonce'])
        source = int(entry['source'], 16)
        if not 0 <= source < 3 or packet['operator'] != 401 + source:
            raise ValueError('operator identity mismatch')
        if int(entry['step'], 16) != i or nonce.hex() != packet['nonce'] or nonce in seen:
            raise ValueError('step or nonce mismatch')
        if i and nonce != hashlib.sha512(previous + bytes.fromhex(entry['random'])).digest()[:32]:
            raise ValueError('nonce chain mismatch')
        if not i and entry['random'] != 'none':
            raise ValueError('unexpected initial random input')
        if (hashlib.sha512(request).hexdigest() != entry['request_sha512'].lower() or
                hashlib.sha512(response).hexdigest() != entry['response_sha512'].lower()):
            raise ValueError('guest and fixture packet hashes differ')
        evidence = rt.verify_response(response, request, nonce, KEYS[source].public_key().public_bytes_raw(),
            source=f'127.0.0.1:{5319 + source}', sent_monotonic_ns=(i + 1) * 1_000_000_000,
            received_monotonic_ns=(i + 1) * 1_000_000_000 + 1)
        if not (evidence.signature_verified and evidence.nonce_matched and
                evidence.merkle_proof_verified and evidence.protocol_version == 1 and
                not evidence.production_policy_accepted):
            raise ValueError('fixture response failed verification')
        seen.add(nonce)
        previous = response
    order = [p['operator'] for p in chain]
    if len(set(order[:3])) != 3 or order[:3] != order[3:]:
        raise ValueError('operator order is not repeated three-source sequence')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('serial', type=Path)
    parser.add_argument('fixture', type=Path)
    args = parser.parse_args()
    verify(args.serial.read_text(errors='replace'), args.fixture.read_text(encoding='utf-8'))
    print('NAVHTTPS30_REFERENCE_CHAIN=PASS')
