"""Bounded loopback-only signed fixture for NAVHTTPS30 guest cases."""
import argparse
import base64
import hashlib
import json
import selectors
import socket
import time

from test_roughtime_v1 import DELEGATED_KEY, make_response, parse_request_nonce
from test_roughtime_portable import THIRD_ROOT_KEY
from test_roughtime_v1 import ROOT_KEY, OTHER_KEY
import roughtime_v1 as rt

KEYS = (ROOT_KEY, OTHER_KEY, THIRD_ROOT_KEY)
CASES = ('wrong-nonce', 'bad-signature', 'unknown-key', 'missing', 'wrong-order',
         'replay', 'causal', 'uncertainty', 'expired-delegation', 'invalid-delegation')


def key_id(key):
    return hashlib.sha512(b'\xff' + key.public_key().public_bytes_raw()).digest()[:32]


def reply(case, source, index, request, cache, midpoint):
    nonce = parse_request_nonce(request)
    options = dict(root_key=KEYS[source], delegated_key=DELEGATED_KEY,
                   midpoint=midpoint, radius=2)
    if case == 'wrong-nonce':
        options['response_nonce'] = bytes([nonce[0] ^ 1]) + nonce[1:]
    elif case == 'bad-signature':
        options['response_signature_corrupt'] = True
    elif case == 'unknown-key':
        options['root_key'] = KEYS[(source + 1) % 3]
    elif case == 'missing':
        return None
    elif case == 'wrong-order':
        options['root_key'] = KEYS[(source + 1) % 3]
    elif case == 'replay' and index == 3:
        return cache[source]
    elif case == 'causal' and index == 1:
        options['midpoint'] = midpoint - 100
    elif case == 'uncertainty':
        options['radius'] = 60
    elif case == 'expired-delegation':
        options.update(mint=midpoint - 1000, maxt=midpoint - 10)
    elif case == 'invalid-delegation':
        options['cert_signature_corrupt'] = True
    response = make_response(request, nonce, **options)
    cache[source] = response
    return response


def main():
    global CASES
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--seconds', type=int, default=180)
    parser.add_argument('--insufficient-agreement', action='store_true')
    args = parser.parse_args()
    if not 10 <= args.seconds <= 300:
        parser.error('seconds must be between 10 and 300')
    if args.insufficient_agreement and 'insufficient-agreement' not in CASES:
        CASES += ('insufficient-agreement',)
    selector = selectors.DefaultSelector()
    sockets = []
    cases = [('positive', 5319)] + [(name, 5400 + i * 3) for i, name in enumerate(CASES)]
    counts = {name: 0 for name, _ in cases}
    caches = {name: {} for name, _ in cases}
    try:
        for name, base in cases:
            for source in range(3):
                sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                sockets.append(sock)
                sock.bind(('127.0.0.1', base + source))
                selector.register(sock, selectors.EVENT_READ, (name, source))
        print(json.dumps({'event': 'ready', 'test_operators': [
            {'identity': 401 + i, 'key_id': key_id(key).hex()} for i, key in enumerate(KEYS)]}), flush=True)
        deadline = time.monotonic() + args.seconds
        while time.monotonic() < deadline:
            for event, _ in selector.select(timeout=min(0.5, max(0, deadline - time.monotonic()))):
                case, source = event.data
                request, peer = event.fileobj.recvfrom(1472)
                fields = rt._parse_message(rt._unwrap_packet(request, max_packet_bytes=rt.MAX_REQUEST_PACKET_BYTES))
                if (fields.get('SRV') != key_id(KEYS[source]) or fields.get('VER') != b'\x01\0\0\0'
                        or fields.get('TYPE') != b'\0\0\0\0'):
                    raise ValueError('unexpected request metadata')
                index = counts[case]
                counts[case] += 1
                response = reply(case, source, index, request, caches[case], int(time.time()))
                if response is not None:
                    event.fileobj.sendto(response, peer)
                print(json.dumps({'event': 'exchange', 'case': case, 'index': index,
                    'operator': 401 + source, 'nonce': parse_request_nonce(request).hex(),
                    'request': base64.b64encode(request).decode(),
                    'response': base64.b64encode(response).decode() if response else None,
                    'request_sha512': hashlib.sha512(request).hexdigest(),
                    'response_sha512': hashlib.sha512(response).hexdigest() if response else None}), flush=True)
            if counts['positive'] >= 10 and all(counts[name] >= (4 if name == 'replay' else 2 if name == 'causal' else 1)
                                               for name in CASES):
                print(json.dumps({'event': 'complete', 'counts': counts}), flush=True)
                return 0
        print(json.dumps({'event': 'timeout', 'counts': counts}), flush=True)
        return 2
    finally:
        selector.close()
        for sock in sockets:
            sock.close()


if __name__ == '__main__':
    raise SystemExit(main())
