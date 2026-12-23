"""Verify one owned terminal guest, including hardware delivery and IST bounds."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def require(condition, message):
    if not condition:
        raise ValueError(message)


def verify(run, pe, elf, scenario):
    record = json.loads((run / "run.json").read_text())
    require(record["scenario"] == scenario, "scenario mismatch")
    require(record["kernel_sha256"] == digest(elf), "kernel identity mismatch")
    require(record["serial_sha256"] == digest(run / "serial.log"), "serial hash mismatch")
    require(record["qemu_trace_sha256"] == digest(run / "qemu-int.log"), "trace hash mismatch")
    require(record.get("reservation_released") and record.get("qemu_pid_exited") and
            record.get("quit_requested") and record.get("qac_exit_code") == 0 and
            not record.get("qac_degraded") and not record.get("cleanup_error"), "cleanup unverified")
    qac = (run / "qac.log").read_text(errors="replace")
    reservation = record["reservation"]
    for marker in (f"QAC exclusive reservation granted: id={reservation}",
                   f"QAC QEMU launched: reservation={reservation} pid={record['qemu_pid']}",
                   f"QAC reservation released: id={reservation}"):
        require(marker in qac, "missing QAC provenance: " + marker)
    symbols = {}
    listing = subprocess.check_output(["nm", "--defined-only", str(pe)], text=True)
    for address, name in re.findall(r"^([0-9a-fA-F]+) \S (\S+)$", listing, re.M):
        symbols[name] = int(address, 16)
    serial = (run / "serial.log").read_text(errors="replace")
    arms = {"df": 2, "ud": 3, "nested": 4, "nmi": 5}
    arm = f"[RECOVERY9-ARMED] scenario=0x{arms[scenario]:08X} delivery=hardware"
    require(serial.count(arm) == 1, "missing or repeated hardware arm")
    results = [line for line in serial.splitlines()
               if line.startswith("[RECOVERY9-RESULT] scenario=" + scenario + " ")]
    require(len(results) == 1, "missing or repeated result")
    result = results[0]
    require(all(x in result.split() for x in ("pass=1", "terminal=1", "cleanup=none")),
            "terminal result failed")
    trace_events = []
    pattern = re.compile(r"v=([0-9a-fA-F]{2}) e=([0-9a-fA-F]+) i=(\d+) cpl=(\d+) "
                         r"IP=([0-9a-fA-F]+):([0-9a-fA-F]+)")
    with (run / "qemu-int.log").open(errors="replace") as trace:
        for line in trace:
            match = pattern.search(line)
            if match and int(match[1], 16) in (2, 6, 8, 11, 14):
                trace_events.append({"vector": int(match[1], 16), "error": int(match[2], 16),
                                     "software": int(match[3]), "cpl": int(match[4]),
                                     "cs": int(match[5], 16), "rip": int(match[6], 16),
                                     "line": line.strip()})
    hardware = [e for e in trace_events if e["software"] == 0 and e["cpl"] == 0]
    if scenario == "nested":
        require("vector=6 same_ist=3" in result and "[RECOVERY9-NESTED-FIRST]" in serial,
                "missing nested terminal proof")
        sites = [symbols["gxos_recovery9_ud_site"], symbols["gxos_recovery9_nested_ud_site"]]
        matches = [e for e in hardware if e["vector"] == 6 and e["rip"] in sites]
        require([e["rip"] for e in matches] == sites, "nested hardware sites/order mismatch")
    else:
        vector, stack = {"df": (8, "gxos_rexx_double_fault_emergency_stack"),
                         "ud": (6, "gxos_rexx_general_exception_entry_stack"),
                         "nmi": (2, "gxos_rexx_nmi_emergency_stack")}[scenario]
        fields = {key: int(value, 16) for key, value in
                  re.findall(r"(\w+)=0x([0-9A-Fa-f]+)", result)}
        require(fields["vector"] == vector and fields["cs"] == 8 and
                fields["ss"] == fields["expected_ss"] and fields["error"] == 0 and
                all(x in result.split() for x in ("ist_match=1", "expected=1", "selectors=1")),
                "frame checks failed")
        base = symbols[stack]
        require(base + 16384 - 256 <= fields["landing"] <= base + 16384 - 176,
                "landing outside expected IST range")
        matches = [e for e in hardware if e["vector"] == vector]
        require(matches, "hardware vector missing from QEMU trace")
        if scenario == "ud":
            matches = [e for e in matches if e["rip"] == symbols["gxos_recovery9_ud_site"]]
            require(matches, "UD2 site missing")
        if scenario == "df":
            require("[DOUBLE-FAULT] emergency IST active; kernel halted" in serial,
                    "double fault halt marker missing")
        if scenario == "nmi":
            require(record.get("injection") == "QMP inject-nmi", "NMI injection provenance missing")
    return {"result": "PASS", "scenario": scenario, "kernel_elf_sha256": digest(elf),
            "kernel_pe_sha256": digest(pe), "serial_sha256": digest(run / "serial.log"),
            "trace_sha256": digest(run / "qemu-int.log"), "reservation": reservation,
            "hardware_events": matches, "serial_result": result}


def main():
    parser = argparse.ArgumentParser()
    for name in ("run", "pe", "elf", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--scenario", choices=("df", "ud", "nested", "nmi"), required=True)
    args = parser.parse_args()
    try:
        report = verify(args.run, args.pe, args.elf, args.scenario)
    except (ValueError, KeyError) as exc:
        parser.exit(1, f"FAIL: {exc}\n")
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("PASS", args.scenario)


if __name__ == "__main__":
    main()
