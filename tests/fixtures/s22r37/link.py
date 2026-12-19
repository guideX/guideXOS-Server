"""Link the single NASM ELF64 object used by this fixed diagnostic.

Supports only .text/.data/.bss and PC32 relocations. This is deliberately
not a general linker. layout.ld supplies the two fixed virtual addresses.
"""
import pathlib
import re
import struct
import sys

def link(source, layout, output):
    raw = pathlib.Path(source).read_bytes()
    unpack = struct.unpack_from
    h = unpack('<16sHHIQQQIHHHHHH', raw)
    if h[0][:7] != b'\x7fELF\x02\x01\x01' or h[1:3] != (1, 62) or h[11] != 64:
        raise ValueError('expected AMD64 ELF relocatable object')
    sections = [unpack('<IIQQQQIIQQ', raw, h[6] + i * 64) for i in range(h[12])]
    strings = sections[h[13]]
    names = raw[strings[4]:strings[4]+strings[5]]
    def name(table, offset):
        return table[offset:table.index(0, offset)].decode('ascii')
    named = {name(names, s[0]): i for i, s in enumerate(sections)}
    text, data, bss = (sections[named[n]] for n in ('.text', '.data', '.bss'))
    addresses = re.findall(r'\. = (0x[0-9a-fA-F]+);', pathlib.Path(layout).read_text())
    if len(addresses) != 2:
        raise ValueError('unexpected layout')
    codeva, datava = map(lambda s: int(s, 16), addresses)
    bss_offset = (data[5] + bss[8] - 1) & -bss[8]
    bases = {named['.text']: codeva, named['.data']: datava,
             named['.bss']: datava + bss_offset}
    if text[5] > 4096 or bss_offset + bss[5] > 4096:
        raise ValueError('image exceeds approved pages')
    textbytes = bytearray(raw[text[4]:text[4]+text[5]])
    databytes = raw[data[4]:data[4]+data[5]]
    symtab = sections[named['.symtab']]
    symstrings = sections[symtab[6]]
    symnames = raw[symstrings[4]:symstrings[4]+symstrings[5]]
    symbols = [unpack('<IBBHQQ', raw, off)
               for off in range(symtab[4], symtab[4]+symtab[5], 24)]
    entry = [bases[s[3]] + s[4] for s in symbols
             if s[3] in bases and name(symnames, s[0]) == '_start']
    if len(entry) != 1 or not codeva <= entry[0] < codeva + len(textbytes):
        raise ValueError('invalid entry')
    for s in sections:
        if s[1] in (4, 9):
            if s[1] != 4 or s[7] != named['.text'] or s[9] != 24:
                raise ValueError('unsupported relocation section')
            for off in range(s[4], s[4]+s[5], 24):
                pos, info, addend = unpack('<QQq', raw, off)
                symbol = symbols[info >> 32]
                if info & 0xffffffff != 2 or symbol[3] not in bases or pos + 4 > len(textbytes):
                    raise ValueError('unsupported relocation')
                value = bases[symbol[3]] + symbol[4] + addend - (codeva + pos)
                struct.pack_into('<i', textbytes, pos, value)
        elif s[2] & 2 and s not in (text, data, bss):
            raise ValueError('unexpected allocated section')
    codeoff = 4096
    dataoff = (codeoff + len(textbytes) + 4095) & -4096
    ident = b'\x7fELF\x02\x01\x01' + bytes(9)
    header = struct.pack('<16sHHIQQQIHHHHHH', ident, 2, 62, 1, entry[0],
                         64, 0, 0, 64, 56, 2, 0, 0, 0)
    ph = lambda flags, off, va, fs, ms: struct.pack('<IIQQQQQQ', 1, flags, off, va, va, fs, ms, 4096)
    result = bytearray(dataoff + len(databytes))
    result[:64] = header
    result[64:176] = ph(5, codeoff, codeva, len(textbytes), len(textbytes)) + ph(
        6, dataoff, datava, len(databytes), bss_offset + bss[5])
    result[codeoff:codeoff+len(textbytes)] = textbytes
    result[dataoff:] = databytes
    pathlib.Path(output).write_bytes(result)

if __name__ == '__main__':
    link(*sys.argv[1:])
