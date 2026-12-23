import hashlib,json,sys,math
from pyfatfs.PyFatFS import PyFatFS
from pathlib import Path
p=Path(sys.argv[1]); expected=bytes.fromhex(sys.argv[2]); out=Path(sys.argv[3])
fs=PyFatFS(str(p),read_only=True)
try:
 b=fs.fs.bpb_header; sector=b['BPB_BytsPerSec']; fatbytes=b['BPB_FATSz32']*sector
 with p.open('rb') as f:
  f.seek(b['BPB_RsvdSecCnt']*sector)
  copies=[f.read(fatbytes) for _ in range(b['BPB_NumFATs'])]
 assert len(copies)==2 and copies[0]==copies[1], 'FAT copies differ'
 clusterbytes=sector*b['BPB_SecPerClus']; used={}; entries=[]
 def chain(c,name,size=None):
  assert c>=2 and c<len(fs.fs.fat), (name,c)
  seq=list(fs.fs.get_cluster_chain(c))
  assert seq and len(seq)==len(set(seq)),name
  if size is not None: assert len(seq)*clusterbytes>=size,name
  for x in seq:
   assert x not in used,(name,used.get(x),x)
   used[x]=name
  return seq
 def walk(d,path,cluster):
  chain(cluster,path)
  dirs,files,_=d.get_entries()
  for e in dirs+files:
   n=e.get_short_name()
   if n in ('.','..'):continue
   name=path.rstrip('/')+'/'+n; c=e.get_cluster(); size=e.get_size()
   entries.append(dict(path=name,cluster=c,size=size,directory=e.is_directory()))
   if e.is_directory(): walk(e,name,c)
   elif c: chain(c,name,size)
   else: assert size==0,name
 walk(fs.fs.root_dir,'/',b['BPB_RootClus'])
 allocated={i for i,v in enumerate(fs.fs.fat) if i>=2 and (v&0x0fffffff)!=0}
 assert allocated==set(used),('unreferenced',sorted(allocated-set(used))[:20], 'missing',sorted(set(used)-allocated)[:20])
 data=fs.readbytes('/NOTE.TXT');assert data==expected,(data,expected)
 assert not fs.exists('/NOTE.NEW') and not fs.exists('/NOTE.BAK'), 'staging files remain'
 report=dict(image=str(p),readOnly=True,fatCopiesEqual=True,clusterChainsValid=True,
             allocatedClusters=len(used),entries=entries,documentPath='/NOTE.TXT',
             documentBytes=len(data),documentHex=data.hex(),documentSha256=hashlib.sha256(data).hexdigest())
finally:fs.close()
out.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report))
