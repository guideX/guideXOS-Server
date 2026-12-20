"""Independently verify the two-operator guest diagnostic packets."""
import argparse
import base64
from pathlib import Path
import re

import roughtime_v1 as rt
import hashlib

KEYS = tuple(base64.b64decode(s) for s in (
    'v2CievhgKsxzlWPwIkYFUXeA51Akhkv5uhJCj1/kbiY=',
    'iBVjxg/1j7y1+kQUTBYdTabxCppesU/07D4PMDJk2WA='))
NAMES = ('rough.time.nl', 'time.txryan.com')


def verify(serial):
    lines = [line for line in serial.splitlines() if '[NAVHTTPS30-LIVE-PACKET]' in line]
    if len(lines) != 4 or '[NAVHTTPS30-LIVE] result=PASS production_authorized=0' not in serial:
        raise ValueError('Four accepted live packets are required')
    evidence, order, nonces, randoms = [], [], set(), set()
    previous = None
    previous_received = 0
    for step, line in enumerate(lines):
        fields = dict(re.findall(r'(\w+)=([0-9A-Fa-f]+)', line))
        source = int(fields['source'], 16)
        if int(fields['step'], 16) != step or source not in (0, 1):
            raise ValueError('Invalid step or source')
        nonce, random, request, response = (bytes.fromhex(fields[k]) for k in ('nonce', 'random', 'request', 'response'))
        sent, received = (int(fields[k], 16) for k in ('sent', 'received'))
        expected = random if previous is None else hashlib.sha512(previous + random).digest()[:32]
        if nonce != expected or nonce in nonces or random in randoms or sent < previous_received:
            raise ValueError('Nonce, random input or monotonic ordering failed')
        item = rt.verify_response(response, request, nonce, KEYS[source], source=NAMES[source] + ':5319',
            sent_monotonic_ns=sent, received_monotonic_ns=received, max_radius_seconds=30)
        if not (item.signature_verified and item.nonce_matched and item.merkle_proof_verified and
                item.protocol_version == 1 and not item.production_policy_accepted):
            raise ValueError('Live response failed verification')
        evidence.append(item)
        order.append(source)
        nonces.add(nonce)
        randoms.add(random)
        previous, previous_received = response, received
    if order[0] == order[1] or order[:2] != order[2:]:
        raise ValueError('Invalid two-operator order')
    if any(a.server_earliest_unix_seconds > b.server_latest_unix_seconds
           for i, a in enumerate(evidence) for b in evidence[i + 1:]):
        raise ValueError('Causal inconsistency')
    return [dict(source=x.source, key_id=x.server_key_id, earliest=x.server_earliest_unix_seconds,
                 latest=x.server_latest_unix_seconds, delay_ns=x.measured_transport_delay_ns)
            for x in evidence]


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('serial', type=Path)
    args = parser.parse_args()
    print(verify(args.serial.read_text(encoding='ascii', errors='replace')))
