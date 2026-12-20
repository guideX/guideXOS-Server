"""Verify public Roughtime packets observed at the guest NIC in a QEMU pcap."""
import argparse
import hashlib
import ipaddress
import struct
from pathlib import Path

import roughtime_v1 as rt
from navhttps30_verify_live import KEYS, NAMES


def verify(path):
    data = path.read_bytes()
    magic = data[:4]
    formats = {b'\xd4\xc3\xb2\xa1': ('<', 1000), b'\xa1\xb2\xc3\xd4': ('>', 1000),
               b'\x4d\x3c\xb2\xa1': ('<', 1), b'\xa1\xb2\x3c\x4d': ('>', 1)}
    if magic not in formats:
        raise ValueError('Unsupported pcap format')
    endian, scale = formats[magic]
    if struct.unpack_from(endian + 'I', data, 20)[0] != 1:
        raise ValueError('Expected Ethernet capture')
    offset, pending, results = 24, {}, []
    key_ids = [hashlib.sha512(b'\xff' + key).digest()[:32] for key in KEYS]
    while offset + 16 <= len(data):
        seconds, fraction, length, _ = struct.unpack_from(endian + 'IIII', data, offset)
        offset += 16
        frame = data[offset:offset + length]
        offset += length
        if len(frame) != length:
            raise ValueError('Truncated frame')
        if len(frame) < 42 or frame[12:14] != b'\x08\x00':
            continue
        ip = frame[14:]
        header = (ip[0] & 15) * 4
        if ip[9] != 17 or header < 20 or len(ip) < header + 8 or struct.unpack_from('!H', ip, 6)[0] & 0x3fff:
            continue
        src, dst = str(ipaddress.ip_address(ip[12:16])), str(ipaddress.ip_address(ip[16:20]))
        sport, dport, udp_length, checksum = struct.unpack_from('!HHHH', ip, header)
        if sport != 5319 and dport != 5319:
            continue
        udp = ip[header:header + udp_length]
        if len(udp) != udp_length or udp_length < 8:
            raise ValueError('Truncated UDP packet')
        if checksum:
            payload = ip[12:20] + b'\0\x11' + struct.pack('!H', udp_length) + udp
            if len(payload) % 2:
                payload += b'\0'
            total = sum(struct.unpack('!' + 'H' * (len(payload) // 2), payload))
            while total >> 16:
                total = (total & 65535) + (total >> 16)
            if total != 65535:
                raise ValueError('Invalid UDP checksum')
        packet = udp[8:]
        now = seconds * 1_000_000_000 + fraction * scale
        if dport == 5319:
            try:
                fields = rt._parse_message(rt._unwrap_packet(packet, max_packet_bytes=rt.MAX_REQUEST_PACKET_BYTES))
                operator = key_ids.index(fields.get('SRV'))
                nonce = fields['NONC']
            except (ValueError, KeyError):
                continue
            pending[(dst, dport, src, sport)] = (operator, nonce, packet, now)
        else:
            request = pending.pop((src, sport, dst, dport), None)
            if request is None:
                continue
            operator, nonce, raw, sent = request
            try:
                item = rt.verify_response(packet, raw, nonce, KEYS[operator], source=NAMES[operator] + ':5319',
                    sent_monotonic_ns=0, received_monotonic_ns=now - sent, max_radius_seconds=30)
            except rt.RoughtimeError as exc:
                outer = rt._parse_message(rt._unwrap_packet(packet, max_packet_bytes=1024))
                signed = rt._parse_message(outer['SREP']) if 'SREP' in outer else {}
                results.append(dict(source=NAMES[operator], address=src, capture_delay_ns=now - sent,
                                    rejected=str(exc), signed_tags=sorted(signed),
                                    guest_acceptance='not established by capture'))
                continue
            results.append(dict(source=NAMES[operator], address=src, capture_delay_ns=now - sent,
                signature_verified=item.signature_verified, nonce_matched=item.nonce_matched,
                merkle_proof_verified=item.merkle_proof_verified, earliest=item.server_earliest_unix_seconds,
                latest=item.server_latest_unix_seconds, guest_acceptance='not established by capture'))
    return results


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    args = parser.parse_args()
    print(verify(args.capture))
