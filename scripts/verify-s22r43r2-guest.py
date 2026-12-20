"""Verify the final ISO and both managed guest accounting and security logs."""
import argparse
import hashlib
import json
from pathlib import Path
import re

def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()

def main():
    p=argparse.ArgumentParser()
    p.add_argument("root", type=Path)
    a=p.parse_args()
    iso=a.root/"final-image-v2/S22R43R2-SECURITY-NOT-PUBLIC.iso"
    digest=sha(iso)
    report={"isoSha256":digest,"profiles":{}}
    for profile in ("fxsave","xsave"):
        folder=a.root/(profile+"-v2")
        summary=json.loads((folder/"summary.json").read_text())
        assert summary["isoSha256"]==digest
        assert summary["outcome"]=="SCENARIOS_COMPLETED", summary.get("failure")
        assert summary["reservationReleased"] and summary["qacExitCode"]==0
        assert summary["sourceDataUnchanged"] and summary["liveChildIdentity"]
        serial=(folder/"serial.log").read_text(errors="replace")
        assert "xstate-format="+profile.upper() in serial
        assert "[S22R43R2-SECURITY] fixture=PASS" in serial
        assert "[S22R43R2-SECURITY] fixture=FAIL" not in serial
        assert "[S22R43R2-SECURITY] unexpected-denial=FAIL" not in serial
        steps=re.findall(r"\[S22R43R2-SECURITY\] step=([0-9A-F]+) result=([0-9A-F]+) windows-unchanged=1 CPL=3",serial)
        assert [int(x,16) for x,_ in steps]==list(range(6)),steps
        assert [int(x,16) for _,x in steps]==[2**64-1,2**64-1,2**64-9,2**64-1,2**64-1,2**64-9]
        accounts=[]
        for label,fields in re.findall(r"\[S22R43R2-ACCOUNT\] (baseline|reaped) ([^\r\n]+)",serial):
            accounts.append({"phase":label,**{k:int(v,16) for k,v in re.findall(r"(\w+)=([0-9A-F]+)",fields)}})
        assert accounts and accounts[0]["phase"]=="baseline"
        baseline={k:v for k,v in accounts[0].items() if k!="phase"}
        restored=[r for r in accounts if r["phase"]=="reaped" and
                  {k:v for k,v in r.items() if k!="phase"}==baseline]
        assert len(restored)>=7, len(restored)
        assert "[S22R43R2-ACCOUNT] baseline-restored=FAIL" not in serial
        assert serial.count("[S22R43R2-ACCOUNT] baseline-restored=PASS")>=7
        assert serial.count("[S22R42] window-created=PASS") >= 2
        assert any(r.get("processes",0)==1 and r.get("surfaces",0)==1 for r in accounts)
        assert all(summary["gates"].get(k) for k in
                   ("guestSecurity","ownerContinues","boundedCycles","keyboardCounter","mouseCounter",
                    "movement","exposureFocus","titlebarCancellation","faultCleanup","closeRelaunch","legacyFocus"))
        report["profiles"][profile]={"reservation":summary["reservationInspection"]["id"],
            "cleanup":"released","securitySteps":steps,"baseline":baseline,
            "accounting":accounts,"gates":summary["gates"]}
    print(json.dumps(report,indent=2))

if __name__=="__main__":
    main()
