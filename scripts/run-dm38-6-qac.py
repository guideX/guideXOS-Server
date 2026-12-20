"""Run private DM38-6 guest regressions through QAC. No host disks are attached."""
import json
import shutil
import socket
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = Path(r"E:\CodexArtifacts\guideXOSServer_DiskManagerImprovements\out\dm38\dm38-6-dma-safety")
OLD = OUT.parent / "dm38-5-modern-input" / "package"
QAC = Path(r"D:\dev\QAC\src\GuideXOS.QAC.Cli\bin\Debug\net10.0-windows\GuideXOS.QAC.Cli.exe")
QEMU = Path(r"C:\Program Files\qemu\qemu-system-x86_64.exe")
OVMF = OUT.parent / "dm38-4-physical-storage-isolation" / "qemu-smoke" / "OVMF.fd"
FIXTURE = OVMF.parent / "scenario-b-final-usb-bot-target.img"


def cli(*args):
    return subprocess.run([str(QAC), *args], check=True, capture_output=True, text=True).stdout


def clear(folder, label):
    status, listing, queue = cli("status"), cli("list"), cli("queue")
    (folder / (label + ".txt")).write_text(status + listing + queue, encoding="utf-8")
    return ("QEMU processes: 0 (0 foreign)" in status and "Reservations: 0" in listing
            and "Managed sessions: 0" in listing and "Queued reservations: 0" in queue
            and "blocked: 0" in status)


def run(mode):
    attempt = 1
    folder = OUT / ("qac-" + mode + f"-{attempt:02}")
    while folder.exists():
        attempt += 1
        folder = OUT / ("qac-" + mode + f"-{attempt:02}")
    folder.mkdir(exist_ok=False)
    if not clear(folder, "preflight"):
        raise RuntimeError("QAC is occupied or unhealthy")
    esp = folder / "private-esp"
    shutil.copytree(OLD / ("physical-esp" if mode == "recon" else "normal-esp"), esp)
    shutil.copy2(ROOT / "kernel/build/dm38-6/bin/kernel.elf", esp / "kernel.elf")
    loader = OUT / ("uefi-recon" if mode == "recon" else "uefi-normal") / "bin/guideXOSBootLoader.exe"
    shutil.copy2(loader, esp / "EFI/BOOT/BOOTX64.EFI")
    (esp / "build-identity.txt").write_text("package=DM38-6-private-guest\n", encoding="ascii")
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    args = ["-machine", "pc,accel=tcg,usb=off" if mode == "recon" else "pc,accel=tcg,usb=on",
            "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF}",
            "-drive", f"file=fat:rw:{esp},format=raw,if=ide,index=0"]
    if mode == "recon":
        args += ["-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0",
                 "-device", "usb-mouse,bus=xhci.0"]
    else:
        media = folder / "private-usb.img"
        shutil.copy2(FIXTURE, media)
        args += ["-drive", f"if=none,id=usbtest,format=raw,readonly=on,file={media}",
                 "-device", "usb-storage,drive=usbtest,removable=on"]
    args += ["-m", "1024M", "-vga", "std", "-display", "none", "-serial",
             f"file:{folder / 'serial.log'}", "-qmp", f"tcp:127.0.0.1:{port},server=on,wait=off",
             "-no-reboot"]
    cmd = [str(QAC), "run", "--project", "guideXOSServer", "--mode", "acceptance", "--", str(QEMU), *args]
    (folder / "command.json").write_text(json.dumps(cmd, indent=2), encoding="utf-8")
    markers = ["[KERNEL] guideXOS kernel_main entered", "Entering main loop", "[NAVIGATOR-SMOKE] result=PASS"]
    markers += (["controller-discovery=QUARANTINED", "type=xHCI", "dma=blocked init=not-attempted",
                 "[STORAGE-BOOT] transport startup skipped", "[STORAGE-BOOT] automatic persistent mount skipped"]
                if mode == "recon" else ["controller-discovery=enabled", "USB Mass Storage devices:"])
    found = False
    with (folder / "qac.stdout.log").open("wb") as stdout, (folder / "qac.stderr.log").open("wb") as stderr:
        proc = subprocess.Popen(cmd, stdout=stdout, stderr=stderr)
        sock = None
        try:
            deadline = time.monotonic() + 150
            while time.monotonic() < deadline and proc.poll() is None:
                if sock is None:
                    try:
                        sock = socket.create_connection(("127.0.0.1", port), 1)
                        sock.settimeout(5)
                        stream = sock.makefile("rwb", buffering=0)
                        stream.readline()
                        sock.sendall(b'{"execute":"qmp_capabilities"}\r\n')
                        response = json.loads(stream.readline())
                        if "return" not in response:
                            raise RuntimeError(f"QMP negotiation failed: {response}")
                    except OSError:
                        continue
                serial = folder / "serial.log"
                if serial.exists():
                    log = serial.read_text(encoding="utf-8", errors="replace")
                    found = all(m in log for m in markers)
                    if found:
                        break
                time.sleep(.5)
        finally:
            if sock is not None:
                try:
                    sock.sendall(b'{"execute":"quit"}\r\n')
                    responses = []
                    while True:
                        line = stream.readline()
                        if not line:
                            break
                        response = json.loads(line)
                        responses.append(response)
                        if "return" in response or "error" in response:
                            break
                    (folder / "qmp-shutdown.json").write_text(json.dumps(responses, indent=2), encoding="utf-8")
                finally:
                    stream.close()
                    sock.close()
            proc.wait(timeout=45)
    post = clear(folder, "postflight")
    report = {"mode": mode, "markersFound": found, "qacExit": proc.returncode, "postflightClear": post,
              "physicalDmaQualified": False}
    (folder / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps(report), flush=True)
    return found and proc.returncode == 0 and post


if __name__ == "__main__":
    if not run("recon") or not run("normal"):
        raise SystemExit(1)
