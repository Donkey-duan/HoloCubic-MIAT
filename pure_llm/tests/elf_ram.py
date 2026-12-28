"""elf_ram.py - static RAM of the K10 firmware by symbol (ELF32 little endian, no library).
usage: python tests/elf_ram.py k10/.pio/build/k10/firmware.elf [top N]
Lists the RAM sections (.data / .bss / .dram*, address 0x3FC8_0000..0x3FD0_0000 = internal
SRAM of the ESP32-S3 data bus) and the largest objects."""
import struct, sys

path = sys.argv[1]
top = int(sys.argv[2]) if len(sys.argv) > 2 else 25
b = open(path, "rb").read()
e_shoff, = struct.unpack_from("<I", b, 0x20)
e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", b, 0x2E)
secs = []
for i in range(e_shnum):
    name, typ, flags, addr, off, size, link, info, align, entsize = struct.unpack_from("<IIIIIIIIII", b, e_shoff + i * e_shentsize)
    secs.append(dict(name=name, type=typ, flags=flags, addr=addr, off=off, size=size, link=link, entsize=entsize))
shstr = secs[e_shstrndx]
def sname(o):
    s = shstr["off"] + o
    return b[s:b.index(b"\0", s)].decode()
for s in secs:
    s["n"] = sname(s["name"])

DRAM_LO, DRAM_HI = 0x3FC88000, 0x3FD00000
ram = [s for s in secs if s["flags"] & 2 and DRAM_LO <= s["addr"] < DRAM_HI and s["size"]]
print("RAM sections (internal SRAM, data bus):")
total = 0
for s in ram:
    print("  %-28s 0x%08X %7d bytes" % (s["n"], s["addr"], s["size"]))
    total += s["size"]
print("  total %d bytes" % total)

symtab = next(s for s in secs if s["n"] == ".symtab")
strtab = secs[symtab["link"]]
objs = []
for i in range(symtab["size"] // 16):
    nm, val, size, info, other, shndx = struct.unpack_from("<IIIBBH", b, symtab["off"] + i * 16)
    if (info & 0xF) == 1 and size and DRAM_LO <= val < DRAM_HI:
        s = strtab["off"] + nm
        objs.append((size, b[s:b.index(b"\0", s)].decode()))
objs.sort(reverse=True)
print("\nlargest RAM objects:")
for size, n in objs[:top]:
    print("  %7d  %s" % (size, n))
