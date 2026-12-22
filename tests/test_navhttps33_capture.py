import base64
import hashlib
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from navhttps33_verify_capture import verify


class CaptureTests(unittest.TestCase):
    def test_matching_and_missing_datagram(self):
        payload = b'controlled request'
        ip = bytearray(20)
        ip[0], ip[9] = 0x45, 17
        udp = struct.pack('!HHHH', 1234, 5319, len(payload) + 8, 0) + payload
        frame = bytes(12) + b'\x08\x00' + bytes(ip) + udp
        pcap = (b'\xd4\xc3\xb2\xa1' + struct.pack('<HHIIII', 2, 4, 0, 0, 65535, 1) +
                struct.pack('<IIII', 1, 0, len(frame), len(frame)) + frame)
        entry = dict(event='exchange', request=base64.b64encode(payload).decode(),
                     request_sha512=hashlib.sha512(payload).hexdigest(), response=None)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            capture, fixture = root / 'capture.pcap', root / 'fixture.jsonl'
            capture.write_bytes(pcap)
            fixture.write_text(json.dumps(entry) + '\n', encoding='utf-8')
            self.assertEqual(verify(capture, [fixture])['matched_datagrams'], 1)
            capture.write_bytes(pcap[:-1])
            with self.assertRaises(ValueError):
                verify(capture, [fixture])
            capture.write_bytes(pcap[:24])
            with self.assertRaises(ValueError):
                verify(capture, [fixture])


if __name__ == '__main__':
    unittest.main()
