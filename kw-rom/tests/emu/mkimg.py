"""kw-rom: makes image files as the boot contract describes them (sections 2.1 to 2.5), good ones and damaged ones, for
the tests that run on the simulator. The packing tools of the other stages belong to their own projects; this file knows
nothing but the contract, and test_boot.py compares it with the byte examples E1 and E2 of the contract."""
import struct
import zlib

BL1, FIRMWARE = 1, 2
SLOT_SIZE = {BL1: 0x10000, FIRMWARE: 0x70000}
IDLE, RELEASE_CORES, RELAY, REQUEST = 0, 1, 2, 3        # what the program of image.S does
                                                        # image.S 프로그램이 할 일
K_CONFIRM, K_TRIAL = 0x4B4F4B4F, 0x4C495254


def rnd(n):
    return (n + 511) & ~511


class Image:
    """One image file: .file = its bytes, padded to whole blocks, .version, .load, .entry, .payload, .hdr_crc."""

    def __init__(self, type_, payload, load, version=1, ids=((0x4B01, 0),), cpu=1, entry=None, min_bl1=0, min_rom=0,
                 confirmed=False, trial=False, signature=b'', stamp=0):
        self.type, self.payload, self.load, self.version = type_, bytes(payload), load, version
        self.entry = load if entry is None else entry
        head = struct.pack('<IBBBBHHIIIIIIHHII', 0x474D494B, 1, type_, cpu, len(ids), 0, 0, len(payload), load,
                           self.entry, version, 0, min_bl1, min_rom, len(signature), stamp, zlib.crc32(self.payload))
        head += b''.join(struct.pack('<HH', chip, board) for chip, board in ids)
        head = head.ljust(124, b'\0')
        self.hdr_crc = zlib.crc32(head)
        state = bytearray(b'\xFF' * 512)
        if confirmed:
            struct.pack_into('<I', state, 0, self.hdr_crc ^ K_CONFIRM)
        if trial:
            struct.pack_into('<I', state, 16, self.hdr_crc ^ K_TRIAL)
        blocks = (head + struct.pack('<I', self.hdr_crc)).ljust(512, b'\xFF') + state
        self.file = (blocks.ljust(4096, b'\xFF') + self.payload.ljust(rnd(len(payload)), b'\0') +
                     bytes(signature).ljust(rnd(len(signature)), b'\0'))

    def damaged(self, offset, mask=0x01):
        """The same image with some bits of one byte of its file flipped."""
        copy = object.__new__(Image)
        copy.__dict__.update(self.__dict__)
        file = bytearray(self.file)
        file[offset] ^= mask
        copy.file = bytes(file)
        return copy


def program(code, load, stack, size, action=IDLE, arg=0):
    """The payload of an image that runs: the assembled image.S at address load, with its table filled in and followed
    by a pattern up to size bytes."""
    start, = struct.unpack_from('<I', code, 16)
    if start & 1 or code[start:start + 2] != b'\x06\x46':              # mov r6, r0: the first instruction
        # 첫 명령은 mov r6, r0이다
        raise ValueError('image.bin does not name its start: is it linked or relocated?')
    out = bytearray(code)
    struct.pack_into('<4I', out, 0, stack, load + start + 1, action, arg)
    if size < len(out):
        raise ValueError('the program alone has %d bytes' % len(out))
    return bytes(out) + bytes((i * 13 + 5) & 0xFF for i in range(len(out), size))


class Maker:
    """Images for the chip under test: identity, CPU kind, RAM and load addresses come from the numbers of its devicetree."""

    def __init__(self, chip, code):
        self.chip, self.code = chip, code
        if chip.KW_DT_DATA_RAM_BASE != 0x20000000:
            raise ValueError('image.S expects data RAM at 0x20000000')

    def image(self, type_, version, size=1500, action=IDLE, arg=0, **fields):
        """BL1 loads to the loader area at the end of code RAM, firmware to its start (contract 6)."""
        c = self.chip
        load = c.KW_DT_CODE_RAM_BASE + (c.KW_DT_CODE_RAM_SIZE - 0x4000 if type_ == BL1 else 0)
        fields.setdefault('ids', ((c.KW_DT_CHIP_ID, 0),))
        fields.setdefault('cpu', next(k for k in range(32) if c.KW_DT_CPU_ACCEPT >> k & 1))
        stack = c.KW_DT_DATA_RAM_BASE + 0x800
        return Image(type_, program(self.code, load, stack, size, action, arg), load, version, **fields)

    def bl1(self, version, **fields):
        return self.image(BL1, version, **fields)

    def firmware(self, version, **fields):
        return self.image(FIRMWARE, version, **fields)
