#!/usr/bin/env python3
"""kw-rtos module tool for the old file format KWM1, the one that subsys/module/kw_module.c reads: turn a linked
module ELF into a compact .kwm image. scripts/kwmod.py writes format 2; this file goes when the loader reads that.

  kwmod_v1.py buildid KERNEL.elf              print the kernel build ID
  kwmod_v1.py pack MODULE.elf KERNEL.elf -o MODULE.kwm
  kwmod_v1.py info MODULE.kwm                 show a .kwm header

The module ELF must be linked at address 0 with scripts/kwmod_v1.ld, with
relocations kept (-Wl,-q) and kernel addresses taken from the kernel ELF
(-Wl,--just-symbols=KERNEL.elf). Compile with -mlong-calls
-mword-relocations so that every reference is either PC-relative inside the
module or a plain 32-bit absolute word.
"""
import struct
import sys
import zlib

MAGIC = 0x314D574B          # "KWM1"
HDR = struct.Struct("<8I")
INFO_SIZE = 40
BUILD_ID_SYMBOL = "kw_build_id_sym"

SHT_PROGBITS, SHT_SYMTAB, SHT_NOBITS, SHT_REL = 1, 2, 8, 9
SHT_INIT_ARRAY, SHT_FINI_ARRAY = 14, 15
SHF_ALLOC = 2
SHN_UNDEF, SHN_ABS = 0, 0xFFF1

R_ABS = {2: "R_ARM_ABS32", 38: "R_ARM_TARGET1"}
R_PCREL = {3: "R_ARM_REL32", 10: "R_ARM_THM_CALL", 30: "R_ARM_THM_JUMP24",
           42: "R_ARM_PREL31", 51: "R_ARM_THM_JUMP19", 102: "R_ARM_THM_JUMP11",
           103: "R_ARM_THM_JUMP8", 53: "R_ARM_THM_ALU_PREL_11_0",
           54: "R_ARM_THM_PC12"}
R_IGNORE = {0: "R_ARM_NONE", 40: "R_ARM_V4BX"}


class Elf:
    def __init__(self, path):
        self.path = path
        d = self.data = open(path, "rb").read()
        if d[:4] != b"\x7fELF" or d[4] != 1 or d[5] != 1:
            sys.exit(f"{path}: not a 32-bit little-endian ELF")
        (shoff,) = struct.unpack_from("<I", d, 0x20)
        shentsize, shnum, shstrndx = struct.unpack_from("<3H", d, 0x2E)
        self.sections = []
        for i in range(shnum):
            f = struct.unpack_from("<10I", d, shoff + i * shentsize)
            self.sections.append(dict(zip(
                ("name", "type", "flags", "addr", "offset", "size", "link",
                 "info", "align", "entsize"), f)))
        strtab = self.sections[shstrndx]
        for s in self.sections:
            s["name"] = self._str(strtab, s["name"])
        self.symbols = []
        for s in self.sections:
            if s["type"] != SHT_SYMTAB:
                continue
            names = self.sections[s["link"]]
            for off in range(s["offset"], s["offset"] + s["size"], 16):
                name, value, size, info, _other, shndx = struct.unpack_from(
                    "<3I2BH", d, off)
                self.symbols.append(dict(name=self._str(names, name),
                                         value=value, size=size,
                                         bind=info >> 4, type=info & 15,
                                         shndx=shndx))

    def _str(self, sec, off):
        start = sec["offset"] + off
        return self.data[start:self.data.index(b"\0", start)].decode()

    def symbol(self, name):
        for s in self.symbols:
            if s["name"] == name and s["shndx"] != SHN_UNDEF:
                return s
        return None


def build_id(kernel):
    """CRC of every global symbol's name and address: it changes whenever
    anything a module could link against moves."""
    items = sorted(f"{s['name']}:{s['value']:08x}" for s in kernel.symbols
                   if s["bind"] in (1, 2) and s["shndx"] != SHN_UNDEF
                   and s["name"] and s["name"] != BUILD_ID_SYMBOL)
    return zlib.crc32("\n".join(items).encode()) & 0xFFFFFFFF


def pack(mod_path, kernel_path, out_path):
    mod, kernel = Elf(mod_path), Elf(kernel_path)
    alloc = [s for s in mod.sections if s["flags"] & SHF_ALLOC and s["size"]]
    loaded = [s for s in alloc if s["type"] != SHT_NOBITS]
    zeroed = [s for s in alloc if s["type"] == SHT_NOBITS]
    if not loaded:
        sys.exit(f"{mod_path}: no code or data")
    image_size = (max(s["addr"] + s["size"] for s in loaded) + 3) & ~3
    mem_end = max(s["addr"] + s["size"] for s in alloc)
    for s in zeroed:
        if s["addr"] < image_size:
            sys.exit(f"{mod_path}: {s['name']} is not after the loaded data")
    mem_size = (max(mem_end, image_size) + 7) & ~7
    if image_size > 0x40000:
        sys.exit(f"{mod_path}: image larger than 256 KiB")

    image = bytearray(image_size)
    for s in loaded:
        image[s["addr"]:s["addr"] + s["size"]] = \
            mod.data[s["offset"]:s["offset"] + s["size"]]

    relocs = set()
    for rs in mod.sections:
        if rs["type"] != SHT_REL:
            continue
        if not mod.sections[rs["info"]]["flags"] & SHF_ALLOC:
            continue
        for off in range(rs["offset"], rs["offset"] + rs["size"], 8):
            r_offset, r_info = struct.unpack_from("<2I", mod.data, off)
            rtype, sym = r_info & 0xFF, mod.symbols[r_info >> 8]
            # Absolute = a kernel address (or an undefined weak): never moves.
            external = sym["shndx"] in (SHN_ABS, SHN_UNDEF)
            where = f"{mod_path}: {sym['name'] or '?'} at 0x{r_offset:x}"
            if rtype in R_IGNORE:
                continue
            if rtype in R_ABS:
                if external:
                    continue
                if r_offset & 3 or r_offset + 4 > image_size:
                    sys.exit(f"{where}: unaligned or out-of-image address word")
                relocs.add(r_offset // 4)
            elif rtype in R_PCREL:
                if external:
                    sys.exit(f"{where}: direct branch to the kernel "
                             f"({R_PCREL[rtype]}); compile with -mlong-calls")
            else:
                sys.exit(f"{where}: unsupported relocation type {rtype}; "
                         "compile with -mlong-calls -mword-relocations")

    info = mod.symbol("kwm_info")
    if not info:
        sys.exit(f"{mod_path}: no KW_MODULE()/KW_APP() declaration")
    info_off = info["value"]
    name = bytes(image[info_off:info_off + 16]).split(b"\0")[0].decode()

    table = b"".join(struct.pack("<H", r) for r in sorted(relocs))
    table += b"\0" * (-len(table) % 4)
    total = HDR.size + image_size + len(table)
    fields = [MAGIC, build_id(kernel), image_size, mem_size - image_size,
              len(relocs), info_off, total, 0]
    body = bytes(image) + table
    fields[7] = zlib.crc32(HDR.pack(*fields) + body) & 0xFFFFFFFF
    open(out_path, "wb").write(HDR.pack(*fields) + body)
    print(f"{out_path}: '{name}' {total} bytes (image {image_size}, "
          f"bss {mem_size - image_size}, {len(relocs)} relocations, "
          f"kernel {fields[1]:08x})")


def show(path):
    d = open(path, "rb").read()
    magic, bid, image, bss, nrel, info_off, total, crc = HDR.unpack_from(d)
    if magic != MAGIC:
        sys.exit(f"{path}: not a .kwm file")
    calc = zlib.crc32(d[:28] + b"\0\0\0\0" + d[32:]) & 0xFFFFFFFF
    off = HDR.size + info_off
    name = d[off:off + 16].split(b"\0")[0].decode()
    version, mtype = struct.unpack_from("<IH", d, off + 16)
    print(f"name       {name}\nversion    {version}\n"
          f"type       {'driver' if mtype == 1 else 'app'}\n"
          f"kernel id  {bid:08x}\nfile       {total} bytes\n"
          f"image      {image} bytes\nbss        {bss} bytes\n"
          f"relocs     {nrel}\ncrc        {'ok' if calc == crc else 'BAD'}")


def main(argv):
    if len(argv) == 3 and argv[1] == "buildid":
        print(f"0x{build_id(Elf(argv[2])):08x}")
    elif len(argv) == 6 and argv[1] == "pack" and argv[4] == "-o":
        pack(argv[2], argv[3], argv[5])
    elif len(argv) == 3 and argv[1] == "info":
        show(argv[2])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
