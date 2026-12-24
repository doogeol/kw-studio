"""Builds small ELF32 little-endian files in memory for the tool tests."""
import struct


def build(sections, symbols=(), machine=40, etype=2, entry=1, flags=0x05000200, elfclass=1, data=1):
    """sections: (name, type, flags, addr, lma, contents or size); symbols: (name, value, size, info, section name or None)."""
    names, blob, headers, segments = b'\0', b'', [(0,) * 10], []
    offset = 52 + 32 * sum(1 for s in sections if s[1] != 8 and s[2] & 2)
    index = {}

    def name_at(text):
        nonlocal names
        names += text.encode() + b'\0'
        return len(names) - len(text) - 1

    for i, (name, kind, flag, addr, lma, body) in enumerate(sections, 1):
        index[name] = i
        size = body if isinstance(body, int) else len(body)
        at = offset + len(blob)
        if kind != 8:
            blob += body + b'\0' * (-len(body) % 4)
            if flag & 2:
                segments.append((1, at, addr, lma, size, size, 5, 4))
        headers.append((name_at(name), kind, flag, addr, at, size, 0, 0, 4, 0))
    strings, table = b'\0', struct.pack('<IIIBBH', 0, 0, 0, 0, 0, 0)
    for name, value, size, info, where in symbols:
        table += struct.pack('<IIIBBH', len(strings), value, size, info, 0, index[where] if where else 0)
        strings += name.encode() + b'\0'
    n = len(headers)
    headers.append((name_at('.symtab'), 2, 0, 0, offset + len(blob), len(table), n + 1, 0, 4, 16))
    blob += table
    headers.append((name_at('.strtab'), 3, 0, 0, offset + len(blob), len(strings), 0, 0, 1, 0))
    blob += strings
    shstr = name_at('.shstrtab')
    headers.append((shstr, 3, 0, 0, offset + len(blob), len(names), 0, 0, 1, 0))
    blob += names
    blob += b'\0' * (-(offset + len(blob)) % 4)
    head = b'\x7fELF' + bytes((elfclass, data, 1)) + b'\0' * 9 + struct.pack(
        '<HHIIIIIHHHHHH', etype, machine, 1, entry, 52, offset + len(blob), flags, 52, 32, len(segments), 40, len(headers),
        len(headers) - 1)
    return head + b''.join(struct.pack('<8I', *s) for s in segments) + blob + b''.join(struct.pack('<10I', *h) for h in headers)
