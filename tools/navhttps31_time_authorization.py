"""Host reference for NAVHTTPS31 candidate assessment. Never grants production trust."""
import base64
from dataclasses import asdict
import hashlib
import itertools
import json
from pathlib import Path
import socket
import sys
import time
import urllib.request

import roughtime_v1 as rt

SOURCES = (
    ("SIDN Labs", "sidn-labs", "rough.time.nl", 5319,
     "v2CievhgKsxzlWPwIkYFUXeA51Akhkv5uhJCj1/kbiY=", "https://nts.time.nl/"),
    ("Tanner Ryan", "tanner-ryan", "time.txryan.com", 5319,
     "iBVjxg/1j7y1+kQUTBYdTabxCppesU/07D4PMDJk2WA=", "https://time.txryan.com/"),
    ("Aiden time services", "aiden-time-services", "roughtime.aiden.lgbt", 5319,
     "poRkUzXOW9E80le+7C4clWIE3doROUeW9PVNUU1f7aU=", "https://timeservices.aiden.lgbt/config.json"),
)


def assess(servers, probes, now_ns):
    """Revalidate raw packets and bound a candidate interval at the evaluation time.

    The supplied roster is suitable for research and isolated tests only.
    No result from this function confers production authorization.
    """
    def denied(reason):
        return {"candidate_eligible": False, "production_authorized": False,
                "tls_lease": False, "crl_authorized": False, "reason": reason}

    if len(servers) != 3:
        return denied("operator-count")
    if (any(not s.operator_identity or len(s.server_public_key) != 32 for s in servers)
            or len({s.operator_identity for s in servers}) != 3
            or len({s.server_public_key for s in servers}) != 3
            or len({(s.server_ip, s.port) for s in servers}) != 3):
        return denied("duplicate-or-invalid-source")
    status, causal = rt.validate_measurement_transcript(servers, probes)
    if status != "success" or not causal:
        return denied(status)
    if any(p.received_monotonic_ns - p.sent_monotonic_ns > 2_000_000_000 for p in probes):
        return denied("request-duration")
    if probes[-1].received_monotonic_ns - probes[0].sent_monotonic_ns > 20_000_000_000:
        return denied("measurement-duration")
    groups = {}
    for p in probes:
        age = now_ns - p.received_monotonic_ns
        if age < 0 or age > 300_000_000_000:
            return denied("stale-or-future")
        s = servers[p.server_index]
        try:
            e = rt.verify_response(p.response_packet, p.request_packet, bytes.fromhex(p.nonce_hex),
                s.server_public_key, source=rt._source_text((s.server_ip, s.port)),
                sent_monotonic_ns=p.sent_monotonic_ns, received_monotonic_ns=p.received_monotonic_ns)
        except (ValueError, rt.RoughtimeError):
            return denied("invalid-response")
        low = e.earliest_unix_seconds + age // 1_000_000_000
        high = e.latest_unix_seconds + (age + 999_999_999) // 1_000_000_000
        if high >= 253402300800 or low > high:
            return denied("interval-overflow")
        old = groups.get(s.operator_identity, (low, high))
        groups[s.operator_identity] = (min(old[0], low), max(old[1], high))
    if len(groups) != 3:
        return denied("operator-count")
    if any((hi - lo + 1) // 2 > 30 for lo, hi in groups.values()):
        return denied("uncertainty")
    intersections = [(max(a[0], b[0]), min(a[1], b[1]))
                     for a, b in itertools.combinations(groups.values(), 2)
                     if max(a[0], b[0]) <= min(a[1], b[1])]
    if not intersections:
        return denied("disagreement")
    low = max(x[0] for x in intersections)
    high = min(x[1] for x in intersections)
    if low > high:
        return denied("ambiguous-quorum")
    return {"candidate_eligible": True, "production_authorized": False, "tls_lease": False,
            "crl_authorized": False, "reason": "release-approval-unavailable",
            "earliest_unix_seconds": low, "latest_unix_seconds": high}


def main():
    root = Path(__file__).resolve().parents[1] / "out/navhttps31-time-authorization/live-r2"
    root.mkdir(parents=True, exist_ok=False)
    report = {"sources": [], "production_authorized": False}
    servers = []
    try:
        for name, identity, host, port, key64, url in SOURCES:
            key = base64.b64decode(key64, validate=True)
            request = urllib.request.Request(url, headers={"User-Agent": "guideXOS-NAVHTTPS31"})
            with urllib.request.urlopen(request, timeout=10) as response:
                page = response.read(2_000_001)
            if len(page) > 2_000_000 or key64.encode() not in page or host.encode() not in page:
                raise ValueError("first-party endpoint or key missing")
            (root / (identity + (".json" if identity == "aiden-time-services" else ".html"))).write_bytes(page)
            ips = sorted({a[4][0] for a in socket.getaddrinfo(host, port, socket.AF_INET, socket.SOCK_DGRAM)})
            if not ips:
                raise ValueError("no IPv4")
            report["sources"].append(dict(name=name, operator=identity, host=host, port=port,
                key=key64, key_sha256=hashlib.sha256(key).hexdigest(), provenance=url,
                page_sha256=hashlib.sha256(page).hexdigest(), ipv4=ips))
            servers.append(rt.MeasurementServer(name, identity, ips[0], port, key))
        result = rt.run_measurement(servers)
        report.update(status=result.status, reason=result.reason, causal=result.causal_consistent,
                      agreement=result.operator_agreement_status, elapsed_ns=result.elapsed_monotonic_ns)
        report["probes"] = []
        for probe in result.probes:
            row = asdict(probe)
            for field in ("request_packet", "response_packet"):
                row[field] = base64.b64encode(row[field]).decode()
            report["probes"].append(row)
        report["assessment"] = assess(servers, result.probes, time.monotonic_ns())
    except (OSError, ValueError) as exc:
        report["error"] = str(exc)
    finally:
        (root / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({k: v for k, v in report.items() if k not in ("sources", "probes")}))
    return 0 if report.get("assessment", {}).get("candidate_eligible") else 1


if __name__ == "__main__":
    raise SystemExit(main())
