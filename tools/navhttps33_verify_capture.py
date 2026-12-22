"""Compare controlled Roughtime fixture datagrams with the guest NIC capture."""
import argparse
import base64
from collections import Counter
import hashlib
import json
from pathlib import Path
import struct


def verify(capture, fixtures):
    data = capture.read_bytes()
    formats = {b'\xd4\xc3\xb2\xa1': '<', b'\xa1\xb2\xc3\xd4': '>',
               b'\x4d\x3c\xb2\xa1': '<', b'\xa1\xb2\x3c\x4d': '>'}
    endian = formats.get(data[:4])
    if not endian or len(data) < 24 or struct.unpack_from(endian + 'I', data, 20)[0] != 1:
        raise ValueError('Expected an Ethernet pcap')
    observed = Counter()
    offset = 24
    while offset < len(data):
        if offset + 16 > len(data):
            raise ValueError('Truncated packet header')
        length = struct.unpack_from(endian + 'I', data, offset + 8)[0]
        offset += 16
        frame = data[offset:offset + length]
        offset += length
        if len(frame) != length:
            raise ValueError('Truncated packet')
        if len(frame) < 42 or frame[12:14] != b'\x08\x00':
            continue
        ip = frame[14:]
        header = (ip[0] & 15) * 4
        if ip[0] >> 4 != 4 or header < 20 or ip[9] != 17 or len(ip) < header + 8:
            continue
        if struct.unpack_from('!H', ip, 6)[0] & 0x3fff:
            continue
        _, _, udp_length, _ = struct.unpack_from('!HHHH', ip, header)
        if udp_length < 8 or len(ip) < header + udp_length:
            raise ValueError('Truncated UDP datagram')
        observed[hashlib.sha512(ip[header + 8:header + udp_length]).hexdigest()] += 1

    expected = Counter()
    exchanges = 0
    for fixture in fixtures:
        for line in fixture.read_text(encoding='utf-8').splitlines():
            entry = json.loads(line)
            if entry.get('event') != 'exchange':
                continue
            exchanges += 1
            for field in ('request', 'response'):
                if entry.get(field) is None:
                    continue
                digest = hashlib.sha512(base64.b64decode(entry[field], validate=True)).hexdigest()
                if digest != entry[field + '_sha512']:
                    raise ValueError(f'Fixture {field} hash mismatch')
                expected[digest] += 1
    missing = expected - observed
    if not exchanges or missing:
        raise ValueError(f'{sum(missing.values())} fixture datagrams missing from capture')
    return dict(exchanges=exchanges, matched_datagrams=sum(expected.values()), missing=0)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    parser.add_argument('fixtures', type=Path, nargs='+')
    args = parser.parse_args()
    print(json.dumps(verify(args.capture, args.fixtures), indent=2))
