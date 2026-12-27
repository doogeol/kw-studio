"""Boot contract 1.0 as a product release reads it: images, state words, identities, places in storage.

This is the reader of the release tool and of nothing else. It is written from the document `docs/boot-contract.md`; "[2.3]" is a
section of that document. ROM code, BL1, firmware and chain test have readers of their own, so a mistake in one shows in another.

A loader stops at the first thing it cannot accept and names it with a code [2.3]. `check()` answers as that loader would.
`file_faults()` is stricter: it names what a loader tolerates and a finished file must still not have.
"""
import struct
import zlib

BL1, FIRMWARE = 1, 2
KIND = {BL1: "BL1", FIRMWARE: "firmware"}
MAGIC = 0x474D494B
HEADER = struct.Struct("<I4B2H6I2H2I16H44sI")          # 128 bytes [2.2]
                                                       # 128바이트 [2.2]
FIELDS = ("magic", "hdr_version", "type", "cpu", "n_ids", "flags_opt", "flags_req", "payload_size", "load_addr", "entry", "version",
          "rollback", "min_bl1", "min_rom", "sig_size", "stamp", "payload_crc")
STATE_AT, PAYLOAD_AT, BLOCK = 0x200, 0x1000, 512
MAX_SIG = 4096
SLOT_SIZE = {BL1: 0x10000, FIRMWARE: 0x70000}
SLOT_TYPE = {1: BL1, 2: BL1, 3: FIRMWARE, 4: FIRMWARE}
CONFIRM, TRIAL, TRIED = 0x4B4F4B4F, 0x4C495254, 0x44495254                      # a state word is one of these ^ hdr_crc [2.5]
    # 상태 워드는 다음 값 중 하나와 hdr_crc를 XOR한 값이다 [2.5].
CPU = {0x01: "Cortex-M0", 0x02: "Cortex-M0+", 0x03: "Cortex-M3", 0x04: "Cortex-M4", 0x05: "Cortex-M4 FPv4-SP", 0x06: "Cortex-M7",
       0x07: "Cortex-M7 FPv5-SP", 0x08: "Cortex-M7 FPv5-DP", 0x10: "RV32IMC"}   # [9.1]
           # 규약 [9.1]
CPU_RISCV = 0x10
TEST_CHIPS = range(0x4B70, 0x4B80)                                              # never a real part [9.2]
    # 실제 부품에는 절대 쓰지 않는다 [9.2].

# Storage [3]. Medium code -> name, files that hold it (name ending, byte of the medium where the file begins, bytes), and for each
# slot the number of its file and the byte in it. The user area is not written from byte 0: what lies before the slots is not ours.
# 저장장치 [3]. 매체 코드별로 이름, 내용을 담은 파일들(이름 접미사, 매체에서 파일이 시작하는 바이트 위치, 바이트 수), slot별 파일
# 번호와 파일 안의 바이트 위치를 기록한다. slot 앞은 우리 영역이 아니므로 사용자 영역의 0바이트부터 쓰지 않는다.
MEDIA = {
    1: ("eMMC, boot areas", ((".boot1", 0, 0x80000), (".boot2", 0, 0x80000)),
        {1: (0, 0), 2: (1, 0), 3: (0, 0x10000), 4: (1, 0x10000)}),
    2: ("eMMC, user area", (("", 0x100000, 0x100000),), {1: (0, 0), 2: (0, 0x10000), 3: (0, 0x20000), 4: (0, 0x90000)}),
    3: ("SPI NOR", (("", 0, 0x100000),), {1: (0, 0), 2: (0, 0x10000), 3: (0, 0x20000), 4: (0, 0x90000)}),
}


def crc32(data):
    return zlib.crc32(data) & 0xFFFFFFFF


def rnd(size):
    """The next multiple of a block [1]."""
    return (size + BLOCK - 1) // BLOCK * BLOCK


class Image:
    """An image file, or what a slot holds. Every field of [2.2] is an attribute; nothing is judged here."""

    def __init__(self, data):
        self.data = bytes(data)
        head = self.data[:HEADER.size].ljust(HEADER.size, b"\xFF")
        values = HEADER.unpack(head)
        for name, value in zip(FIELDS, values):
            setattr(self, name, value)
        self.all_ids = tuple(zip(values[17:33:2], values[18:33:2]))
        self.ids = self.all_ids[:min(self.n_ids, 8)]
        self.reserved, self.hdr_crc = values[33], values[34]
        self.hdr_crc_right = crc32(head[:124])
        self.payload = self.data[PAYLOAD_AT:PAYLOAD_AT + self.payload_size]
        self.loaded = rnd(self.payload_size) + rnd(self.sig_size)               # bytes a loader writes to RAM: "T" [2.3]
            # 로더가 RAM에 쓰는 바이트 "T" [2.3]

    def state(self):
        """(confirm set, trial set, number of tried words set) [2.5]"""
        words = struct.unpack_from("<24I", self.data[STATE_AT:STATE_AT + 96].ljust(96, b"\xFF"))
        return (words[0] == self.hdr_crc ^ CONFIRM, words[4] == self.hdr_crc ^ TRIAL,
                sum(word == self.hdr_crc ^ TRIED for word in words[8::4]))

    def state_text(self):
        confirm, trial, tried = self.state()
        return (("confirmed" if confirm else "not confirmed") + (", on trial" if trial else "")
                + (f", tried {tried}" if tried else ""))

    def confirmed(self):
        """The same image with its confirm word set, as a provisioning tool may write it in advance [4.3]."""
        word = struct.pack("<I", self.hdr_crc ^ CONFIRM)
        return Image(self.data[:STATE_AT] + word + self.data[STATE_AT + 4:])


def check(image, kind, loader_version, *, bl1=None, chip=None, board=0, accept=None, window=(0, 1 << 32)):
    """The checks of [2.3] in their order. Returns (0, "") or (reject code, reason).

    kind            BL1 or FIRMWARE: what the loader looks for
    loader_version  version of the ROM [2.3: 0x19]; None = not known, then only an image that asks for none passes
    bl1             version of the BL1 that does the check; None = the ROM does it [2.3: 0x1A]
    chip, board     identity of the loader; chip None = every identity passes, board 0 = not known to the loader
    accept          CPU kinds of the chip; None = every one
    window          (first address, address behind the last) that the loader may write to
    """
    i, limit = image, SLOT_SIZE[kind] - PAYLOAD_AT
    if len(i.data) < PAYLOAD_AT:
        return 0x10, f"{len(i.data)} bytes hold no header, state and payload"
    if i.magic != MAGIC:
        return 0x11, "no image: the magic is missing"
    if i.hdr_version != 1:
        return 0x12, f"header version {i.hdr_version}, not 1"
    if i.hdr_crc != i.hdr_crc_right:
        return 0x13, f"header CRC: computed {i.hdr_crc_right:08X}, stored {i.hdr_crc:08X}"
    if i.type != kind:
        return 0x14, f"it is no {KIND[kind]} (type {i.type})"
    if i.flags_req:
        return 0x15, f"it requires features 0x{i.flags_req:04X} that contract 1.0 does not define"
    if accept is not None and i.cpu not in accept:
        return 0x16, f"built for CPU kind 0x{i.cpu:02X}, the chip runs " + ", ".join(f"0x{one:02X}" for one in accept)
    if chip is not None and not any(c == chip and (b == 0 or board == 0 or b == board) for c, b in i.ids):
        return 0x17, f"built for {ids_text(i.ids)}, not for {ids_text([(chip, board)])}"
    last = i.load_addr + i.payload_size - 8
    if (not 8 <= i.payload_size <= limit or i.sig_size > MAX_SIG or i.loaded > limit or i.load_addr % 4 or i.load_addr < window[0]
            or i.load_addr + i.loaded > window[1] or i.entry % 4 or not i.load_addr <= i.entry <= last):
        return 0x18, (f"{i.payload_size} + {i.sig_size} bytes at 0x{i.load_addr:08X}, entry 0x{i.entry:08X}, do not fit into "
                      f"0x{window[0]:08X}..0x{window[1] - 1:08X} or the slot")
    if i.min_rom > (loader_version or 0):
        return 0x19, f"it needs ROM version {i.min_rom} or later, " + (
            "the version of the ROM was not given" if loader_version is None else f"the ROM has version {loader_version}")
    if kind == FIRMWARE and i.min_bl1 > (bl1 or 0):
        return 0x1A, f"it needs BL1 version {i.min_bl1} or later, " + (
            "the ROM starts it without one" if bl1 is None else f"this BL1 has version {bl1}")
    if len(i.data) < PAYLOAD_AT + i.loaded:
        return 0x20, f"{len(i.data)} bytes, payload and signature end at {PAYLOAD_AT + i.loaded}"
    if crc32(i.payload) != i.payload_crc:
        return 0x21, f"payload CRC: computed {crc32(i.payload):08X}, stored {i.payload_crc:08X}"
    return 0, ""


def file_faults(image):
    """What a finished file must not have even if every loader takes it. Call it only for an image that check() accepts."""
    i, faults = image, []
    end = PAYLOAD_AT + i.loaded
    if len(i.data) != end:
        faults.append(f"the file has {len(i.data)} bytes, its content ends at {end}")
    if any(byte != 0xFF for byte in i.data[128:STATE_AT] + i.data[STATE_AT + BLOCK:PAYLOAD_AT]):
        faults.append("the unused bytes before the payload are not 0xFF")
    if any(i.data[PAYLOAD_AT + i.payload_size:PAYLOAD_AT + rnd(i.payload_size)]):
        faults.append("the bytes that fill up the last block of the payload are not 0")
    if i.flags_opt or any(i.reserved) or any(value for pair in i.all_ids[len(i.ids):] for value in pair):
        faults.append("a field that contract 1.0 reserves is not 0: packed for a later contract, or by a wrong tool")
    if not 1 <= i.n_ids <= 8:
        faults.append(f"{i.n_ids} identities; 1 to 8 are allowed")
    if any(chip in (0, 0xFFFF) for chip, _ in i.ids):
        faults.append("an identity has chip id 0 or 0xFFFF")
    if i.cpu not in CPU:
        faults.append(f"unknown CPU kind 0x{i.cpu:02X}")
    if i.type == BL1 and i.min_bl1:
        faults.append("a BL1 states min_bl1")
    if any(i.hdr_crc ^ word in (0, 0xFFFFFFFF) for word in (CONFIRM, TRIAL, TRIED)):
        faults.append("a state word of this header looks like erased storage: pack it again with another stamp")
    if i.cpu != CPU_RISCV:
        first, = struct.unpack_from("<I", i.payload, i.entry - i.load_addr + 4)
        if not first % 2 or not i.load_addr <= first - 1 < i.load_addr + i.payload_size:
            faults.append(f"the first instruction 0x{first:08X} is no Thumb address inside the payload")
    if i.sig_size:
        block = i.data[PAYLOAD_AT + rnd(i.payload_size):][:i.sig_size]
        scheme, length = struct.unpack("<2H", block[:4].ljust(4, b"\0"))
        if not scheme or 4 + length > i.sig_size:
            faults.append(f"signature block: scheme {scheme}, {length} bytes of data in {i.sig_size}")
    return faults


def stack_top(image):
    """Word 0 of the vector table, the first stack pointer; None on RISC-V."""
    return None if image.cpu == CPU_RISCV else struct.unpack_from("<I", image.payload, image.entry - image.load_addr)[0]


def ids_text(ids):
    return ", ".join(f"chip 0x{chip:04X} " + (f"board 0x{board:04X}" if board else "any board") for chip, board in ids)


def common_ids(one, two):
    """Identities both lists cover. Board 0 stands for every board of its chip."""
    found = []
    for chip, board in one:
        for other_chip, other in two:
            if chip == other_chip and (board == other or not board or not other):
                pair = chip, board or other
                if pair not in found:
                    found.append(pair)
    return found
