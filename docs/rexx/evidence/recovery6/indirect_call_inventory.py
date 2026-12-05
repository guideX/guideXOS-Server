import json
import re
import subprocess
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path.cwd()
REC5 = "4b1cff4b5f89fb085e245dfa32165cd6182ae22c"
RECOVERY4_DIR = ROOT / "docs/rexx/evidence/recovery4/stack-usage"
RECOVERY5_DIR = ROOT / "docs/rexx/evidence/recovery5/stack-usage"
INTEGRATION = RECOVERY5_DIR / "integration"
SOURCE_REXX = RECOVERY5_DIR / "source-rexx-support"
EDGE = re.compile(r'edge:\s*\{\s*sourcename:\s*"([^"]+)"\s+targetname:\s*"__indirect_call"\s+label:\s*"([^"]+)"\s*\}')
def parse_files(directory):
    result=[]
    if not directory.exists():
        return result
    for path in sorted(directory.rglob("*.ci")):
        text=path.read_text(encoding="utf-8",errors="replace")
        for idx,line in enumerate(text.splitlines(),1):
            m=EDGE.search(line)
            if not m:
                continue
            source_name,label=m.groups()
            loc=re.search(r'([^/\\:]+):(\d+):(\d+)$',label)
            result.append({"graph_file":path.name,"graph_line":idx,"source_name":source_name,"target":"__indirect_call",
                           "label":label,"source_file":loc.group(1) if loc else None,
                           "source_line_number":int(loc.group(2)) if loc else None,
                           "source_column":int(loc.group(3)) if loc else None})
    return result

def baseline_source(file_name):
    rel = ("kernel/shell/" + file_name) if file_name == "rexx_private_stack.cpp" else file_name
    proc=subprocess.run(["git","show",f"{REC5}:{rel}"],cwd=ROOT,text=True,capture_output=True)
    if proc.returncode != 0:
        return None,rel
    return proc.stdout.splitlines(),rel

integration_records=parse_files(INTEGRATION)
source_cache={}
site_groups=defaultdict(list)
for rec in integration_records:
    fn=rec["source_file"]
    if fn and fn not in source_cache:
        source_cache[fn]=baseline_source(fn)
    content,rel=source_cache.get(fn,(None,None))
    number=rec["source_line_number"]
    if content and number and 1 <= number <= len(content):
        rec["source_path_at_rec5"]=rel
        rec["source_expression_line"]=content[number-1].rstrip()
        rec["source_context"]={"before":content[number-2].rstrip() if number>1 else "",
                               "at":content[number-1].rstrip(),
                               "after":content[number].rstrip() if number<len(content) else ""}
    else:
        rec["source_path_at_rec5"]=rel
        rec["source_expression_line"]=None
        rec["source_context"]=None
    key=(rec["source_file"],rec["source_line_number"],rec["source_column"])
    site_groups[key].append(rec)

r4_records=parse_files(RECOVERY4_DIR)
r5_source_records=parse_files(SOURCE_REXX)
r5_integration_records=parse_files(INTEGRATION)
r4_rexx=[r for r in r4_records if r["graph_file"].startswith("rexx_")]
r4_nonrexx=[r for r in r4_records if not r["graph_file"].startswith("rexx_")]
per_unit=Counter(Path(r["graph_file"]).stem for r in integration_records)
per_unit_r4=Counter(Path(r["graph_file"]).stem for r in r4_records)
inventory={
 "schema":"guidexos.rexx.recovery6.indirect-call-inventory.v1",
 "report_baseline_commit":REC5,
 "datasets":{
  "recovery4_all_preserved_ci":{"records":len(r4_records),"by_graph":dict(sorted(per_unit_r4.items())),
     "rexx_translation_unit_records":len(r4_rexx),"non_rexx_translation_unit_records":len(r4_nonrexx),
     "non_rexx_files":sorted({r["graph_file"] for r in r4_nonrexx})},
  "recovery5_original_rexx_support_ci":{"records":len(r5_source_records),
     "by_graph":dict(sorted(Counter(Path(r["graph_file"]).stem for r in r5_source_records).items()))},
  "recovery5_integration_ci":{"records":len(r5_integration_records),
     "unique_source_locations":len(site_groups),"repeated_graph_records":len(r5_integration_records)-len(site_groups),
     "by_graph":dict(sorted(per_unit.items()))}
 },
 "interpretation":{
  "recovery4_documented_records":44,
  "recovery4_raw_preserved_records":len(r4_records),
  "recovery4_raw_rexx_only_records":len(r4_rexx),
  "undocumented_or_unpreserved_vs_documented":44-len(r4_records),
  "recovery4_documented_minus_recovery5_integration":44-len(r5_integration_records),
  "recovery5_integration_vs_original_c_source":len(r5_integration_records)-len(r5_source_records),
  "source_snapshots":"RECOVERY5 docs identify rexx_builtin.c, rexx_cli.c, and rexx_cli.h as differing. Their raw C edge count remains 36; integration adds one C++ private-stack translation-unit edge."
 },
 "records":integration_records,
 "unique_sites":[{"source_file":key[0],"line":key[1],"column":key[2],
                  "source_expression_line":records[0]["source_expression_line"],
                  "record_count":len(records),"records":records}
                 for key,records in sorted(site_groups.items(),key=lambda item:(item[0][0] or "",item[0][1] or 0,item[0][2] or 0))]
}
out=ROOT/"docs/rexx/evidence/recovery6/indirect-call-inventory.json"
out.write_text(json.dumps(inventory,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
print(json.dumps({"output":str(out),"datasets":inventory["datasets"],"r4_nonrexx_files":inventory["datasets"]["recovery4_all_preserved_ci"]["non_rexx_files"],
                  "sites_without_source":sum(x["source_expression_line"] is None for x in inventory["records"])},indent=2))
