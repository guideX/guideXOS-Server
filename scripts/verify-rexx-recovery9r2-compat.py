"""Validate the bounded native CPL3 recovery sequence from a serial log."""
import argparse
import re
from pathlib import Path


def require(condition, message):
    if not condition:
        raise ValueError(message)


def fields(line):
    return {key: int(value, 16) for key, value in
            re.findall(r"([A-Za-z0-9-]+)=0x([0-9A-Fa-f]+)", line)}


def verify(text):
    stages = re.findall(r"\[CPL3-FAULT-GATE\] diagnostic=begin stage=0x([0-9A-Fa-f]+)"
                        r"(.*?)\[CPL3-FAULT-GATE\] diagnostic=complete stage=0x([0-9A-Fa-f]+) result=PASS",
                        text, re.S)
    require(len(stages) == 4, "Expected four completed stages")
    baselines = set()
    for index, (begin, body, end) in enumerate(stages):
        require(int(begin, 16) == int(end, 16) == index, "Stage order changed")
        vector, error = ((14, 4), (6, 0), (13, 0x40A), (14, 4))[index]
        lines = body.splitlines()
        def one(marker):
            matches = [(n, line) for n, line in enumerate(lines) if marker in line]
            require(len(matches) == 1, f"Stage {index}: expected one {marker}")
            return matches[0]
        n_fault, fault_line = one("[USER-FAULT]")
        n_reap, reap_line = one("[CPL3-FAULT] recovered")
        n_exit, exit_line = one("[CPL3] exit")
        require(n_fault < n_reap < n_exit, "Fault, reaping and exit order changed")
        fault, reap, exited = map(fields, (fault_line, reap_line, exit_line))
        for key in ("task", "vector", "error", "RIP", "CS", "RSP", "SS", "CR2", "task-CR3"):
            require(fault.get(key) == reap.get(key) and key in fault, f"Stage {index}: {key} changed")
        require(fault["vector"] == vector and fault["error"] == error and
                fault["CS"] == 0x23 and fault["SS"] == 0x1B and
                fault["RFLAGS"] & ~0x10000 == 2, "Unexpected user frame")
        require(fault["RIP"] == 0x7F8000000000 + (10 if vector == 14 else 0) and
                fault["RSP"] == 0x7F8000003FF0, "Unexpected user RIP or RSP")
        require(fault["CR2"] == (0x7F8000002000 if vector == 14 else 0), "Unexpected CR2")
        require(reap["kernel-CR3"] != fault["task-CR3"] and reap["kernel-CR3"] != 0,
                "Kernel CR3 was not restored")
        baselines.add(reap["free-frames-baseline"])
        require("ownership=verified continuation=kernel" in fault_line and
                "continuation=kernel cleanup=verified state=reaped accounting=baseline" in reap_line,
                "Missing ownership or reaping proof")
        require("cleanup=verified state=reaped" in exit_line and exited["result"] == 42 and
                exited["actual-CS"] == 0x23 and exited["task"] != fault["task"],
                "Normal task did not exit and reap")
        require("[CPL3] trap origin=CPL3 vector=0x80" in body, "Missing exit trap")
    require(len(baselines) == 1 and 0 not in baselines, "Frame baseline changed")
    return "PASS: PF, UD, GP, repeated PF; each reaped and followed by a normal exit"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--serial", type=Path, required=True)
    args = parser.parse_args()
    try:
        print(verify(args.serial.read_text(errors="replace")))
    except (KeyError, ValueError) as error:
        parser.exit(1, f"FAIL: {error}\n")


if __name__ == "__main__":
    main()
