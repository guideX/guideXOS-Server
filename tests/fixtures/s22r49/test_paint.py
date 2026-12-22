"""Run the pinned Paint ELF against a bounded window service in Unicorn."""
import hashlib
import json
from pathlib import Path
import struct
import sys
from unicorn import Uc, UcError, UC_ARCH_X86, UC_MODE_64, UC_HOOK_INTR, UC_ERR_READ_UNMAPPED
from unicorn.x86_const import *

image=Path(sys.argv[1]).read_bytes()
manifest=json.loads(Path(__file__).with_name("manifest.json").read_text())
assert len(image)==manifest["bytes"] and hashlib.sha256(image).hexdigest()==manifest["sha256"]
base=0x7f8000000000
phoff=struct.unpack_from("<Q",image,32)[0]
assert struct.unpack_from("<HH",image,54)==(56,2)
segments=[struct.unpack_from("<IIQQQQQQ",image,phoff+i*56) for i in range(2)]
assert [(s[0],s[1],s[3]) for s in segments]==[(1,5,base),(1,6,base+4096)]
assert all(0<s[5]<=s[6]<=4096 for s in segments)
code=image[segments[0][2]:segments[0][2]+segments[0][5]]
assert code[manifest["paint_exit"]:][:2]==bytes.fromhex("cd80")
assert code[manifest["paint_guard"]:][:2]==bytes.fromhex("f3a6")

class Windows:
 def __init__(self):
  self.slots={}
  self.sequence=0
  self.fail=False
 def create(self,owner,grant,w,h):
  if not grant:return -13
  if (w,h)!=(240,96):return -22
  if self.fail:return -5
  if any(v[0]==owner for v in self.slots.values()) or len(self.slots)>=2:return -24
  self.sequence+=1
  token=0x5757000000000000|self.sequence
  self.slots[token]=(owner,bytearray(w*h*4))
  return token
 def upload(self,owner,token,data):
  if token not in self.slots or self.slots[token][0]!=owner:return -13
  if not 20<len(data)<=512:return -22
  x,y,w,h,stride=struct.unpack_from("<IIIII",data)
  if not (w and h and x<240 and y<96 and w<=240-x and h<=96-y and
          stride%4==0 and stride>=w*4 and len(data)==20+stride*h):return -22
  pixels=self.slots[token][1]
  for row in range(h):
   start=((y+row)*240+x)*4
   pixels[start:start+w*4]=data[20+row*stride:20+row*stride+w*4]
  return 0
 def cleanup(self,owner):
  for token in list(self.slots):
   if self.slots[token][0]==owner:del self.slots[token]

def key(c):return (4,0,0,ord(c),0)
def mouse(x,y,kind=6):return (kind,x,y,1 if kind!=5 else 0,0)
def run(w,owner,events,grant=True):
 cpu=Uc(UC_ARCH_X86,UC_MODE_64)
 cpu.mem_map(base,8192)
 cpu.mem_map(base+0x3000,4096)
 cpu.reg_write(UC_X86_REG_RSP,base+0x4000-16)
 for _,_,off,va,_,size,_,_ in segments:cpu.mem_write(va,image[off:off+size])
 q=list(events)
 state={"token":0,"exit":False,"fault":False,"frames":[]}
 def interrupt(uc,n,_):
  assert n==0x80
  op,version,obj,ptr,length=[uc.reg_read(r) for r in (UC_X86_REG_RAX,UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX,UC_X86_REG_RCX)]
  if op==1:
   assert version==0x53325228
   state["exit"]=True
   w.cleanup(owner)
   uc.emu_stop()
   return
  assert version==1
  if op==0x1101:
   result=w.create(owner,grant,obj,ptr)
   if result>0:state["token"]=result
  elif op==0x1102:result=w.upload(owner,obj,bytes(uc.mem_read(ptr,length)))
  elif op==0x1103:
   assert w.slots[obj][0]==owner and length==20
   state["frames"].append(bytes(w.slots[obj][1]))
   if not q:
    uc.emu_stop()
    return
   uc.mem_write(ptr,struct.pack("<IiiII",*q.pop(0)))
   result=1
  elif op==0x1105:
   assert w.slots[obj][0]==owner
   del w.slots[obj]
   result=0
  else:raise AssertionError(hex(op))
  uc.reg_write(UC_X86_REG_RAX,result&((1<<64)-1))
 cpu.hook_add(UC_HOOK_INTR,interrupt)
 try:cpu.emu_start(base,base+0x2000,count=100_000_000)
 except UcError as exc:
  assert exc.errno==UC_ERR_READ_UNMAPPED and cpu.reg_read(UC_X86_REG_RIP)==base+manifest["paint_guard"]
  state["fault"]=True
  w.cleanup(owner)
 return state

def pixel(frame,x,y):return struct.unpack_from("<I",frame,(y*240+x)*4)[0]
w=Windows()
blank=run(w,1,[])["frames"][0]
w.cleanup(1)
draw=run(w,2,[mouse(20,30),mouse(35,45,5),mouse(35,45,7),key("e"),mouse(25,35),mouse(25,35,7),key("c"),key("q")])
assert draw["exit"] and not w.slots
frames=draw["frames"]
assert pixel(frames[1],20,30)==0xffe8f4ff
assert pixel(frames[2],28,38)==0xffe8f4ff
assert pixel(frames[5],25,35)==0xff203348
assert frames[-1]==blank
edge=run(w,3,[mouse(0,16),mouse(239,95,5),mouse(239,95,7),key("q")])
assert edge["exit"] and pixel(edge["frames"][2],239,95)==0xffe8f4ff
invalid=run(w,4,[mouse(240,96),mouse(-1,16),mouse(10,10),key("q")])
assert invalid["exit"] and invalid["frames"][-1]==blank
a=run(w,5,[mouse(20,30)])
b=run(w,6,[])
assert a["token"]!=b["token"] and len(w.slots)==2
assert w.upload(5,b["token"],bytes(24))==-13
assert w.upload(5,a["token"],struct.pack("<IIIII",239,0,2,1,8)+bytes(8))==-22
w.cleanup(5)
assert b["token"] in w.slots
w.cleanup(6)
assert run(w,7,[],False)["exit"]
w.fail=True
assert run(w,8,[])["exit"]
w.fail=False
assert run(w,9,[key("f")])["fault"] and not w.slots
assert run(w,10,[key("q")])["exit"] and not w.slots
print("PASS pinned ELF, drawing, interpolation, erase, clear, input bounds, ownership, grants, allocation failure, fault and close")

