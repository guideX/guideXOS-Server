#!/usr/bin/env python3
"""Run the bounded S22R33 guest diagnostic through an existing QAC 2 lane.

The script never launches QEMU itself. QAC CLI must own the direct QEMU child.
All writable run evidence and the fresh data-volume copy stay under the
isolated S22R33 candidate directory.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import queue
import re
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time
import uuid
from datetime import datetime, timezone


REPO = pathlib.Path(__file__).resolve().parents[1]
ARTIFACT_ROOT = pathlib.Path(r"D:\CodexArtifacts\S22R33")
CANDIDATE_ROOT = ARTIFACT_ROOT / "candidate-diagnostic-s22r33-20261201"
EXPECTED_ISO_SHA256 = "d7bd1e6845b321c84c0a2d96ae99474340daffb76ccc13fada9d6cae3bf2358c"
EXPECTED_DATA_SHA256 = "3ee67553ab9bece4130e4aa84ec4ed0d341cb29d7fd78798884c5ae3b0b7b148"
EXPECTED_FIRMWARE_SHA256 = "33090cc07675baa5190d9f1e84bf5176b33bcbfa9bacac522961150cdb6dbb2a"
EXPECTED_A_ID = "00523500"
EXPECTED_B_ID = "00523501"
EXPECTED_CANCEL_A_ID = "00523510"
EXPECTED_CANCEL_B_ID = "00523511"
BASELINE_A_ID = "00523300"
BASELINE_B_ID = "00523301"
BASELINE_A_CHECKSUM = 100_000_000
EXPECTED_B_CHECKSUM = 5_000_000_050_000_000
EXPECTED_GUARD_ADDRESS = 0x00007F8000002000
FAILURE_MARKERS = (
    "[S22R30-SCHED] failure=", "[S22R31-CANCEL] decision=REJECTED",
    "[S22R31-CANCEL] failure=", "[S22R31-REAP] failure=",
    "[S22R32-SCHED] failure=",
    "[S22R31] diagnostic-sequence=FAIL", "[S22R31] status=FAIL",
    "[CPL3-FAULT-GATE] root-source=not-read-only-release-ramdisk FAIL",
    "[CPL3-FAULT-GATE] readiness result=BLOCKED",
    "[S22R32] failure=", "[S22R32] status=PARTIAL",
    "[S22R33] failure=", "[S22R33] status=PARTIAL",
    "[S22R33-FAULT] failure=", "[S22R33-CANCEL] failure=",
    "[S22R33-CANCEL] decision=REJECTED",
    "[KERNEL-FAULT] panic=", "[KERNEL-EXCEPTION]", "[NATIVE-ELF-FAULT] exception=",
    "[CPL3] status=failed", "[CPL3-FAULT] status=failed",
    "policy=unsafe-recovery-rejected",
    "context restoration failed",
)


def utc_now() -> str:
    return datetime.now(timezone.utc).isoformat()


def sha256(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def write_json(path: pathlib.Path, value: object) -> None:
    temporary = path.with_suffix(path.suffix + ".tmp")
    temporary.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")
    temporary.replace(path)


def require(condition: bool, message: str) -> None:
    if not condition:
        raise RuntimeError(message)


def normalize_path(value: str) -> str:
    return value.replace("\\", "/").casefold()


class QmpClient:
    def __init__(self, sock: socket.socket, transcript, greeting: bytes):
        self.sock = sock
        self.reader = sock.makefile("rb")
        self.writer = sock.makefile("wb")
        self.transcript = transcript
        self.next_id = 0
        self.events: list[dict] = []
        self.record("RX", greeting.decode("utf-8", errors="replace").strip())

    def record(self, direction: str, line: str) -> None:
        self.transcript.write(json.dumps({"timestampUtc": utc_now(), "direction": direction,
                                          "line": line}, separators=(",", ":")) + "\n")
        self.transcript.flush()

    def command(self, name: str, arguments: dict | None = None, timeout: float = 15):
        self.next_id += 1
        request_id = self.next_id
        request = {"execute": name, "id": request_id}
        if arguments is not None:
            request["arguments"] = arguments
        line = json.dumps(request, separators=(",", ":"))
        self.record("TX", line)
        self.writer.write((line + "\r\n").encode("utf-8"))
        self.writer.flush()
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            raw = self.reader.readline()
            if not raw:
                raise RuntimeError(f"QMP disconnected while waiting for {name}")
            decoded = raw.decode("utf-8", errors="replace").strip()
            self.record("RX", decoded)
            response = json.loads(decoded)
            if "event" in response:
                self.events.append(response)
                continue
            if response.get("id") != request_id:
                continue
            if "error" in response:
                raise RuntimeError(f"QMP {name} failed: {response['error']}")
            return response.get("return")
        raise TimeoutError(f"QMP response timed out for {name}")

    def hmp(self, command: str, timeout: float = 15):
        return self.command("human-monitor-command", {"command-line": command}, timeout)

    def close(self) -> None:
        for stream in (self.reader, self.writer, self.sock):
            try:
                stream.close()
            except OSError:
                pass


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qac-cli", type=pathlib.Path,
                        default=pathlib.Path(r"D:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe"))
    parser.add_argument("--qemu", type=pathlib.Path,
                        default=pathlib.Path(r"C:\Program Files\qemu\qemu-system-x86_64.exe"))
    parser.add_argument("--firmware", type=pathlib.Path,
                        default=pathlib.Path(r"C:\Program Files\qemu\share\edk2-x86_64-code.fd"))
    parser.add_argument("--iso", type=pathlib.Path,
                        default=CANDIDATE_ROOT / "artifacts" / "guideXOS-S22R33-MULTITASK-ISOLATION-DIAGNOSTIC-NOT-PUBLIC-RELEASE.iso")
    parser.add_argument("--accepted-data", type=pathlib.Path,
                        default=pathlib.Path(r"E:\CodexArtifacts\S22R22\persistent-data\guidexos-user-data.img"))
    parser.add_argument("--run-directory", type=pathlib.Path)
    parser.add_argument("--max-runtime-seconds", type=int, default=600)
    parser.add_argument("--desktop-seconds", type=int, default=150)
    return parser.parse_args()


def run_directory_from_args(args: argparse.Namespace) -> pathlib.Path:
    if args.run_directory:
        run_dir = args.run_directory.resolve()
    else:
        stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
        run_dir = (CANDIDATE_ROOT / "guest-run" /
                   f"S22R33-ISOLATION-{stamp}-{uuid.uuid4().hex[:8]}").resolve()
    require(run_dir.is_relative_to(CANDIDATE_ROOT),
            f"Run evidence must stay under {CANDIDATE_ROOT}")
    run_dir.mkdir(parents=True, exist_ok=False)
    return run_dir


def qac_text(cli: pathlib.Path, command: str, cwd: pathlib.Path, timeout: int = 20) -> str:
    result = subprocess.run([str(cli), command], cwd=str(cwd), capture_output=True,
                            text=True, timeout=timeout, check=False)
    value = result.stdout + result.stderr
    require(result.returncode == 0, f"QAC {command} failed ({result.returncode}): {value}")
    return value


def capture_qac(cli: pathlib.Path, command: str, run_dir: pathlib.Path,
                output_dir: pathlib.Path, stem: str) -> str:
    value = qac_text(cli, command, run_dir)
    (output_dir / f"{stem}.txt").write_text(value, encoding="utf-8")
    return value


def qac_preflight(cli: pathlib.Path, run_dir: pathlib.Path, output_dir: pathlib.Path):
    status = capture_qac(cli, "status", run_dir, output_dir, "qac-preflight-status")
    reservations = capture_qac(cli, "list", run_dir, output_dir, "qac-preflight-list")
    pending = capture_qac(cli, "queue", run_dir, output_dir, "qac-preflight-queue")
    require("Coordinator: Online" in status and "Version: 2.0.0" in status,
            f"QAC 2.0 is not online: {status.strip()}")
    require("QEMU processes: 0 (0 foreign)" in status,
            f"QAC reports active or foreign QEMU ownership: {status.strip()}")
    require("Managed sessions: 0; queued: 0; blocked: 0" in status,
            f"QAC lane is occupied or pending: {status.strip()}")
    require("Reservations: 0" in reservations and "Managed sessions: 0" in reservations,
            f"QAC reservation list is not empty: {reservations.strip()}")
    require("Queued reservations: 0" in pending,
            f"QAC queue is not empty: {pending.strip()}")
    return {"status": status, "reservations": reservations, "queue": pending}


def copy_and_check_data(source: pathlib.Path, destination: pathlib.Path) -> dict:
    source_before = sha256(source)
    require(source_before.casefold() == EXPECTED_DATA_SHA256,
            f"accepted data source hash mismatch: {source_before}")
    with source.open("rb") as reader, destination.open("xb") as writer:
        shutil.copyfileobj(reader, writer, length=1024 * 1024)
    source_after = sha256(source)
    copy_hash = sha256(destination)
    require(source_after == source_before and copy_hash == source_before,
            "accepted source changed during copy or disposable copy differs")
    return {"sourcePath": str(source), "sourceSha256Before": source_before,
            "sourceSha256AfterCopy": source_after, "copyPath": str(destination),
            "copyBytes": destination.stat().st_size, "copySha256BeforeGuest": copy_hash}


def connect_qmp(port: int, process: subprocess.Popen, admission_log: pathlib.Path,
                timeout: int, transcript):
    deadline = time.monotonic() + timeout
    next_admission_probe = time.monotonic() + 1
    last_error = "not attempted"
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise RuntimeError(f"QAC run exited before QMP connected: {process.returncode}")
        try:
            sock = socket.create_connection(("127.0.0.1", port), timeout=2)
            sock.settimeout(20)
            greeting_stream = sock.makefile("rb")
            greeting = greeting_stream.readline()
            greeting_stream.close()
            require(bool(greeting), "QMP closed before sending its greeting")
            return QmpClient(sock, transcript, greeting)
        except OSError as exc:
            last_error = str(exc)
        if time.monotonic() >= next_admission_probe:
            admission_text = admission_log.read_text(encoding="utf-8", errors="replace") if admission_log.exists() else ""
            if "QAC queued for exclusive acceptance:" in admission_text or "QAC blocked by foreign QEMU:" in admission_text or "QAC acceptance admission blocked:" in admission_text:
                try:
                    process.send_signal(signal.CTRL_BREAK_EVENT)
                except (AttributeError, OSError, ValueError) as exc:
                    raise RuntimeError(f"QAC became occupied and queued this run; cancellation failed: {exc}")
                raise RuntimeError("QAC became occupied during admission; the queued request was cancelled without launching QEMU")
            next_admission_probe = time.monotonic() + 1
        time.sleep(0.2)
    try:
        process.send_signal(signal.CTRL_BREAK_EVENT)
    except (AttributeError, OSError, ValueError):
        pass
    raise TimeoutError(f"QMP did not become ready within {timeout}s: {last_error}")


def serial_text(path: pathlib.Path) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        return ""


def marker_text(text: str) -> str:
    return re.sub(r"(?im)\[KERNEL-HEARTBEAT\][^\r\n]*(?:\r?\n)?", "", text)


class Fat32Inventory:
    """Small read-only FAT32 walker for the qualified whole-disk test image."""

    def __init__(self, image: pathlib.Path):
        self.stream = image.open("rb")
        self.image_size = image.stat().st_size
        boot = self.stream.read(512)
        require(len(boot) == 512 and boot[510:512] == b"\x55\xaa",
                f"FAT32 image has no valid boot-sector signature: {image}")
        self.bytes_per_sector = struct.unpack_from("<H", boot, 11)[0]
        self.sectors_per_cluster = boot[13]
        self.reserved_sectors = struct.unpack_from("<H", boot, 14)[0]
        self.fat_count = boot[16]
        self.fat_sectors = struct.unpack_from("<I", boot, 36)[0]
        self.total_sectors = struct.unpack_from("<I", boot, 32)[0]
        self.root_cluster = struct.unpack_from("<I", boot, 44)[0]
        self.label = boot[71:82].decode("ascii", errors="replace").strip()
        require(self.bytes_per_sector == 512 and self.sectors_per_cluster > 0 and
                self.fat_count >= 1 and self.fat_sectors > 0 and self.root_cluster >= 2,
                "user-data image has invalid FAT32 geometry")
        require(self.label == "GXOSDATA", f"user-data volume label is {self.label!r}, expected GXOSDATA")
        self.first_data_sector = self.reserved_sectors + self.fat_count * self.fat_sectors
        self.cluster_count = (self.total_sectors - self.first_data_sector) // self.sectors_per_cluster
        self.maximum_cluster = self.cluster_count + 1
        require(self.total_sectors * self.bytes_per_sector <= self.image_size,
                "FAT32 geometry exceeds the raw image length")

    def cluster_offset(self, cluster: int) -> int:
        require(2 <= cluster <= self.maximum_cluster, f"FAT32 cluster out of range: {cluster}")
        sector = self.first_data_sector + (cluster - 2) * self.sectors_per_cluster
        return sector * self.bytes_per_sector

    def cluster_chain(self, first: int):
        visited = set()
        cluster = first
        while cluster >= 2:
            require(cluster not in visited, f"FAT32 cluster chain loops at {cluster}")
            visited.add(cluster)
            offset = self.cluster_offset(cluster)
            size = self.bytes_per_sector * self.sectors_per_cluster
            self.stream.seek(offset)
            block = self.stream.read(size)
            require(len(block) == size, f"short FAT32 cluster read at {cluster}")
            yield block
            self.stream.seek(self.reserved_sectors * self.bytes_per_sector + cluster * 4)
            raw_next = struct.unpack("<I", self.stream.read(4))[0] & 0x0FFFFFFF
            if raw_next >= 0x0FFFFFF8:
                break
            require(2 <= raw_next <= self.maximum_cluster,
                    f"invalid FAT32 next cluster {raw_next} after {cluster}")
            cluster = raw_next

    @staticmethod
    def _lfn_piece(entry: bytes) -> str:
        units = entry[1:11] + entry[14:26] + entry[28:32]
        return units.decode("utf-16le", errors="replace")

    @staticmethod
    def _short_name(entry: bytes) -> str:
        stem = entry[0:8].decode("ascii", errors="replace").rstrip()
        extension = entry[8:11].decode("ascii", errors="replace").rstrip()
        if stem.startswith(chr(0x05)):
            stem = chr(0xE5) + stem[1:]
        return stem + ("." + extension if extension else "")

    def inventory(self) -> dict:
        files = {}
        directories = set()
        visited_directories = set()

        def visit_directory(cluster: int, parent: str) -> None:
            require(cluster not in visited_directories, f"FAT32 directory loop at cluster {cluster}")
            visited_directories.add(cluster)
            directories.add(parent.upper() or "/")
            lfn_parts = {}
            for cluster_bytes in self.cluster_chain(cluster):
                for offset in range(0, len(cluster_bytes), 32):
                    entry = cluster_bytes[offset:offset + 32]
                    first = entry[0]
                    if first == 0:
                        return
                    if first == 0xE5:
                        lfn_parts.clear()
                        continue
                    attributes = entry[11]
                    if attributes == 0x0F:
                        lfn_parts[first & 0x1F] = self._lfn_piece(entry)
                        continue
                    if attributes & 0x08:
                        lfn_parts.clear()
                        continue
                    if lfn_parts:
                        name = "".join(lfn_parts[index] for index in sorted(lfn_parts))
                        name = name.split(chr(0), 1)[0].replace(chr(0xFFFF), "")
                    else:
                        name = self._short_name(entry)
                    lfn_parts.clear()
                    if not name or name in (".", ".."):
                        continue
                    high = struct.unpack_from("<H", entry, 20)[0]
                    low = struct.unpack_from("<H", entry, 26)[0]
                    first_cluster = (high << 16) | low
                    size = struct.unpack_from("<I", entry, 28)[0]
                    full_path = (parent.rstrip("/") + "/" + name).upper()
                    if attributes & 0x10:
                        require(first_cluster >= 2, f"FAT32 directory has invalid cluster: {full_path}")
                        visit_directory(first_cluster, full_path)
                        continue
                    hasher = hashlib.sha256()
                    remaining = size
                    if size:
                        require(first_cluster >= 2, f"FAT32 file has invalid cluster: {full_path}")
                        for data in self.cluster_chain(first_cluster):
                            piece = data[:remaining]
                            hasher.update(piece)
                            remaining -= len(piece)
                            if remaining == 0:
                                break
                        require(remaining == 0, f"FAT32 file chain ended early: {full_path}")
                    files[full_path] = {"bytes": size, "sha256": hasher.hexdigest()}

        try:
            visit_directory(self.root_cluster, "")
            require("/APPDATA" in directories and "/GXOSDAT.ID" in files,
                    "GXOSDATA marker or APPDATA directory is missing")
            return {"filesystem": "FAT32", "volumeLabel": self.label,
                    "directories": sorted(directories), "files": files}
        finally:
            self.stream.close()


def fat_inventory(image: pathlib.Path) -> dict:
    return Fat32Inventory(image).inventory()


def collect_markers(text: str) -> dict:
    clean = marker_text(text)
    required = (
        "[S22R31-GATE-A] startup-mounts-and-app-discovery=PASS",
        "[VFS] Mounted FAT32 at '/'",
        "[USERDATA] mount=ready path=/Documents appData=/AppData",
        "[NATIVE-ELF] App Model package discovered package=PacMan",
        "[CPL3] status=passed cycles=3 nonfaulting=1 preemption=verified",
        "[S22R30-WORKLOAD-RESULT]", "[S22R31-GATE-A] mounts=PASS",
        "[S22R31] status=PASS cancellation=kernel-owned noncooperative=1",
        "[S22R32] status=PASS", "[S22R32] post-task result-42=PASS",
        "[S22R33] fault-isolation=PASS fault-class=#PF survivor-continued=1 A-reaped=1 B-reaped=1 frames=baseline PIT-active=1",
        "[S22R33] cancellation-isolation=PASS kernel-cancel=1 survivor-continued=1 A-reaped=1 B-reaped=1 frames=baseline PIT-active=1",
        "[S22R33] status=PASS fault=#PF cancellation=kernel-owned survivor-checksum=verified frames=baseline post-task=42",
    )
    missing = [marker for marker in required if marker not in clean]
    if missing:
        raise RuntimeError("guest acceptance markers missing: " + ", ".join(missing))
    for marker in FAILURE_MARKERS:
        if marker.casefold() in clean.casefold():
            raise RuntimeError(f"guest failure marker observed: {marker}")

    sequence_match = re.search(r"\[S22R32-SEQUENCE\].*?task-ids=([^\s]+)", clean, re.DOTALL)
    require(sequence_match is not None, "S22R32 task identity sequence was not emitted")
    sequence = sequence_match.group(1).split(",")
    expected_sequence = [f"A:{BASELINE_A_ID}", f"B:{BASELINE_B_ID}",
                         f"A:{BASELINE_A_ID}", f"B:{BASELINE_B_ID}"]
    require(sequence[:4] == expected_sequence,
            f"initial task identity sequence differs: {sequence[:4]}")

    switch_pattern = (r"\[S22R32-SWITCH\] from=0x([0-9a-f]+) to=0x([0-9a-f]+) "
                     r"from-CR3=0x([0-9a-f]+) to-CR3=0x([0-9a-f]+)")
    switches = re.findall(switch_pattern, clean, re.IGNORECASE | re.DOTALL)
    expected_switches = [(BASELINE_A_ID, BASELINE_B_ID), (BASELINE_B_ID, BASELINE_A_ID),
                         (BASELINE_A_ID, BASELINE_B_ID)]
    require(len(switches) >= 3, f"only {len(switches)} explicit scheduler switches were logged")
    cr3_by_id = {}
    normalized_switches = [(a.upper().zfill(8), b.upper().zfill(8)) for a, b, _, _ in switches]
    require(normalized_switches[:3] == expected_switches,
            f"timer switch markers differ: {normalized_switches[:3]}")

    result_blocks = []
    cursor = 0
    while True:
        start = clean.find("[S22R32-RESULT]", cursor)
        if start < 0:
            break
        result_at = clean.find(" result=PASS", start)
        if result_at < 0:
            break
        end = result_at + len(" result=PASS")
        result_blocks.append(clean[start:end])
        cursor = end
    require(len(result_blocks) == 2, f"expected two complete task result records, found {len(result_blocks)}")
    results = {}
    expected_checksums = {BASELINE_A_ID: BASELINE_A_CHECKSUM,
                          BASELINE_B_ID: EXPECTED_B_CHECKSUM}
    for block in result_blocks:
        values = {}
        for field in ("task", "generation", "CR3", "progress", "observations", "saved", "resumed", "checksum", "expected"):
            match = re.search(rf"\b{field}=0x([0-9a-f]+)", block, re.IGNORECASE)
            require(match is not None, f"S22R32 result omitted {field}: {block}")
            values[field.lower()] = int(match.group(1), 16)
        task_id = f"{values['task']:08X}"
        require(task_id in expected_checksums, f"unexpected S22R32 task identity {task_id}")
        expected_checksum = expected_checksums[task_id]
        require(values["progress"] == 100_000_000 and values["observations"] > 0,
                f"task {task_id} lacks independent nonzero progress")
        require(values["saved"] > 0 and values["resumed"] > 0,
                f"task {task_id} lacks saved/resumed context evidence")
        require(values["checksum"] == expected_checksum and values["expected"] == expected_checksum,
                f"task {task_id} checksum mismatch: {values['checksum']} expected {expected_checksum}")
        results[task_id] = values
    require(set(results) == {BASELINE_A_ID, BASELINE_B_ID}, "task result records do not cover A and B")
    require(results[BASELINE_A_ID]["generation"] != results[BASELINE_B_ID]["generation"],
            "task generations are not independent")
    require(results[BASELINE_A_ID]["cr3"] != results[BASELINE_B_ID]["cr3"],
            "task CR3 roots are not independent")

    completion_blocks = []
    cursor = 0
    while True:
        start = clean.find("[S22R32-COMPLETE]", cursor)
        if start < 0:
            break
        end = clean.find(" decision=RETIRE-on-IRQ0", start)
        if end < 0:
            break
        end += len(" decision=RETIRE-on-IRQ0")
        completion_blocks.append(clean[start:end])
        cursor = end
    completion_blocks = [block for block in completion_blocks
                         if any(f"TASK=0X{task_id}" in block.upper()
                                for task_id in (BASELINE_A_ID, BASELINE_B_ID))]
    require(len(completion_blocks) == 2, "both baseline timer-driven completion records are required")
    completion_ids = set()
    for block in completion_blocks:
        task = re.search(r"task=0x([0-9a-f]+)", block, re.IGNORECASE)
        iterations = re.search(r"iterations=0x([0-9a-f]+)", block, re.IGNORECASE)
        checksum = re.search(r"checksum=0x([0-9a-f]+)", block, re.IGNORECASE)
        require(task is not None and iterations is not None and checksum is not None,
                f"completion marker omitted iteration/checksum evidence: {block}")
        task_id = task.group(1).upper().zfill(8)
        completion_ids.add(task_id)
        require(task_id in expected_checksums and int(iterations.group(1), 16) == 100_000_000 and
                int(checksum.group(1), 16) == expected_checksums[task_id],
                f"task {task_id} completion checksum/iteration mismatch")
    require(completion_ids == {BASELINE_A_ID, BASELINE_B_ID}, "completion records do not cover A and B")

    for from_id, to_id, from_cr3, to_cr3 in switches[:3]:
        from_key, to_key = from_id.upper().zfill(8), to_id.upper().zfill(8)
        require(from_key in results and to_key in results, "switch marker references an unknown task")
        require(int(from_cr3, 16) == results[from_key]["cr3"] and
                int(to_cr3, 16) == results[to_key]["cr3"],
                "switch CR3 values do not match each task's preserved result context")

    reaps = re.findall(r"\[S22R32-REAP\] task=0x([0-9a-f]+) generation=0x([0-9a-f]+).*?"
                       r"resources=off-stack CR3=kernel context-retired=1 state=Reaped",
                       clean, re.IGNORECASE | re.DOTALL)
    reaped_ids = {value.upper().zfill(8) for value, _ in reaps}
    require(reaped_ids == {BASELINE_A_ID, BASELINE_B_ID}, f"off-stack reaping evidence incomplete: {reaped_ids}")
    for task_id, generation in reaps:
        key = task_id.upper().zfill(8)
        require(key in results and int(generation, 16) == results[key]["generation"],
                f"reaper task generation does not match its accepted result: {task_id}/{generation}")
    status = re.search(r"\[S22R32\] status=PASS switches=0x([0-9a-f]+).*?IRQ0=0x([0-9a-f]+) "
                       r"PIT-delta=0x([0-9a-f]+).*?sequence=A,B,A,B.*?frames=baseline invalid-contexts=0", clean,
                       re.IGNORECASE | re.DOTALL)
    require(status is not None and int(status.group(1), 16) >= 3 and
            int(status.group(2), 16) >= 4 and int(status.group(3), 16) > 0,
            "S22R32 overall PASS did not confirm timer IRQs, PIT progress, three switches and baseline cleanup")
    fault = collect_s22r33_scenario(
        clean, "fault", "[S22R33-FAULT] scenario=start",
        "[S22R33-FAULT] post-task result-42=PASS", EXPECTED_A_ID, EXPECTED_B_ID)
    cancellation = collect_s22r33_scenario(
        clean, "cancellation", "[S22R33-CANCEL] scenario=start",
        "[S22R33-CANCEL] post-task result-42=PASS",
        EXPECTED_CANCEL_A_ID, EXPECTED_CANCEL_B_ID)
    overall = clean.find("[S22R33] status=PASS")
    require(overall > clean.find("[S22R33-CANCEL] post-task result-42=PASS"),
            "S22R33 overall pass marker did not follow both isolation scenarios and the final result-42 task")
    return {"requiredMarkers": list(required), "sequence": sequence,
            "switches": [{"from": a, "to": b, "fromCr3": c, "toCr3": d} for a, b, c, d in switches],
            "results": results, "reapedTaskIds": sorted(reaped_ids),
            "s22r33": {"fault": fault, "cancellation": cancellation},
            "switchCount": int(status.group(1), 16)}


def collect_s22r33_scenario(clean: str, name: str, start_marker: str,
                            end_marker: str, expected_a: str,
                            expected_b: str) -> dict:
    start = clean.find(start_marker)
    require(start >= 0, f"S22R33 {name} start marker is missing")
    end_start = clean.find(end_marker, start)
    require(end_start >= 0, f"S22R33 {name} post-task result-42 marker is missing")
    block = clean[start:end_start + len(end_marker)]

    tasks = re.search(
        r"\[S22R33-TASKS\]\s+A=0x([0-9a-f]+)\s+A-generation=0x([0-9a-f]+)\s+"
        r"A-CR3=0x([0-9a-f]+)\s+B=0x([0-9a-f]+)\s+B-generation=0x([0-9a-f]+)\s+"
        r"B-CR3=0x([0-9a-f]+)", block, re.IGNORECASE | re.DOTALL)
    require(tasks is not None, f"S22R33 {name} task ownership record is incomplete")
    a_id, a_generation, a_cr3, b_id, b_generation, b_cr3 = (
        value.upper().zfill(8 if i in (0, 3) else 16 if i in (2, 5) else 8)
        for i, value in enumerate(tasks.groups()))
    require(a_id == expected_a and b_id == expected_b,
            f"S22R33 {name} identities differ from the isolated scenario: {a_id}/{b_id}")
    require(int(a_generation, 16) != 0 and int(b_generation, 16) != 0 and
            a_generation != b_generation,
            f"S22R33 {name} generations are not distinct and nonzero")
    require(int(a_cr3, 16) != 0 and int(b_cr3, 16) != 0 and
            int(a_cr3, 16) != int(b_cr3, 16),
            f"S22R33 {name} address spaces are not independent")

    if name == "fault":
        accepted = re.search(
            r"\[S22R33-FAULT\] accepted task=0x([0-9a-f]+)\s+generation=0x([0-9a-f]+)\s+"
            r"vector=0x([0-9a-f]+)\s+error=0x([0-9a-f]+).*?CR2=0x([0-9a-f]+)\s+"
            r"CR3=0x([0-9a-f]+)\s+survivor=0x([0-9a-f]+)\s+"
            r"survivor-generation=0x([0-9a-f]+)\s+survivor-CR3=0x([0-9a-f]+)\s+"
            r"survivor-progress=0x([0-9a-f]+)\s+saved-context=valid queue-retains-survivor=1",
            block, re.IGNORECASE | re.DOTALL)
        require(accepted is not None, "S22R33 fault acceptance record is incomplete")
        (fault_task, fault_generation, vector, error, cr2, fault_cr3,
         survivor, survivor_generation, survivor_cr3, survivor_progress) = accepted.groups()
        require(fault_task.upper().zfill(8) == expected_a and
                int(fault_generation, 16) == int(a_generation, 16) and
                int(vector, 16) == 14 and int(error, 16) == 4 and
                int(cr2, 16) == EXPECTED_GUARD_ADDRESS and
                (int(fault_cr3, 16) & 0x000FFFFFFFFFF000) == int(a_cr3, 16),
                "S22R33 did not report A's expected user #PF, error, guard address and CR3")
        require(survivor.upper().zfill(8) == expected_b and
                int(survivor_generation, 16) == int(b_generation, 16) and
                (int(survivor_cr3, 16) & 0x000FFFFFFFFFF000) == int(b_cr3, 16) and
                int(survivor_progress, 16) > 0,
                "S22R33 fault record does not preserve B's progressed context and CR3")

        user_fault = re.search(
            r"\[USER-FAULT\] task=0x([0-9a-f]+)\s+vector=0x([0-9a-f]+)\s+error=0x([0-9a-f]+).*?"
            r"CS=0x([0-9a-f]+)\s+RFLAGS=0x([0-9a-f]+)\s+RSP=0x([0-9a-f]+)\s+"
            r"SS=0x([0-9a-f]+)\s+CR2=0x([0-9a-f]+)\s+task-CR3=0x([0-9a-f]+)",
            block, re.IGNORECASE | re.DOTALL)
        require(user_fault is not None, "S22R33 lacks the processor exception-dispatch record")
        (user_fault_task, uv, ue, cs, rflags, rsp, ss, ucr2,
         ucr3) = user_fault.groups()
        require(user_fault_task.upper().zfill(8) == expected_a and
                int(uv, 16) == 14 and int(ue, 16) == 4 and
                int(cs, 16) == 0x23 and int(ss, 16) == 0x1B and
                (int(rflags, 16) & ~(1 << 16)) == 0x202 and
                0x00007F8000003000 <= int(rsp, 16) <= 0x00007F8000004000 and
                int(ucr2, 16) == EXPECTED_GUARD_ADDRESS and
                (int(ucr3, 16) & 0x000FFFFFFFFFF000) == int(a_cr3, 16),
                "S22R33 hardware fault frame failed CPL3 selectors, IF/RF, RSP, CR2 or CR3 checks")
        event_progress = int(survivor_progress, 16)
    else:
        cancellation = re.search(
            r"\[S22R33-CANCEL\] request task=0x([0-9a-f]+)\s+generation=0x([0-9a-f]+)\s+"
            r"source=kernel-irq0-budget eligible-user-irqs=0x([0-9a-f]+)\s+"
            r"noncooperative=1 voluntary-exit=0 progress-A=0x([0-9a-f]+)\s+"
            r"survivor=0x([0-9a-f]+) survivor-progress=0x([0-9a-f]+)\s+"
            r"resume=forbidden eoi=complete IRETQ-to-A=0 observed-A-exits=0",
            block, re.IGNORECASE | re.DOTALL)
        require(cancellation is not None, "S22R33 kernel cancellation proof record is incomplete")
        (cancel_task, cancel_generation, irq_count, progress_a,
         survivor, survivor_progress) = cancellation.groups()
        require(cancel_task.upper().zfill(8) == expected_a and
                int(cancel_generation, 16) == int(a_generation, 16) and
                int(irq_count, 16) == 2 and int(progress_a, 16) > 0 and
                survivor.upper().zfill(8) == expected_b and
                int(survivor_progress, 16) > 0,
                "S22R33 cancellation lacked its bounded kernel IRQ decision or independent B progress")
        event_progress = int(survivor_progress, 16)

    request = re.search(
        r"\[S22R33-REAP\] request task=0x([0-9a-f]+)\s+generation=0x([0-9a-f]+)\s+"
        r"state=Quiesced queue-depth=0x([0-9a-f]+)\s+survivor=0x([0-9a-f]+)\s+"
        r"saved-RAX=0x([0-9a-f]+)\s+progress=0x([0-9a-f]+)\s+"
        r"active-CR3=kernel lifecycle-stack=isolated off-stack=1",
        block, re.IGNORECASE | re.DOTALL)
    require(request is not None, f"S22R33 {name} has no off-stack retirement request evidence")
    reap_task, reap_generation, queue_depth, survivor, saved_rax, progress = request.groups()
    require(reap_task.upper().zfill(8) == expected_a and
            int(reap_generation, 16) == int(a_generation, 16) and
            int(queue_depth, 16) == 1 and survivor.upper().zfill(8) == expected_b and
            int(saved_rax, 16) == int(progress, 16) == event_progress,
            f"S22R33 {name} retirement did not remove only A or retain B's actual saved progress")

    selective = re.search(
        r"\[S22R33-REAP\] selective=PASS survivor-context-unchanged=1\s+"
        r"survivor-code-data-stack=owned=1 remaining-data=0x([0-9a-f]+)\s+"
        r"remaining-code=0x([0-9a-f]+) remaining-stack=0x([0-9a-f]+)\s+"
        r"page-tables=0x([0-9a-f]+) free-before=0x([0-9a-f]+) free-after=0x([0-9a-f]+)",
        block, re.IGNORECASE | re.DOTALL)
    require(selective is not None, f"S22R33 {name} selective frame accounting is missing")
    remaining_data, remaining_code, remaining_stack, page_tables, free_before, free_after = (
        int(value, 16) for value in selective.groups())
    require((remaining_data, remaining_code, remaining_stack) == (1, 1, 1) and
            page_tables > 0 and free_after < free_before,
            f"S22R33 {name} did not reclaim A while preserving B's owned frames")

    resumed = re.search(
        r"\[S22R33-SURVIVOR\] resume task=0x([0-9a-f]+)\s+generation=0x([0-9a-f]+)\s+"
        r"CR3=0x([0-9a-f]+) saved-RAX=0x([0-9a-f]+).*?previous-progress=0x([0-9a-f]+)\s+"
        r"context-owner=task-slot continuation=survivor",
        block, re.IGNORECASE | re.DOTALL)
    require(resumed is not None, f"S22R33 {name} did not explicitly resume B's saved context")
    resume_task, resume_generation, resume_cr3, resume_rax, resume_progress = resumed.groups()
    require(resume_task.upper().zfill(8) == expected_b and
            int(resume_generation, 16) == int(b_generation, 16) and
            (int(resume_cr3, 16) & 0x000FFFFFFFFFF000) == int(b_cr3, 16) and
            int(resume_rax, 16) == int(resume_progress, 16) == event_progress,
            f"S22R33 {name} resumed B from a different or fabricated context")

    completed = re.search(
        r"\[S22R33-SURVIVOR\] complete task=0x([0-9a-f]+)\s+generation=0x([0-9a-f]+)\s+"
        r"saved-progress=0x([0-9a-f]+) final-progress=0x([0-9a-f]+) resumed=0x([0-9a-f]+)\s+"
        r"checksum=0x([0-9a-f]+) expected=0x([0-9a-f]+)\s+"
        r"context-continued=1 restarted=0 result=PASS",
        block, re.IGNORECASE | re.DOTALL)
    require(completed is not None, f"S22R33 {name} survivor result record is incomplete")
    (completed_task, completed_generation, saved_progress, final_progress,
     resumed_count, checksum, expected_checksum) = completed.groups()
    require(completed_task.upper().zfill(8) == expected_b and
            int(completed_generation, 16) == int(b_generation, 16) and
            int(saved_progress, 16) == event_progress and
            int(final_progress, 16) == 100_000_000 and int(resumed_count, 16) > 0 and
            int(checksum, 16) == EXPECTED_B_CHECKSUM == int(expected_checksum, 16),
            f"S22R33 {name} survivor checksum or resumed progress is incorrect")

    reaps = re.findall(
        r"\[S22R33-REAP\] task=0x([0-9a-f]+)\s+generation=0x([0-9a-f]+).*?"
        r"resources=off-stack CR3=kernel context-retired=1 state=Reaped queue-depth=0x([0-9a-f]+)",
        block, re.IGNORECASE | re.DOTALL)
    reap_map = {task.upper().zfill(8): (int(generation, 16), int(depth, 16))
                for task, generation, depth in reaps}
    require(set(reap_map) == {expected_a, expected_b} and
            reap_map[expected_a] == (int(a_generation, 16), 1) and
            reap_map[expected_b] == (int(b_generation, 16), 0),
            f"S22R33 {name} did not reap A with B queued, then reap B with an empty queue")

    return {"taskA": expected_a, "taskAGeneration": int(a_generation, 16),
            "taskACr3": int(a_cr3, 16), "survivorB": expected_b,
            "survivorGeneration": int(b_generation, 16), "survivorCr3": int(b_cr3, 16),
            "savedProgress": event_progress, "finalProgress": int(final_progress, 16),
            "checksum": int(checksum, 16), "framesAfterRetiringA": {
                "data": remaining_data, "code": remaining_code, "stack": remaining_stack,
                "pageTables": page_tables, "freeBefore": free_before, "freeAfter": free_after}}


def bind_ephemeral_loopback_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def capture_screenshot(qmp: QmpClient, screens: pathlib.Path, name: str) -> pathlib.Path:
    safe_name = re.sub(r"[^A-Za-z0-9_.-]", "_", name)
    path = (screens / f"{safe_name}.ppm").resolve()
    qmp.hmp(f'screendump "{path.as_posix()}"')
    require(path.is_file() and path.stat().st_size > 32,
            f"QMP screenshot was not written: {path}")
    return path


def safe_host_quit(qmp: QmpClient | None, events: list[dict]) -> None:
    if qmp is None:
        return
    try:
        status = qmp.command("query-status", timeout=5)
        if status and status.get("status") == "shutdown":
            events.append({"timestampUtc": utc_now(), "event": "guest-shutdown-status-observed",
                           "status": status})
        qmp.command("quit", timeout=10)
        events.append({"timestampUtc": utc_now(), "event": "host-qmp-quit-sent"})
    except Exception as exc:
        events.append({"timestampUtc": utc_now(), "event": "host-qmp-quit-error", "detail": str(exc)})


def interactive_qmp(qmp: QmpClient, process: subprocess.Popen, screens: pathlib.Path,
                    seconds: int, events: list[dict]) -> None:
    print("Interactive QMP commands: key <keys> | hmp <command> | shot <name> | status | shutdown-status | quit-host", flush=True)
    commands: queue.Queue[str | None] = queue.Queue()

    def read_commands() -> None:
        while True:
            try:
                commands.put(input("s22r33-qmp> "))
            except EOFError:
                commands.put(None)
                return

    threading.Thread(target=read_commands, daemon=True).start()
    deadline = time.monotonic() + seconds
    while process.poll() is None and time.monotonic() < deadline:
        try:
            line = commands.get(timeout=0.5)
        except queue.Empty:
            continue
        if line is None:
            events.append({"timestampUtc": utc_now(), "event": "interactive-input-closed"})
            return
        line = line.strip()
        if not line:
            continue
        parts = line.split()
        try:
            if parts[0] == "key" and len(parts) >= 2:
                print(qmp.hmp("sendkey " + " ".join(parts[1:])), flush=True)
                events.append({"timestampUtc": utc_now(), "event": "qmp-key", "keys": parts[1:]})
            elif parts[0] == "hmp" and len(parts) >= 2:
                print(qmp.hmp(line.partition(" ")[2]), flush=True)
                events.append({"timestampUtc": utc_now(), "event": "qmp-hmp", "command": line.partition(" ")[2]})
            elif parts[0] == "shot" and len(parts) == 2:
                path = capture_screenshot(qmp, screens, parts[1])
                print(path, flush=True)
                events.append({"timestampUtc": utc_now(), "event": "screenshot", "path": str(path)})
            elif parts[0] in ("status", "shutdown-status"):
                status = qmp.command("query-status")
                print(json.dumps(status, indent=2), flush=True)
                events.append({"timestampUtc": utc_now(), "event": parts[0], "status": status})
            elif parts[0] == "quit-host":
                safe_host_quit(qmp, events)
                return
            else:
                print("unknown command", flush=True)
        except Exception as exc:
            print(f"command failed: {exc}", flush=True)
            events.append({"timestampUtc": utc_now(), "event": "interactive-command-failed",
                           "command": line, "detail": str(exc)})
    events.append({"timestampUtc": utc_now(), "event": "desktop-window-expired"})
    safe_host_quit(qmp, events)


def main() -> int:
    args = parse_args()
    run_dir = run_directory_from_args(args)
    output = run_dir / "output"
    screens = output / "screenshots"
    screens.mkdir(parents=True)
    transcript = (output / "qmp-transcript.jsonl").open("w", encoding="utf-8", newline="\n")
    summary = {"runId": run_dir.name, "startedUtc": utc_now(), "state": "Preflight",
               "evidenceDirectory": str(run_dir), "events": [], "failure": None,
               "guestShutdownObserved": False}
    qmp: QmpClient | None = None
    qac_process: subprocess.Popen | None = None
    qac_stdout_file = None
    qac_stderr_file = None
    exit_code = 1
    try:
        qac = args.qac_cli.resolve(strict=True)
        qemu = args.qemu.resolve(strict=True)
        firmware = args.firmware.resolve(strict=True)
        iso = args.iso.resolve(strict=True)
        accepted_data = args.accepted_data.resolve(strict=True)
        require(qac.name.casefold() in {"guidexos.qac.cli.exe", "qac.exe"},
                f"QAC CLI must be the existing apphost executable: {qac}")
        require(qemu.name.casefold().startswith("qemu-system-") and qemu.suffix.casefold() == ".exe",
                f"QEMU executable is not a direct qemu-system child: {qemu}")
        preflight = qac_preflight(qac, run_dir, output)
        summary["qacPreflight"] = preflight

        iso_hash = sha256(iso)
        firmware_hash = sha256(firmware)
        require(iso_hash.casefold() == EXPECTED_ISO_SHA256,
                f"S22R33 diagnostic ISO SHA-256 mismatch: {iso_hash}")
        require(firmware_hash.casefold() == EXPECTED_FIRMWARE_SHA256,
                f"UEFI code firmware SHA-256 differs from accepted S22R31 host firmware: {firmware_hash}")
        data_path = run_dir / "user-data-disposable.img"
        data = copy_and_check_data(accepted_data, data_path)
        summary.update({"isoPath": str(iso), "isoSha256": iso_hash,
                        "qacCli": str(qac), "qemuExecutable": str(qemu),
                        "qemuExecutableSha256": sha256(qemu), "firmwarePath": str(firmware),
                        "firmwareSha256": firmware_hash, "acceptedData": data,
                        "cpuCountRequested": 1, "qacProject": "guideXOSServer",
                        "qacMode": "acceptance"})
        write_json(run_dir / "manifest-preflight.json", summary)

        port = bind_ephemeral_loopback_port()
        qemu_name = "guideXOS-S22R33-ISOLATION-DIAGNOSTIC"
        serial = output / "serial.log"
        qemu_debug = output / "qemu-debug.log"
        qemu_arguments = [
            "-machine", "pc,accel=whpx", "-smp", "1,maxcpus=1", "-m", "2048M",
            "-vga", "std", "-display", "none",
            "-drive", f"if=pflash,format=raw,readonly=on,file={firmware}",
            "-drive", f"if=none,id=releasecdrom,file={iso},media=cdrom,readonly=on,format=raw",
            "-device", "ide-cd,drive=releasecdrom,bootindex=1",
            "-drive", f"if=none,id=userdata,file={data_path},format=raw,cache=writeback",
            "-device", "ide-hd,drive=userdata,serial=GXOS-DATA-V1",
            "-boot", "order=d", "-net", "none",
            "-serial", f"file:{serial}", "-D", str(qemu_debug),
            "-d", "guest_errors,cpu_reset", "-rtc", "base=utc,clock=host",
            "-no-reboot", "-no-shutdown", "-monitor", "none",
            "-qmp", f"tcp:127.0.0.1:{port},server=on,wait=off",
            "-name", qemu_name, "-S",
        ]
        command = [str(qac), "run", "--project", "guideXOSServer", "--mode", "acceptance",
                   "--", str(qemu)] + qemu_arguments
        (output / "qac-run-command.json").write_text(json.dumps(command, indent=2) + "\n", encoding="utf-8")
        qac_stdout_file = (output / "qac-run.stdout.log").open("wb")
        qac_stderr_file = (output / "qac-run.stderr.log").open("wb")
        flags = getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0)
        qac_process = subprocess.Popen(command, cwd=str(REPO), stdout=qac_stdout_file,
                                       stderr=qac_stderr_file, creationflags=flags)
        summary["qacProcessId"] = qac_process.pid
        summary["qacProjectRoot"] = str(REPO)
        summary["qmpPort"] = port
        summary["state"] = "QACManagedGuestStarting"
        summary["events"].append({"timestampUtc": utc_now(), "event": "qac-managed-run-started",
                                  "qacPid": qac_process.pid, "command": command})

        qmp = connect_qmp(port, qac_process, output / "qac-run.stderr.log", 50, transcript)
        qmp.command("qmp_capabilities")
        name_info = qmp.command("query-name")
        version_info = qmp.command("query-version")
        initial_status = qmp.command("query-status")
        cpus = qmp.command("query-cpus-fast")
        blocks = qmp.command("query-block")
        write_json(output / "qmp-query-block.json", blocks)
        write_json(output / "qmp-query-cpus-fast.json", cpus)
        require(name_info and name_info.get("name") == qemu_name,
                f"QMP connected to an unexpected QEMU instance: {name_info}")
        require(initial_status and not initial_status.get("running"),
                f"QEMU did not remain paused for admission verification: {initial_status}")
        require(len(cpus) == 1, f"QMP reports {len(cpus)} CPUs, expected exactly one")
        iso_block = next((item.get("inserted", {}) for item in blocks
                          if normalize_path(str(iso)) == normalize_path(str(item.get("inserted", {}).get("file", "")))), None)
        data_block = next((item.get("inserted", {}) for item in blocks
                           if normalize_path(str(data_path)) == normalize_path(str(item.get("inserted", {}).get("file", "")))), None)
        require(iso_block is not None, "QMP block inventory omits the exact S22R33 ISO")
        require(data_block is not None, "QMP block inventory omits the fresh disposable user-data image")
        require(iso_block is not None and iso_block.get("ro") is True,
                f"QMP did not confirm the ISO as read-only: {iso_block}")
        active_status = capture_qac(qac, "status", run_dir, output, "qac-active-status")
        active_list = capture_qac(qac, "list", run_dir, output, "qac-active-list")
        active_queue = capture_qac(qac, "queue", run_dir, output, "qac-active-queue")
        require(re.search(r"Managed sessions: 1;", active_status) is not None and
                "QEMU processes: 1 (0 foreign)" in active_status,
                f"QAC did not confirm this as its sole managed QEMU session: {active_status.strip()}")
        require("QEMU PID" in active_list and str(qemu).casefold() in active_list.casefold() and
                "guideXOSServer | acceptance" in active_list,
                f"QAC census did not identify the managed QEMU executable: {active_list.strip()}")
        summary["qacActive"] = {"status": active_status, "reservations": active_list,
                                "queue": active_queue}
        summary["qmpAdmission"] = {"name": name_info, "version": version_info,
                                   "status": initial_status, "cpuCount": len(cpus),
                                   "blocks": blocks}
        summary["events"].append({"timestampUtc": utc_now(), "event": "paused-qmp-admission-passed"})
        write_json(run_dir / "manifest-preflight.json", summary)

        qmp.command("cont")
        summary["state"] = "GuestRunning"
        summary["events"].append({"timestampUtc": utc_now(), "event": "guest-resumed"})
        deadline = time.monotonic() + min(600, max(30, args.max_runtime_seconds))
        acceptance = None
        while time.monotonic() < deadline:
            text = serial_text(serial)
            for marker in FAILURE_MARKERS:
                if marker.casefold() in marker_text(text).casefold():
                    raise RuntimeError(f"guest failure marker observed: {marker}")
            if "[S22R33] status=PASS fault=#PF cancellation=kernel-owned" in marker_text(text):
                acceptance = collect_markers(text)
                break
            if qac_process.poll() is not None:
                raise RuntimeError(f"QAC-managed QEMU exited before guest acceptance: {qac_process.returncode}")
            time.sleep(0.2)
        require(acceptance is not None, "bounded guest runtime expired before S22R33 fault, cancellation and result-42 acceptance")
        summary["guestAcceptance"] = acceptance
        summary["state"] = "GuestIsolationAccepted"
        summary["events"].append({"timestampUtc": utc_now(), "event": "s22r33-fault-cancellation-and-result-42-passed"})
        try:
            capture_screenshot(qmp, screens, "desktop-after-s22r33")
            summary["events"].append({"timestampUtc": utc_now(), "event": "desktop-screenshot-captured",
                                      "path": str(screens / "desktop-after-s22r33.ppm")})
        except Exception as exc:
            summary["events"].append({"timestampUtc": utc_now(), "event": "desktop-screenshot-failed",
                                      "detail": str(exc)})
        write_json(run_dir / "execution-summary.json", summary)

        interactive_qmp(qmp, qac_process, screens, max(0, args.desktop_seconds), summary["events"])
        summary["shutdownSerialObserved"] = "[SHUTDOWN] final reason=system-shutdown exitCode=0 caller=desktop expected=1" in marker_text(serial_text(serial))
        summary["guestShutdownObserved"] = summary["shutdownSerialObserved"] or any(
            event.get("event") == "SHUTDOWN" and event.get("data", {}).get("guest") is True
            for event in qmp.events)
        summary["qmpEvents"] = qmp.events
        summary["serialOutputBytes"] = len(serial_text(serial).encode("utf-8", errors="replace"))
        summary["state"] = "GuestAcceptedAndCleanedUp"
        exit_code = 0
    except Exception as exc:
        summary["failure"] = str(exc)
        summary["state"] = "FailedOrIncomplete"
        print(f"S22R33 runner: {exc}", file=sys.stderr, flush=True)
    finally:
        if qac_process is not None and qac_process.poll() is None:
            host_quit_already_sent = any(event.get("event") == "host-qmp-quit-sent" for event in summary["events"])
            if qmp is not None and not host_quit_already_sent:
                safe_host_quit(qmp, summary["events"])
            elif qmp is None:
                try:
                    qac_process.send_signal(signal.CTRL_BREAK_EVENT)
                    summary["events"].append({"timestampUtc": utc_now(), "event": "qac-managed-cancel-sent"})
                except (AttributeError, OSError, ValueError) as exc:
                    summary["events"].append({"timestampUtc": utc_now(), "event": "qac-managed-cancel-error",
                                              "detail": str(exc)})
            try:
                qac_process.wait(timeout=40)
            except subprocess.TimeoutExpired:
                summary["qacProcessStillAlive"] = True
        if qac_process is not None:
            summary["qacExitCode"] = qac_process.poll()
        if qmp is not None:
            summary["qmpEvents"] = qmp.events
            summary["shutdownSerialObserved"] = "[SHUTDOWN] final reason=system-shutdown exitCode=0 caller=desktop expected=1" in marker_text(serial_text(output / "serial.log"))
            summary["guestShutdownObserved"] = summary["shutdownSerialObserved"] or any(
                event.get("event") == "SHUTDOWN" and event.get("data", {}).get("guest") is True
                for event in qmp.events)
            qmp.close()
        transcript.close()
        if qac_stdout_file is not None:
            qac_stdout_file.close()
        if qac_stderr_file is not None:
            qac_stderr_file.close()
        data_copy = run_dir / "user-data-disposable.img"
        if data_copy.exists():
            summary.setdefault("acceptedData", {})["copySha256AfterGuest"] = sha256(data_copy)
        source = args.accepted_data
        if source.is_file():
            summary.setdefault("acceptedData", {})["sourceSha256AfterGuest"] = sha256(source)
            summary["acceptedData"]["sourceUnchanged"] = (
                summary["acceptedData"].get("sourceSha256Before") == summary["acceptedData"].get("sourceSha256AfterGuest"))
        if data_copy.exists() and source.is_file():
            try:
                original_files = fat_inventory(source)
                copied_files = fat_inventory(data_copy)
                summary["storageReadback"] = {
                    "method": "PyFatFS read-only inventory after QEMU exit",
                    "source": original_files,
                    "disposableCopy": copied_files,
                    "contentAndPathMatch": original_files == copied_files,
                }
            except Exception as exc:
                summary["storageReadback"] = {"method": "PyFatFS read-only inventory",
                                              "available": False, "detail": str(exc)}
        try:
            final_cli = args.qac_cli.resolve(strict=True)
            final_status = capture_qac(final_cli, "status", run_dir, output, "qac-final-status")
            final_list = capture_qac(final_cli, "list", run_dir, output, "qac-final-list")
            final_queue = capture_qac(final_cli, "queue", run_dir, output, "qac-final-queue")
            stderr_log = output / "qac-run.stderr.log"
            stderr_text = stderr_log.read_text(encoding="utf-8", errors="replace") if stderr_log.exists() else ""
            reservation_match = re.search(r"QAC reservation requested: id=([0-9a-f-]+)", stderr_text, re.IGNORECASE)
            reservation_id = reservation_match.group(1) if reservation_match else None
            summary["qacReservationId"] = reservation_id
            summary["qacFinal"] = {"status": final_status, "reservations": final_list, "queue": final_queue}
            own_reservation_absent = reservation_id is None or reservation_id.casefold() not in final_list.casefold()
            summary["qacReleasedCleanly"] = (
                qac_process is None or
                (qac_process.poll() is not None and qac_process.returncode == 0 and
                 reservation_id is not None and own_reservation_absent and
                 "Coordinator: Online" in final_status))
        except Exception as exc:
            summary["qacReleasedCleanly"] = False
            summary["qacFinalError"] = str(exc)
            if exit_code == 0:
                exit_code = 1
        summary["finishedUtc"] = utc_now()
        summary["guestShutdownObserved"] = bool(summary.get("guestShutdownObserved"))
        write_json(run_dir / "execution-summary.json", summary)
        print(f"S22R33 evidence: {run_dir}", flush=True)
        print(f"S22R32 state: {summary['state']}; guest shutdown observed: {summary['guestShutdownObserved']}; "
              f"QAC clean release: {summary.get('qacReleasedCleanly', False)}", flush=True)
    return exit_code


if __name__ == "__main__":
    sys.exit(main())
