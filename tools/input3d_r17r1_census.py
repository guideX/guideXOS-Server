"""Compare serial census passes with QMP observations from one QAC run."""
import json
import re
import sys
from pathlib import Path


def analyze(run):
    serial = (run / "serial.log").read_text(errors="replace")
    passes = {}
    current = None
    complete = set()
    damaged = []
    for line in serial.splitlines():
        if m := re.search(r"\[VTD-R17R1\] BEGIN pass=([0-9A-Fa-f]+)", line):
            current = m[1]
            passes[current] = {}
        elif m := re.search(r"\[VTD-R17R1\] END pass=([0-9A-Fa-f]+)", line):
            if current == m[1]:
                complete.add(current)
            current = None
        elif current and "[VTD-R17R1] bdf=" in line:
            fields = dict(re.findall(r"(\w+)=([^ ]+)", line.split("] ", 1)[1].strip()))
            bdf = fields.pop("bdf")
            required = {"id", "classrev", "header", "command", "bme", "rid",
                        "path", "drhd", "aliases", "owner", "activity", "quiescence"}
            if not required.issubset(fields) or not re.fullmatch(
                    r"(?:[0-9A-F]{2}:[0-9A-F]{2}\.[0-9A-F]{2}/)*[0-9A-F]{2}:[0-9A-F]{2}\.[0-9A-F]{2}|UNKNOWN",
                    fields.get("path", "")):
                damaged.append({"pass": current, "bdf": bdf, "raw": line})
            if bdf in passes[current]:
                raise ValueError("Duplicate guest BDF " + bdf)
            passes[current][bdf] = fields
    qmp = []
    pending = None
    for line in (run / "qmp.log").read_text(errors="replace").splitlines():
        if " SEND " in line:
            pending = line.split(" SEND ", 1)[1]
        elif pending == "query-pci" and '{"return": [' in line:
            stamp, payload = line.split(" ", 1)
            response = json.loads(payload)
            devices = {}
            def visit(bus):
                for d in bus.get("devices", []):
                    key = f"0000:{d['bus']:02X}:{d['slot']:02X}.{d['function']:02X}"
                    devices[key] = (d["id"]["device"] << 16) | d["id"]["vendor"]
                    if "pci_bridge" in d:
                        visit(d["pci_bridge"].get("bus", {}))
            for bus in response["return"]:
                visit(bus)
            qmp.append({"hostTimestamp": stamp, "devices": devices})
            pending = None
    keys = set().union(*(set(p) for p in passes.values()))
    changes = {k: [p.get(k) for p in passes.values()] for k in sorted(keys)
               if len({json.dumps(p.get(k), sort_keys=True) for p in passes.values()}) > 1}
    mismatches = []
    for idx, sample in enumerate(qmp):
        for marker, records in passes.items():
            guest = {k: int(v["id"], 16) for k, v in records.items()}
            if guest != sample["devices"]:
                mismatches.append({"qmp": idx, "pass": marker})
    return {"run": str(run), "atomic": False, "completePasses": sorted(complete),
            "guestPasses": passes, "qmp": qmp, "changed": changes,
            "damagedRecords": damaged,
            "inventoryMismatches": mismatches,
            "ownership": "UNVERIFIED"}


if __name__ == "__main__":
    print(json.dumps(analyze(Path(sys.argv[1])), indent=2))
