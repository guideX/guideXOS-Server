"""Offline checks for the NAVHTTPS30 loopback fixture and transcript verifier."""
import base64
import hashlib
import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from roughtime_navhttps30_fixture import CASES, KEYS, reply
from navhttps30_verify_transcript import verify
import roughtime_v1 as rt


class FixtureTests(unittest.TestCase):
    def request(self, source, nonce):
        return rt.build_request(KEYS[source].public_key().public_bytes_raw(), nonce_source=lambda _: nonce)[0]

    def check(self, response, request, nonce, source):
        return rt.verify_response(response, request, nonce, KEYS[source].public_key().public_bytes_raw(),
            source='127.0.0.1:5319', sent_monotonic_ns=1, received_monotonic_ns=2)

    def test_negative_responses_reject(self):
        nonce = b'N' * 32
        request = self.request(0, nonce)
        for case in ('wrong-nonce', 'bad-signature', 'unknown-key', 'wrong-order',
                     'expired-delegation', 'invalid-delegation'):
            with self.subTest(case=case):
                response = reply(case, 0, 0, request, {}, 1_800_000_000)
                with self.assertRaises(rt.RoughtimeError):
                    self.check(response, request, nonce, 0)
        self.assertIsNone(reply('missing', 0, 0, request, {}, 1_800_000_000))

    def test_replay_and_uncertainty(self):
        cache = {}
        first = self.request(0, b'A' * 32)
        reply('replay', 0, 0, first, cache, 1_800_000_000)
        second = self.request(0, b'B' * 32)
        response = reply('replay', 0, 3, second, cache, 1_800_000_000)
        with self.assertRaises(rt.RoughtimeError):
            self.check(response, second, b'B' * 32, 0)
        wide = reply('uncertainty', 0, 0, first, {}, 1_800_000_000)
        self.assertGreater(self.check(wide, first, b'A' * 32, 0).estimated_uncertainty_seconds, 30)

    def test_reference_chain_and_tampering(self):
        packets = [{'event': 'exchange', 'case': 'positive'} for _ in range(4)]
        lines = []
        previous = b''
        for step, source in enumerate((2, 0, 1, 2, 0, 1)):
            random = bytes([step + 1]) * 32
            nonce = random if step == 0 else hashlib.sha512(previous + random).digest()[:32]
            request = self.request(source, nonce)
            response = reply('positive', source, step, request, {}, 1_800_000_000)
            packets.append(dict(event='exchange', case='positive', operator=401 + source, nonce=nonce.hex(),
                request=base64.b64encode(request).decode(), response=base64.b64encode(response).decode()))
            lines.append(f'[NAVHTTPS30-TRANSCRIPT] step={step:02X} source={source:02X} nonce={nonce.hex()} '
                f'random={random.hex() if step else "none"} request_sha512={hashlib.sha512(request).hexdigest()} '
                f'response_sha512={hashlib.sha512(response).hexdigest()}')
            previous = response
        serial = '\n'.join(lines)
        fixture = '\n'.join(json.dumps(p) for p in packets)
        verify(serial, fixture)
        with self.assertRaises(ValueError):
            verify(serial.replace('random=02', 'random=03', 1), fixture)


if __name__ == '__main__':
    unittest.main()
