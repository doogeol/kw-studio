"""Writes small ELF files for the tests of the tools, so that they run on a machine without cross compiler."""
import struct


def make_elf(sections, symbols=(), machine=40):
    """sections: (name, address, bytes or a size for memory without file content, flags); each becomes a loadable
    segment. symbols: (name, value, index into sections). Returns the bytes of a 32-bit little-endian ELF file."""
    names = [''] + [s[0] for s in sections] + ['.symtab', '.strtab']
    table = b''.join(n.encode() + b'\0' for n in names)
    where, at = {}, 0
    for n in names:
        where[n] = at
        at += len(n) + 1
    strings, entries = b'\0', [struct.pack('<3I2BH', 0, 0, 0, 0, 0, 0)]
    for name, value, index in symbols:
        entries.append(struct.pack('<3I2BH', len(strings), value, 0, 0, 0, index + 1))
        strings += name.encode() + b'\0'
    symtab = b''.join(entries)
    names_off = len(strings)
    strings += table
    blob, headers, segments = b'', [struct.pack('<10I', *([0] * 10))], []
    first = 52 + 32 * len(sections)
    for name, addr, body, flags in sections:
        size = body if isinstance(body, int) else len(body)
        off = first + len(blob)
        kind = 8 if isinstance(body, int) else 1
        headers.append(struct.pack('<10I', names_off + where[name], kind, flags, addr, off, size, 0, 0, 4, 0))
        segments.append(struct.pack('<8I', 1, off, addr, addr, 0 if kind == 8 else size, size, 7, 4))
        blob += b'' if kind == 8 else body
    n = len(sections)
    headers.append(struct.pack('<10I', names_off + where['.symtab'], 2, 0, 0, first + len(blob), len(symtab), n + 2, 1, 4, 16))
    blob += symtab
    headers.append(struct.pack('<10I', names_off + where['.strtab'], 3, 0, 0, first + len(blob), len(strings), 0, 0, 1, 0))
    blob += strings
    head = b'\x7fELF\x01\x01\x01'.ljust(16, b'\0')
    head += struct.pack('<2H5I6H', 2, machine, 1, 0, 52, first + len(blob), 0, 52, 32, n, 40, n + 3, n + 2)
    return head + b''.join(segments) + blob + b''.join(headers)
