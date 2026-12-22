#!/usr/bin/env python3
"""Run the staged SECURITY3H-2 candidate through exclusive QAC admission."""
from __future__ import annotations
import ctypes
from ctypes import wintypes
import hashlib, json, os, re, shutil, socket, struct, subprocess, sys, time, uuid
from pathlib import Path
from datetime import datetime, timezone
ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / "out/validation/security3h2"
QAC = Path(os.environ.get("GUIDEXOS_QAC_CLI", r"D:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe"))
QEMU = Path(r"C:\Program Files\qemu\qemu-system-x86_64.exe")
CODE = Path(r"C:\Program Files\qemu\share\edk2-x86_64-code.fd")
PORT = 0
K32 = ctypes.WinDLL("kernel32", use_last_error=True)
ADV = ctypes.WinDLL("advapi32", use_last_error=True)
K32.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
K32.OpenProcess.restype = wintypes.HANDLE
class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [("dwSize", wintypes.DWORD), ("cntUsage", wintypes.DWORD),
                ("th32ProcessID", wintypes.DWORD), ("th32DefaultHeapID", ctypes.c_size_t),
                ("th32ModuleID", wintypes.DWORD), ("cntThreads", wintypes.DWORD),
                ("th32ParentProcessID", wintypes.DWORD), ("pcPriClassBase", wintypes.LONG),
                ("dwFlags", wintypes.DWORD), ("szExeFile", wintypes.WCHAR * 260)]
K32.Process32FirstW.argtypes = [wintypes.HANDLE, ctypes.POINTER(PROCESSENTRY32W)]
K32.Process32NextW.argtypes = [wintypes.HANDLE, ctypes.POINTER(PROCESSENTRY32W)]
K32.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD)]
ADV.OpenProcessToken.argtypes = [wintypes.HANDLE, wintypes.DWORD, ctypes.POINTER(wintypes.HANDLE)]
ADV.GetTokenInformation.argtypes = [wintypes.HANDLE, ctypes.c_int, wintypes.LPVOID, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD)]
ADV.LookupAccountSidW.argtypes = [wintypes.LPCWSTR, wintypes.LPVOID, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD), wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD), ctypes.POINTER(wintypes.DWORD)]

def log(msg):
    print(f"[{datetime.now(timezone.utc).isoformat()}] {msg}", flush=True)

def sha(path):
    h = hashlib.sha256()
    with Path(path).open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()

def tree(root):
    files = [p for p in Path(root).rglob("*") if p.is_file()]
    rows = []
    for p in sorted(files, key=lambda x: x.relative_to(root).as_posix().casefold()):
        rows.append(f"{p.relative_to(root).as_posix()}\t{p.stat().st_size}\t{sha(p)}")
    return hashlib.sha256("\n".join(rows).encode()).hexdigest(), len(files)

def processes():
    snap = K32.CreateToolhelp32Snapshot(2, 0)
    if not snap or snap == ctypes.c_void_p(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    out = {}
    try:
        e = PROCESSENTRY32W(); e.dwSize = ctypes.sizeof(e)
        ok = K32.Process32FirstW(snap, ctypes.byref(e))
        while ok:
            out[int(e.th32ProcessID)] = {"pid": int(e.th32ProcessID), "parentPid": int(e.th32ParentProcessID), "name": str(e.szExeFile)}
            ok = K32.Process32NextW(snap, ctypes.byref(e))
    finally:
        K32.CloseHandle(snap)
    return out

def proc(pid, table=None):
    table = table or processes()
    if pid not in table:
        return None
    h = K32.OpenProcess(0x1000, False, pid)
    if not h:
        return None
    try:
        buf = ctypes.create_unicode_buffer(2048); n = wintypes.DWORD(len(buf))
        image = K32.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(n)) and buf.value or None
        token = wintypes.HANDLE(); user = None
        if ADV.OpenProcessToken(h, 8, ctypes.byref(token)):
            try:
                need = wintypes.DWORD(0); ADV.GetTokenInformation(token, 1, None, 0, ctypes.byref(need))
                storage = ctypes.create_string_buffer(need.value)
                if need.value and ADV.GetTokenInformation(token, 1, storage, need, ctypes.byref(need)):
                    sid = ctypes.cast(storage, ctypes.POINTER(ctypes.c_void_p))[0]
                    nl = wintypes.DWORD(0); dl = wintypes.DWORD(0); use = wintypes.DWORD(0)
                    ADV.LookupAccountSidW(None, sid, None, ctypes.byref(nl), None, ctypes.byref(dl), ctypes.byref(use))
                    name = ctypes.create_unicode_buffer(nl.value + 1); domain = ctypes.create_unicode_buffer(dl.value + 1)
                    if ADV.LookupAccountSidW(None, sid, name, ctypes.byref(nl), domain, ctypes.byref(dl), ctypes.byref(use)):
                        user = (domain.value + "\\" + name.value).strip("\\")
            finally:
                K32.CloseHandle(token)
        return {**table[pid], "imagePath": image, "owner": user}
    finally:
        K32.CloseHandle(h)

def qac(args, timeout=45):
    r = subprocess.run([str(QAC), *args], capture_output=True, text=True, errors="replace", timeout=timeout,
                       creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    return {"exitCode": r.returncode, "stdout": r.stdout, "stderr": r.stderr}

def owned_row(text, owner_pid):
    row = re.compile(r"^\s*(?P<id>[a-f0-9]{32})\s+\|\s+guideXOServer\s+\|\s+acceptance\s+\|\s+(?P<state>\w+)\s+\|\s+queue\s+(?P<queue>\d+)\s+\|.*$", re.I)
    for line in text.splitlines():
        m = row.match(line)
        if not m or not re.search(rf"\(PID\s+{owner_pid}\)\s+\|\s+owner Verified", line, re.I):
            continue
        child = re.search(r"child PID\s+(\d+)", line, re.I)
        return {"id": m.group("id"), "state": m.group("state"), "queuePosition": int(m.group("queue")),
                "ownerPid": owner_pid, "childPid": int(child.group(1)) if child else 0, "line": line}
    return None

def snapshot():
    commands = {name: qac([name]) for name in ("status", "list", "queue")}
    status = commands["status"]["stdout"]; listing = commands["list"]["stdout"]; queue = commands["queue"]["stdout"]
    m = re.search(r"(?m)^PID:\s*(\d+)\s*$", status)
    manager_pid = int(m.group(1)) if m else 0
    table = processes()
    qemus = [proc(pid, table) or item for pid, item in table.items() if re.match(r"^qemu-system.*\.exe$", item["name"], re.I)]
    manager = proc(manager_pid, table) if manager_pid else None
    user = subprocess.check_output(["whoami"], text=True, timeout=5).strip()
    owner_ok = bool(manager and manager["name"].lower() == "guidexos.qac.coordinator.exe" and manager["imagePath"] and manager["owner"] and manager["owner"].casefold() == user.casefold())
    eligible = all(x["exitCode"] == 0 for x in commands.values()) and owner_ok and not qemus and (
        "Coordinator: Online" in status and "Recovery: Required" not in status and
        "QEMU processes: 0 (0 foreign)" in status and "Managed sessions: 0; queued: 0; blocked: 0" in status and
        "Reservations: 0" in listing and "Managed sessions: 0" in listing and "Queued reservations: 0" in queue)
    return {"observedAtUtc": datetime.now(timezone.utc).isoformat(), "commands": commands,
            "coordinatorPid": manager_pid, "coordinatorProcess": manager, "currentUser": user,
            "localQemuProcesses": qemus, "eligible": eligible}

def netstat_listeners(port):
    # Read the Windows TCP owner table directly. netstat can exceed its timeout
    # under load, leaving a verified guest running without supervision.
    class Row(ctypes.Structure):
        _fields_ = [(name, wintypes.DWORD) for name in
                    ("state", "localAddr", "localPort", "remoteAddr", "remotePort", "pid")]
    get_table = ctypes.WinDLL("iphlpapi", use_last_error=True).GetExtendedTcpTable
    get_table.argtypes = [wintypes.LPVOID, ctypes.POINTER(wintypes.DWORD), wintypes.BOOL,
                          wintypes.ULONG, ctypes.c_int, wintypes.ULONG]
    get_table.restype = wintypes.DWORD
    size = wintypes.DWORD(0)
    result = get_table(None, ctypes.byref(size), False, socket.AF_INET, 3, 0)
    for _ in range(3):
        if result not in (0, 122) or not size.value:
            raise RuntimeError(f"TCP owner table failed: {result}")
        table = ctypes.create_string_buffer(size.value)
        result = get_table(table, ctypes.byref(size), False, socket.AF_INET, 3, 0)
        if result == 0:
            count = ctypes.cast(table, ctypes.POINTER(wintypes.DWORD))[0]
            rows = (Row * count).from_buffer(table, ctypes.sizeof(wintypes.DWORD))
            return [int(r.pid) for r in rows if socket.ntohs(r.localPort & 0xffff) == port
                    and socket.inet_ntoa(struct.pack("<I", r.localAddr)) == "127.0.0.1"]
    raise RuntimeError(f"TCP owner table failed: {result}")

def verify_owner(reservation_id, owner_pid, child_pid):
    listing = qac(["list"])
    row = owned_row(listing["stdout"], owner_pid) if listing["exitCode"] == 0 else None
    if not row or row["id"] != reservation_id or row["state"].lower() != "running" or row["childPid"] != child_pid:
        raise RuntimeError("QAC ownership changed; refusing QMP command")
    table = processes(); child = proc(child_pid, table)
    wanted = os.path.normcase(os.path.abspath(str(QEMU)))
    if not child or child["parentPid"] != owner_pid or not child["imagePath"] or os.path.normcase(os.path.abspath(child["imagePath"])) != wanted:
        raise RuntimeError("QAC child identity changed; refusing QMP command")
    pids = netstat_listeners(PORT)
    if pids != [child_pid]:
        raise RuntimeError(f"QMP listener is not uniquely owned by the QAC QEMU child: {pids}")
    return {"reservation": row, "child": child}

class QMP:
    def __init__(self, port, transcript, verify):
        self.port=port; self.path=transcript; self.verify=verify; self.next_id=1
        self.sock=socket.create_connection(("127.0.0.1",port),timeout=30); self.sock.settimeout(30)
        self.reader=self.sock.makefile("r",encoding="utf-8",newline="\n")
        try:
            self.record("connect",{"host":"127.0.0.1","port":port})
            self.greeting=self.read()
            self.command("qmp_capabilities")
        except Exception:
            self.close()
            raise
    def record(self,direction,value):
        with self.path.open("a",encoding="utf-8") as f: f.write(json.dumps({"atUtc":datetime.now(timezone.utc).isoformat(),"direction":direction,"payload":value})+"\n")
    def read(self):
        line=self.reader.readline()
        if not line: raise RuntimeError("QMP connection closed")
        value=json.loads(line); self.record("recv",value); return value
    def command(self,name,args=None):
        self.verify(); ident=self.next_id; self.next_id+=1
        req={"execute":name,"id":ident}
        if args is not None: req["arguments"]=args
        self.record("send",req); self.sock.sendall((json.dumps(req,separators=(",",":"))+"\r\n").encode())
        while True:
            value=self.read()
            if value.get("id")==ident:
                if "error" in value: raise RuntimeError(f"QMP {name} failed: {value['error']}")
                return value.get("return")
            if "event" not in value: raise RuntimeError(f"Unexpected QMP response: {value}")
    def close(self):
        self.reader.close(); self.sock.close()


def select_qmp_port():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]

def main():
    global PORT
    manifest = json.loads((BASE / "candidate-manifest.json").read_text(encoding="utf-8"))
    esp = BASE / "candidate/ESP"
    tree_hash, count = tree(esp)
    if tree_hash != manifest["espTreeSha256"] or count != manifest["espFileCount"]:
        raise RuntimeError("Candidate ESP differs from manifest")
    for key, path in (("varsSha256", BASE / "candidate/vars.fd"), ("qemuSha256", QEMU), ("codeSha256", CODE)):
        if sha(path) != manifest[key]: raise RuntimeError(key + " differs from manifest")
    run = BASE / "runs" / (datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ") + "-" + uuid.uuid4().hex[:8])
    run.mkdir(parents=True)
    def save(name, value):
        (run / name).write_text(json.dumps(value, indent=2, default=str) + "\n", encoding="utf-8")
    first = snapshot(); save("qac-preflight.json", first)
    if not first["eligible"]:
        save("run-result.json", {"status":"QAC_DEFERRED", "admitted":False})
        print("QAC occupied; no reservation requested"); return 20
    shutil.copytree(esp, run / "ESP")
    shutil.copyfile(BASE / "candidate/vars.fd", run / "vars.fd")
    PORT = select_qmp_port()
    serial = run / "serial.log"
    args = ["-name","SECURITY3H2-Diagnostic","-machine","pc,accel=tcg","-smp","1","-m","1024M","-cpu","max",
        "-drive",f"if=pflash,format=raw,unit=0,file={CODE},readonly=on",
        "-drive",f"if=pflash,format=raw,unit=1,file={run / 'vars.fd'}",
        "-drive",f"format=raw,file=fat:rw:{run / 'ESP'}","-boot","menu=off","-display","none",
        "-monitor","none","-net","none","-serial",f"file:{serial}","-qmp",
        f"tcp:127.0.0.1:{PORT},server=on,wait=off","-no-reboot","-d","guest_errors","-D",str(run / "qemu-debug.log")]
    final = snapshot(); save("qac-final-preflight.json", final)
    if not final["eligible"]:
        save("run-result.json", {"status":"QAC_DEFERRED", "admitted":False})
        print("QAC occupied; no reservation requested"); return 20
    save("launch.json", {"sourceCommit":manifest["sourceCommit"],"arguments":args,"qemu":str(QEMU),"candidate":manifest})
    qmp = None; row = None; shutdown = False; error = None
    with (run / "qac-run.log").open("w", encoding="utf-8") as log_file:
        p = subprocess.Popen([str(QAC),"run","--project","guideXOServer","--mode","acceptance","--",str(QEMU),*args],
                             stdout=log_file, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 600
            while p.poll() is None and time.monotonic() < deadline:
                listing = qac(["list"]) if not qmp else None
                r = owned_row(listing["stdout"], p.pid) if listing else row
                if r and r["state"].lower() in ("queued","waiting","blocked"):
                    qac(["cancel",r["id"]]); raise RuntimeError("Owned request queued; cancelled")
                if r and r["state"].lower() == "running" and r["childPid"]:
                    row = r
                    if not qmp and netstat_listeners(PORT) == [r["childPid"]]:
                        verify = lambda: verify_owner(r["id"], p.pid, r["childPid"])
                        qmp = QMP(PORT, run / "qmp-transcript.jsonl", verify)
                        save("qac-owned.json", verify())
                content = serial.read_text(encoding="utf-8", errors="replace") if serial.exists() else ""
                completed = content.partition("[SECURITY3H2] fixture launch result=")[2]
                if qmp and "[KERNEL] Entering main loop" in completed and "[desktop]" in completed:
                    qmp.command("screendump", {"filename":str(run / "desktop.png"),"format":"png"})
                    qmp.command("quit"); shutdown = True; break
                time.sleep(0.75)
            if not shutdown and qmp and p.poll() is None:
                qmp.command("quit"); shutdown = True
            p.wait(timeout=30)
        except Exception as exc:
            error = str(exc)
            if not qmp and row and p.poll() is None:
                try:
                    verify = lambda: verify_owner(row["id"], p.pid, row["childPid"])
                    verify()
                    qmp = QMP(PORT, run / "qmp-transcript.jsonl", verify)
                    save("qac-owned.json", verify())
                except Exception as cleanup:
                    error += "; verified QMP reconnect failed: " + str(cleanup)
            if qmp and p.poll() is None:
                try: qmp.command("quit"); shutdown = True; p.wait(timeout=30)
                except Exception as cleanup: error += "; " + str(cleanup)
        finally:
            if qmp: qmp.close()
    content = serial.read_text(encoding="utf-8",errors="replace") if serial.exists() else ""
    markers = ["request pending negative","application acknowledgement=declined",
               "decline observed; request pending positive","application acknowledgement=accepted",
               "subsequent progress observed; monitor recovered","terminal stage=0x00000003","fixture launch result=PASS"]
    observations = {m: ("[SECURITY3H2] " + m) in content for m in markers}
    observations["schedulerSelfTest"] = "[NATIVE-SCHEDULER-SELFTEST] result=PASS" in content
    observations["serviceProgress"] = "service-progress-during-app-suspension" in content
    observations["normalStackReap"] = ("schedulerState=Completed" in content and
        "stackReleased=yes" in content and "state=Exited hasExitStatus=yes exitStatus=0x00000000" in content and
        "resourcesReleased=yes schedulerStackReaped=yes" in content)
    after_fixture = content.partition("[SECURITY3H2] fixture launch result=PASS")[2]
    observations["desktopProgress"] = "[KERNEL] Entering main loop" in after_fixture and "[desktop]" in after_fixture
    observations["orderedTransitions"] = all(
        content.find("[SECURITY3H2] " + a) < content.find("[SECURITY3H2] " + b)
        for a, b in zip(markers, markers[1:]))
    after = snapshot()
    released = qac(["inspect",row["id"]]) if row else None
    try:
        release_record = json.loads(released["stdout"]) if released and released["exitCode"] == 0 else {}
    except (ValueError, TypeError):
        release_record = {}
    qac_log = (run / "qac-run.log").read_text(encoding="utf-8", errors="replace")
    release_ok = bool(row and release_record.get("id") == row["id"] and
        release_record.get("state") == "Released" and release_record.get("processId") == row["childPid"])
    degraded = "is degraded" in qac_log.lower()
    passed = all(observations.values()) and shutdown and p.returncode == 0 and release_ok and not degraded and after["eligible"] and not error
    save("run-result.json", {"status":"PASS" if passed else "PARTIAL","reservation":row,
         "qacExit":p.returncode,"shutdown":shutdown,"observations":observations,
         "reservationFinal":released,"releaseVerified":release_ok,"qacDegradedWarning":degraded,"final":after,"error":error,
         "serialSha256":sha(serial) if serial.exists() else None})
    print(json.dumps({"run":str(run),"passed":passed,"observations":observations,"released":after["eligible"],"error":error}))
    return 0 if passed else 1

if __name__ == "__main__":
    sys.exit(main())
