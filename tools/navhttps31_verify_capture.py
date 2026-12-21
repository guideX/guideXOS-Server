"""Compare controlled fixture exchanges with the QEMU Ethernet capture."""
import argparse
import base64
from collections import Counter
import json
from pathlib import Path
import struct


def verify(capture, fixture):
    data = capture.read_bytes()
    formats = {b'\xd4\xc3\xb2\xa1': '<', b'\xa1\xb2\xc3\xd4': '>',
               b'\x4d\x3c\xb2\xa1': '<', b'\xa1\xb2\x3c\x4d': '>'}
    endian = formats.get(data[:4])
    if not endian or len(data) < 24 or struct.unpack_from(endian + 'I', data, 20)[0] != 1:
        raise ValueError('Expected Ethernet pcap')
    packets = Counter()
    offset = 24
    while offset < len(data):
        if offset + 16 > len(data):
            raise ValueError('Truncated pcap record')
        _, _, size, _ = struct.unpack_from(endian + 'IIII', data, offset)
        offset += 16
        frame = data[offset:offset + size]
        offset += size
        if len(frame) != size:
            raise ValueError('Truncated Ethernet frame')
        if len(frame) < 42 or frame[12:14] != b'\x08\x00':
            continue
        ip = frame[14:]
        header = (ip[0] & 15) * 4
        if ip[9] != 17 or header < 20 or len(ip) < header + 8 or struct.unpack_from('!H', ip, 6)[0] & 0x3fff:
            continue
        sport, dport, length, _ = struct.unpack_from('!HHHH', ip, header)
        if length < 8 or header + length > len(ip):
            raise ValueError('Truncated UDP packet')
        packets[(sport, dport, ip[header + 8:header + length])] += 1
    expected = Counter()
    for line in fixture.read_text(encoding='utf-8').splitlines():
        entry = json.loads(line)
        if entry.get('event') == 'exchange':
            for field in ('request', 'response'):
                if entry[field]:
                    expected[base64.b64decode(entry[field], validate=True)] += 1
    payloads = Counter()
    for (_, _, payload), count in packets.items():
        payloads[payload] += count
    missing = expected - payloads
    if missing:
        raise ValueError(f'{sum(missing.values())} fixture datagrams absent from capture')
    return dict(result='PASS', fixture_datagrams=sum(expected.values()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    parser.add_argument('fixture', type=Path)
    args = parser.parse_args()
    print(json.dumps(verify(args.capture, args.fixture)))
