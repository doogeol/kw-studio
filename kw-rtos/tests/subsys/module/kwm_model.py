"""Reference model of the module loader (file format 2) and a builder of module files: the oracle of the host tests. It
shares no code with kw_module.c and none with kwmod.py; it is the table of the format and the rules of the fix-up units."""
import struct
import zlib

OK, EINVAL, ENOMEM, ENOEXEC, EVERSION, ENOSYM = 0, -3, -6, -9, -10, -16
HDR = struct.Struct('<2sBBHHHHHHHBBHBB')
FIELDS = ('magic abi cpu image_words text_words bss_words unit_count entry exit stack_words type prio '
          'version align flags').split()
CPU_HOST, DRIVER, APP = 0x7F, 1, 2


def build(name=b'mod', words=(0,) * 4, units=(), crc=None, **fields):
    """A module file; every header field can be overridden, valid or not."""
    f = dict(magic=b'KW', abi=2, cpu=CPU_HOST, image_words=len(words), text_words=len(words), bss_words=0,
             unit_count=len(units), entry=0, exit=0xFFFF, stack_words=0, type=DRIVER, prio=0, version=0,
             align=3, flags=0)
    f.update(fields)
    body = HDR.pack(*(f[k] for k in FIELDS)) + name.ljust(16, b'\0')[:16]
    body += struct.pack(f'<{len(words)}I', *words) + struct.pack(f'<{len(units)}H', *units)
    return body + struct.pack('<I', zlib.crc32(body) if crc is None else crc)


def load(data, exports, base, head, cpu=CPU_HOST, prio_levels=32, max_block=1 << 18):
    """-> (result, key of the first missing import or 0, image + bss as loaded at `base` or None).

    exports: {key: address}; head: bytes in front of the image of a driver and of a program. The arguments of a program
    are not modelled: those of the harness fit every legal stack."""
    if len(data) < HDR.size:
        return ENOEXEC, 0, None
    h = dict(zip(FIELDS, HDR.unpack_from(data)))
    n, text = h['image_words'], h['text_words']
    if h['magic'] != b'KW':
        return ENOEXEC, 0, None
    if h['abi'] != 2 or h['cpu'] != cpu or h['flags']:
        return EVERSION, 0, None
    if not 1 <= n <= 0x8000 or text > n or h['entry'] >= 2 * text or not 3 <= h['align'] <= 5:
        return ENOEXEC, 0, None
    if h['type'] == APP:
        if h['stack_words'] < 64 or h['stack_words'] % 4:
            return ENOEXEC, 0, None
        if h['prio'] != 0xFF and h['prio'] >= prio_levels:
            return EINVAL, 0, None
    elif h['type'] != DRIVER or (h['exit'] != 0xFFFF and h['exit'] >= 2 * text):
        return ENOEXEC, 0, None
    block = head[h['type'] - 1] + (1 << h['align']) - 8 + (4 * (n + h['bss_words']) + 7 & ~7)
    if block + (4 * h['stack_words'] if h['type'] == APP else 0) > max_block:
        return ENOMEM, 0, None
    units = 40 + 4 * n
    end = units + 2 * h['unit_count']
    image = bytearray(data[40:units].ljust(4 * n, b'\0'))
    cur, miss = base, 0
    for at in range(units, min(end, len(data) - 1), 2):
        u, = struct.unpack_from('<H', data, at)
        i = 4 * (u & 0x7FFF)
        if i >= len(image):
            return ENOEXEC, 0, None
        word, = struct.unpack_from('<I', image, i)
        if u & 0x8000:
            cur = exports.get(word | 1, 0)
            if not cur and word & 1 and not miss:
                miss = word
            word = 0
        struct.pack_into('<I', image, i, word + cur & 0xFFFFFFFF)
    name = data[24:40]
    if len(data) != end + 4 or zlib.crc32(data[:end]) != struct.unpack_from('<I', data, end)[0] or \
            name[0] == 0 or name[15] != 0:
        return ENOEXEC, miss, None
    if miss:
        return ENOSYM, miss, None
    return OK, 0, bytes(image) + bytes(4 * h['bss_words'])
