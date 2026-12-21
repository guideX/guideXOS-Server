"""Execute the pinned ELF in Unicorn against a bounded window ABI model."""
import hashlib
import json
from pathlib import Path
import struct
import sys
from unicorn import Uc, UC_ARCH_X86, UC_MODE_64, UC_HOOK_INTR, UcError, UC_ERR_READ_UNMAPPED
from unicorn.x86_const import (UC_X86_REG_RAX, UC_X86_REG_RDI, UC_X86_REG_RSI,
                               UC_X86_REG_RDX, UC_X86_REG_RCX, UC_X86_REG_RIP)

image = Path(sys.argv[1]).read_bytes()
manifest = json.loads(Path(__file__).with_name("manifest.json").read_text())
assert len(image) == manifest["bytes"] and hashlib.sha256(image).hexdigest() == manifest["sha256"]
base = 0x7f8000000000
entry = struct.unpack_from("<Q", image, 24)[0]
phoff = struct.unpack_from("<Q", image, 32)[0]
assert struct.unpack_from("<HH", image, 54) == (56, 2)
segments = [struct.unpack_from("<IIQQQQQQ", image, phoff+i*56) for i in range(2)]
assert [(s[0], s[1], s[3]) for s in segments] == [(1, 5, base), (1, 6, base+4096)]
assert all(0 < s[5] <= s[6] <= 4096 for s in segments)
code = image[segments[0][2]:segments[0][2]+segments[0][5]]
assert code[manifest["calculator_exit"]:][:2] == bytes.fromhex("cd80")
assert code[manifest["calculator_guard"]:][:2] == bytes.fromhex("f3a6")

class Windows:
    def __init__(self):
        self.slots = {}
        self.sequence = 1
        self.fail_allocate = False

    def create(self, owner, grant, w, h):
        if not grant:
            return -13
        if not (200 <= w <= 512 and 0 < h <= 256 and w*h*4 <= 512*1024):
            return -22
        if len(self.slots) >= 2 or any(s[0] == owner for s in self.slots.values()):
            return -24
        if self.fail_allocate:
            return -5
        token = 0x5757000000000000 | self.sequence
        self.sequence += 1
        self.slots[token] = (owner, w, h, bytearray(w*h*4))
        return token

    def cleanup(self, owner):
        for token in list(self.slots):
            if self.slots[token][0] == owner:
                del self.slots[token]

    def upload(self, owner, token, data):
        if token not in self.slots or self.slots[token][0] != owner:
            return -13
        _, w, h, pixels = self.slots[token]
        if not 20 < len(data) <= 512:
            return -22
        x,y,rw,rh,stride = struct.unpack_from("<IIIII", data)
        if not (rw and rh and x < w and y < h and rw <= w-x and rh <= h-y
                and stride % 4 == 0 and stride >= rw*4 and len(data) == 20+stride*rh):
            return -22
        for row in range(rh):
            start = ((y+row)*w+x)*4
            pixels[start:start+rw*4] = data[20+row*stride:20+row*stride+rw*4]
        return 0

def key(c):
    return (4, 0, 0, ord(c), 0)

def mouse(x, y, button=1):
    return (6, x, y, button, 0)

def execute(windows, owner, events, grant=True):
    cpu = Uc(UC_ARCH_X86, UC_MODE_64)
    cpu.mem_map(base, 0x2000)
    for _,_,off,va,_,size,_,_ in segments:
        cpu.mem_write(va, image[off:off+size])
    queue = list(events)
    state = {"token": 0, "exit": False, "fault": False, "frames": [], "uploads": 0}

    def interrupt(uc, number, _):
        assert number == 0x80
        op, version, obj, ptr, length = [uc.reg_read(r) for r in
            (UC_X86_REG_RAX, UC_X86_REG_RDI, UC_X86_REG_RSI, UC_X86_REG_RDX, UC_X86_REG_RCX)]
        if op == 1:
            assert version == 0x53325228
            state["exit"] = True
            windows.cleanup(owner)
            uc.emu_stop()
            return
        assert version == 1
        if op == 0x1101:
            result = windows.create(owner, grant, obj, ptr)
            if result > 0:
                state["token"] = result
        elif op == 0x1102:
            result = windows.upload(owner, obj, bytes(uc.mem_read(ptr, length)))
            state["uploads"] += 1
            if result == 0 and struct.unpack_from("<IIIII", bytes(uc.mem_read(ptr, 20)))[:2] == (120,95):
                state["frames"].append(bytes(windows.slots[obj][3]))
        elif op == 0x1103:
            assert obj in windows.slots and windows.slots[obj][0] == owner and length == 20
            if not queue:
                uc.emu_stop()
                return
            uc.mem_write(ptr, struct.pack("<IiiII", *queue.pop(0)))
            result = 1
        elif op == 0x1105:
            assert windows.slots[obj][0] == owner
            del windows.slots[obj]
            result = 0
        else:
            raise AssertionError(hex(op))
        uc.reg_write(UC_X86_REG_RAX, result & ((1 << 64)-1))

    cpu.hook_add(UC_HOOK_INTR, interrupt)
    try:
        cpu.emu_start(entry, base+0x2000, count=100_000_000)
    except UcError as exc:
        assert exc.errno == UC_ERR_READ_UNMAPPED and events and events[-1] == key("f")
        assert cpu.reg_read(UC_X86_REG_RIP) == base + manifest["calculator_guard"]
        state["fault"] = True
        windows.cleanup(owner)
    return state


w = Windows()
def run(keys):
    return execute(w, (1,1), [key(c) for c in keys] + [key("q")])
zero = run("")["frames"][0]

five = run("5")["frames"][-1]
assert zero != five
for expression in ("2+3=", "8-3=", "2*3-1=", "20/4="):
    result = run(expression)
    assert result["exit"] and result["frames"][-1] == five, expression
assert run("8/0=")["frames"][-1] == zero
assert run("2-7=")["frames"][-1] != five
assert run("999+1=")["frames"][-1] == zero
mouse_result = execute(w,(1,1),[mouse(10,73),mouse(190,89),mouse(10,57),mouse(130,89),key("q")])
assert mouse_result["exit"] and mouse_result["frames"][-1] == five
print("PASS arithmetic, signed results, limits, keyboard and mouse")
a = execute(w,(2,1),[key("3")])
b = execute(w,(3,1),[key("7")])
assert a["token"] != b["token"] and len(w.slots) == 2
assert w.upload((2,1),b["token"],bytes(24)) < 0
assert w.upload((2,1),a["token"],struct.pack("<IIIII",239,0,2,1,8)+bytes(8)) < 0
w.cleanup((2,1))
assert b["token"] in w.slots
w.cleanup((3,1))
assert execute(w,(4,1),[],grant=False)["exit"]
w.fail_allocate = True
assert execute(w,(5,1),[])["exit"]
w.fail_allocate = False
assert execute(w,(6,1),[key("f")])["fault"]
assert not w.slots
print("PASS independent instances, denial, bounds, allocation failure and cleanup")
