"""Bounded public Roughtime diagnostics. Never authorizes production time."""

import argparse
import base64
from dataclasses import asdict
import hashlib
import json
from pathlib import Path
import secrets
import socket
import sys
import time
import urllib.request

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import roughtime_v1 as rt


SOURCES = (
    ("SIDN Labs", "rough.time.nl", 5319, "v2CievhgKsxzlWPwIkYFUXeA51Akhkv5uhJCj1/kbiY=", "https://nts.time.nl/"),
    ("Tanner Ryan", "time.txryan.com", 5319, "iBVjxg/1j7y1+kQUTBYdTabxCppesU/07D4PMDJk2WA=", "https://time.txryan.com/"),
)


def encode(data):
    return base64.b64encode(data).decode("ascii")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    report = {"scope": "host-only two-operator diagnostics", "production_authorized": False,
              "required_operators": 3, "sources": [], "individual": [], "chain": []}
    addresses = {}
    evidence = []
    try:
        for name, host, port, key64, url in SOURCES:
            item = {"operator": name, "host": host, "port": port, "key": key64, "url": url}
            report["sources"].append(item)
            try:
                request = urllib.request.Request(url, headers={"User-Agent": "guideXOS-NAVHTTPS30"})
                with urllib.request.urlopen(request, timeout=10) as response:
                    page = response.read(2_000_001)
                if len(page) > 2_000_000:
                    raise ValueError("source page exceeds capture limit")
                (args.output / (host + ".html")).write_bytes(page)
                item["page_sha256"] = hashlib.sha256(page).hexdigest()
                item["key_present_in_page"] = key64.encode() in page
                item["endpoint_present_in_page"] = (host + ":" + str(port)).encode() in page
                if not item["key_present_in_page"] or not item["endpoint_present_in_page"]:
                    raise ValueError("published key or endpoint missing from source page")
                ips = sorted({entry[4][0] for entry in socket.getaddrinfo(
                    host, port, socket.AF_INET, socket.SOCK_DGRAM)})
                item["ipv4"] = ips
                if not ips:
                    raise ValueError("no IPv4 address")
                addresses[host] = ips[0]
            except Exception as exc:
                item["error"] = str(exc)

        def exchange(source, nonce, random_input, target):
            name, host, port, key64, _ = source
            row = {"operator": name, "host": host, "nonce": nonce.hex(),
                   "random_input": None if random_input is None else random_input.hex()}
            target.append(row)
            try:
                if host not in addresses:
                    raise ValueError("source provenance or DNS unavailable")
                key = base64.b64decode(key64, validate=True)
                packet = rt.build_request_with_nonce(key, nonce)
                row["request"] = encode(packet)
                with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
                    sock.settimeout(2)
                    sock.connect((addresses[host], port))
                    row["ipv4"] = addresses[host]
                    sent = time.monotonic_ns()
                    sock.send(packet)
                    response = sock.recv(rt.MAX_PACKET_BYTES + 1)
                    received = time.monotonic_ns()
                row.update(response=encode(response), sent_ns=sent, received_ns=received)
                verified = rt.verify_response(response, packet, nonce, key, source=host,
                    sent_monotonic_ns=sent, received_monotonic_ns=received)
                row["evidence"] = asdict(verified)
                if verified.estimated_uncertainty_seconds > 30:
                    raise ValueError("uncertainty exceeds candidate limit")
                row["status"] = "verified"
                return response, verified
            except Exception as exc:
                row.update(status="rejected", reason=str(exc))
                return None, None

        for source in SOURCES:
            exchange(source, secrets.token_bytes(32), None, report["individual"])
        if all(row["status"] == "verified" for row in report["individual"]):
            order = list(SOURCES)
            secrets.SystemRandom().shuffle(order)
            previous = None
            start = time.monotonic_ns()
            for source in order * 2:
                random_input = secrets.token_bytes(32) if previous is not None else None
                nonce = (hashlib.sha512(previous + random_input).digest()[:32]
                         if previous is not None else secrets.token_bytes(32))
                response, verified = exchange(source, nonce, random_input, report["chain"])
                if verified is None or time.monotonic_ns() - start > 20_000_000_000:
                    break
                previous = response
                evidence.append(verified)
            report["causal_consistent"] = (len(evidence) == 4 and
                rt.intervals_are_causally_consistent(evidence))
        report["complete_two_operator_chain"] = (
            len(evidence) == 4 and report.get("causal_consistent", False))
        # Research only. A failed or successful probe never changes the roster.
        cloudflare = {"operator": "Cloudflare", "endpoint": "roughtime.cloudflare.com:2003",
            "provenance": "https://developers.cloudflare.com/time-services/roughtime/recipes/",
            "production_approved": False, "probes": []}
        report["research_only"] = [cloudflare]
        key = base64.b64decode("0GD7c3yP8xEc4Zl2zeuN2SlLvDVVocjsPSL8/Rl/7zg=")
        cloudflare["key_sha256"] = hashlib.sha256(key).hexdigest()
        try:
            ips = sorted({entry[4][0] for entry in socket.getaddrinfo(
                "roughtime.cloudflare.com", 2003, socket.AF_INET, socket.SOCK_DGRAM)})
            cloudflare["ipv4"] = ips
            for ip in ips[:2]:
                probe = {"ipv4": ip}
                cloudflare["probes"].append(probe)
                try:
                    probe["evidence"] = asdict(rt.query_server(ip, 2003, key, timeout_seconds=2))
                    probe["status"] = "verified"
                except Exception as exc:
                    probe.update(status="rejected", reason=str(exc))
        except OSError as exc:
            cloudflare["error"] = str(exc)
    finally:
        (args.output / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"individual": [r["status"] for r in report["individual"]],
                      "chain": [r["status"] for r in report["chain"]],
                      "causal_consistent": report.get("causal_consistent"),
                      "production_authorized": False}))
    return 0 if report.get("complete_two_operator_chain") else 1


if __name__ == "__main__":
    raise SystemExit(main())
