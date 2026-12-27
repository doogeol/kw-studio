"""The boot contract 1.0 as this folder reads it.

Three parts:
  1. the data formats: image header, state words, places of the slots, information block, request;
  2. tools that make media content from finished image files: re-numbered, damaged, torn and hanging images;
  3. `predict()`: which image has to start, how, with which information block (contract 2.3, 4.1, 5.2, 5.3).

Everything is written from the text of the contract ("[n.m]" is one of its sections). Nothing here comes from the ROM code, the BL1
or the firmware: this file is the measure they are held against, so a number that is wrong in one of them shows up here.
"""
import struct
import zlib
from dataclasses import dataclass, field, replace

BLOCK = 512
MAGIC = 0x474D494B                                       # [2.2] "KIMG"
                                                         # [2.2]의 "KIMG"
BL1, FIRMWARE = 1, 2                                     # [2.2] type
                                                         # [2.2]의 종류
HEADER_SIZE, STATE_AT, PAYLOAD_AT = 128, 0x200, 0x1000   # [2.1]
                                                         # 계약 [2.1]
SIG_MAX = 4096

CONFIRM_XOR, TRIAL_XOR, TRIED_XOR = 0x4B4F4B4F, 0x4C495254, 0x44495254             # [2.5]
    # 계약 [2.5]
CONFIRM_AT, TRIAL_AT, TRIED_AT = 0x200, 0x210, (0x220, 0x230, 0x240, 0x250)        # [2.5] offsets in the slot, 16 bytes apart
    # [2.5] slot 내 오프셋은 16바이트 간격이다.

EMMC_BOOT, EMMC_USER, NOR, STREAM = 1, 2, 3, 4           # [3] medium codes
                                                         # [3] 매체 코드
PLACES = {                                               # [3] medium -> slot -> (area, byte offset)
                                                         # [3] 매체와 slot에 따른 영역 및 바이트 오프셋
    EMMC_BOOT: {1: ("boot1", 0), 2: ("boot2", 0), 3: ("boot1", 0x10000), 4: ("boot2", 0x10000)},
    EMMC_USER: {1: ("user", 0x100000), 2: ("user", 0x110000), 3: ("user", 0x120000), 4: ("user", 0x190000)},
    NOR: {1: ("nor", 0x000000), 2: ("nor", 0x010000), 3: ("nor", 0x020000), 4: ("nor", 0x090000)},
}
SLOT_SIZE = {1: 0x10000, 2: 0x10000, 3: 0x70000, 4: 0x70000}
PAIRS = {BL1: (1, 2), FIRMWARE: (3, 4)}

STARTED, USABLE = 0x01, 0x02                             # [2.3]
                                                         # 계약 [2.3]
HOW_CONFIRMED, HOW_TRIAL, HOW_LAST, HOW_STREAM = 1, 2, 3, 4                         # [5.2]
    # 계약 [5.2]

BOOT_WORD = 0x4342574B                                   # [7] r1 at the jump
                                                         # [7] 점프 시점의 r1
REQUEST_MAGIC = 0x3151524B                               # [5.3] "KRQ1"
                                                         # [5.3]의 "KRQ1"
INFO_AT, INFO_END, REQUEST_AT, GATES_AT = 4, 36, 36, 48  # [5]
                                                         # 계약 [5]
RECOVERY = 0x10                                          # [5.3] cmd bit 4
                                                         # [5.3] cmd의 비트 4
HANG = b"\xFE\xE7\xFE\xE7"                               # `b .` twice: the program of a stub that only hangs
                                                         # 멈추기만 하는 스텁 프로그램으로 `b .`을 두 번 쓴다.
GATE_STOP, GATE_SEEN, GATE_GO = 0x53544F50, 0x5345454E, 0x474F4F4F                  # [5.4]
    # 계약 [5.4]


def crc32(data):
    return zlib.crc32(data) & 0xFFFFFFFF                 # [1] the same CRC; selftest.py holds it against the vectors
                                                         # [1] 같은 CRC다. selftest.py가 벡터와 대조한다.


def rnd(size):
    return (size + BLOCK - 1) // BLOCK * BLOCK


# ---- 1. formats -----------------------------------------------------------------------------------------------------------
# 1. 형식

@dataclass(frozen=True)
class Header:
    """[2.2] The 128 bytes at the start of a slot. `hdr_crc` None = compute it when packing."""
    type: int
    payload_size: int
    load_addr: int
    entry: int
    version: int
    payload_crc: int
    ids: tuple                                           # ((chip id, board id), ...) of the valid entries
                                                         # 유효한 항목의 ((칩 ID, 보드 ID), ...)
    cpu: int = 1
    magic: int = MAGIC
    hdr_version: int = 1
    n_ids: int = None                                    # None = the number of `ids`
                                                         # None이면 `ids`의 개수다.
    flags_opt: int = 0
    flags_req: int = 0
    rollback: int = 0
    min_bl1: int = 0
    min_rom: int = 0
    sig_size: int = 0
    stamp: int = 0
    hdr_crc: int = None

    FORMAT = "<I4BHH6I2H2I16H44x"

    def pack(self):
        ids = [word for pair in self.ids for word in pair] + [0] * (16 - 2 * len(self.ids))
        body = struct.pack(self.FORMAT, self.magic, self.hdr_version, self.type, self.cpu,
                           len(self.ids) if self.n_ids is None else self.n_ids, self.flags_opt, self.flags_req,
                           self.payload_size, self.load_addr, self.entry, self.version, self.rollback, self.min_bl1,
                           self.min_rom, self.sig_size, self.stamp, self.payload_crc, *ids)
        return body + struct.pack("<I", crc32(body) if self.hdr_crc is None else self.hdr_crc)

    @classmethod
    def parse(cls, data):
        (magic, hdr_version, kind, cpu, n_ids, flags_opt, flags_req, payload_size, load_addr, entry, version, rollback, min_bl1,
         min_rom, sig_size, stamp, payload_crc, *words) = struct.unpack_from(cls.FORMAT, data)
        pairs = tuple(zip(words[0::2], words[1::2]))
        return cls(kind, payload_size, load_addr, entry, version, payload_crc, pairs[:min(n_ids, 8)], cpu, magic, hdr_version, n_ids,
                   flags_opt, flags_req, rollback, min_bl1, min_rom, sig_size, stamp, struct.unpack_from("<I", data, 124)[0])


class Image:
    """[2.1] One image file, or a changed copy of one."""

    def __init__(self, data, name="image"):
        self.data, self.name = bytes(data), name
        self.header = Header.parse(self.data)

    @property
    def payload(self):
        return self.data[PAYLOAD_AT:PAYLOAD_AT + self.header.payload_size]

    @property
    def crc(self):
        return self.header.hdr_crc

    def word(self, address):
        """A word of the payload by its RAM address."""
        return struct.unpack_from("<I", self.payload, address - self.header.load_addr)[0]

    @property
    def stack(self):
        return self.word(self.header.entry)              # [2.2] word 0 of the vector table
                                                         # [2.2] 벡터 테이블의 워드 0

    @property
    def start(self):
        return self.word(self.header.entry + 4) & ~1     # word 1: the first instruction
                                                         # 워드 1은 첫 명령이다.

    @property
    def hangs(self):
        """Is this one of the stubs of hanging()?"""
        return self.payload[8:] == HANG

    def file_faults(self):
        """[2.1, 2.2, 2.5] What a packing tool did wrong; [] for a good file."""
        h, d, faults = self.header, self.data, []
        t = rnd(h.payload_size) + rnd(h.sig_size)

        def check(good, text):
            if not good:
                faults.append(text)
        check(h.magic == MAGIC and h.hdr_version == 1, "magic or header version")
        check(crc32(d[:124]) == h.hdr_crc, "header CRC")
        check(len(d) == PAYLOAD_AT + t, f"file length {len(d)}, expected {PAYLOAD_AT + t}")
        check(crc32(self.payload) == h.payload_crc, "payload CRC")
        check(d[128:512] == b"\xFF" * 384, "bytes 128..511 are not 0xFF")
        check(d[0x400:0x1000] == b"\xFF" * 3072, "bytes 0x400..0xFFF are not 0xFF")
        check(d[PAYLOAD_AT + h.payload_size:PAYLOAD_AT + rnd(h.payload_size)].strip(b"\0") == b"", "payload padding is not 0")
        check(1 <= h.n_ids <= 8, "n_ids outside 1..8")
        check(d[48 + 4 * min(h.n_ids, 8):124].strip(b"\0") == b"", "unused identities or reserved bytes are not 0")
        check(h.type in (BL1, FIRMWARE) and not h.flags_opt and not h.flags_req, "type or flags")
        check(h.type == FIRMWARE or h.min_bl1 == 0, "a BL1 image states min_bl1")
        check(not {h.hdr_crc ^ x for x in (CONFIRM_XOR, TRIAL_XOR, TRIED_XOR)} & {0, 0xFFFFFFFF}, "forbidden hdr_crc")
        return faults


@dataclass(frozen=True)
class Info:
    """[5.2] The information block."""
    rom: int = 0
    medium: int = 0
    reset: int = 0
    cores: int = 1
    flags: int = 0
    bl1_slot: int = 0
    bl1_how: int = 0
    fw_slot: int = 0
    fw_how: int = 0
    reject: tuple = (0, 0, 0, 0)
    bl1_version: int = 0
    clk_hz: int = 0
    version: int = 1
    crc: int = None

    FORMAT = "<II4B4B4BII"

    def pack(self):
        body = struct.pack(self.FORMAT, self.version, self.rom, self.medium, self.reset, self.cores, self.flags, self.bl1_slot,
                           self.bl1_how, self.fw_slot, self.fw_how, *self.reject, self.bl1_version, self.clk_hz)
        return body + struct.pack("<I", crc32(body) if self.crc is None else self.crc)

    @classmethod
    def parse(cls, data):
        """`data` = the 32 bytes from offset 4 of the shared block."""
        w = struct.unpack_from(cls.FORMAT + "I", data)
        return cls(version=w[0], rom=w[1], medium=w[2], reset=w[3], cores=w[4], flags=w[5], bl1_slot=w[6], bl1_how=w[7], fw_slot=w[8],
                   fw_how=w[9], reject=tuple(w[10:14]), bl1_version=w[14], clk_hz=w[15], crc=w[16])

    @property
    def valid(self):
        return self.version == 1 and crc32(self.pack()[:28]) == self.crc

    def __str__(self):
        return (f"rom {self.rom:08X} medium {self.medium} reset {self.reset} cores {self.cores} flags {self.flags:02X} "
                f"bl1 {self.bl1_slot}/{self.bl1_how} v{self.bl1_version} fw {self.fw_slot}/{self.fw_how} rejects "
                + " ".join(f"{code:02X}" for code in self.reject) + f" clk {self.clk_hz} {'ok' if self.valid else 'INVALID'}")


def request(cmd):
    """[5.3] The 12 bytes of a valid request."""
    return struct.pack("<3I", REQUEST_MAGIC, cmd, cmd ^ 0xFFFFFFFF)


def request_cmd(data):
    """The cmd of a request, or None if it is not valid."""
    magic, cmd, check = struct.unpack("<3I", data)
    return cmd if magic == REQUEST_MAGIC and check == cmd ^ 0xFFFFFFFF else None


def try_slot(slot, seconds=0, firmware_bits=0):
    """[5.3] The cmd word that asks for one trial start of a slot."""
    return (slot if slot <= 2 else (slot - 2) << 2) | seconds << 8 | firmware_bits << 16


def request_after_rom(data):
    """[5.3] What the ROM leaves: bits 7:0 cleared and check renewed; an invalid request loses its magic."""
    cmd = request_cmd(data)
    return bytes(4) + data[4:] if cmd is None else request(cmd & ~0xFF)


def request_after_bl1(data):
    """[5.3] A BL1 takes the seconds and clears them."""
    cmd = request_cmd(data)
    return data if cmd is None else request(cmd & ~0xFFFF)


# ---- 2. media content ----------------------------------------------------------------------------------------------------------
# 2. 매체 내용

def slot_bytes(image, confirm=False, trial=False, tried=0):
    """The image file with state words set. The file itself is not repacked."""
    data = bytearray(image.data)

    def word(at, xor):
        struct.pack_into("<I", data, at, image.crc ^ xor)
    if confirm:
        word(CONFIRM_AT, CONFIRM_XOR)
    if trial:
        word(TRIAL_AT, TRIAL_XOR)
    for n in range(tried):
        word(TRIED_AT[n], TRIED_XOR)
    return bytes(data)


def reheader(image, name=None, **changes):
    """The same payload under another header: another version, min_bl1, identity ... (the CRC of the header is renewed)."""
    header = replace(image.header, hdr_crc=None, **changes)
    if "ids" in changes:
        header = replace(header, n_ids=None)
    return Image(header.pack() + image.data[HEADER_SIZE:], name or f"{image.name}'")


def flip(data, at, bit=0):
    """One bit of a slot changed."""
    out = bytearray(data)
    out[at] ^= 1 << bit
    return bytes(out)


def torn_payload(data):
    """[4.4] A slot whose writer was cut off after the header although half of the payload is missing."""
    size = Header.parse(data).payload_size
    keep = PAYLOAD_AT + size // 2
    return data[:keep] + b"\xFF" * (len(data) - keep)


def hanging(kind, chip, version, name="hang"):
    """An image that starts and then does nothing: a vector table and `b .`, twice. For a story in which an image hangs."""
    base, size = chip.code_ram
    load = base if kind == FIRMWARE else base + size - chip.loader_area
    payload = struct.pack("<II", chip.data_ram[0] + chip.data_ram[1], load + 8 | 1) + HANG
    header = Header(kind, len(payload), load, load, version, crc32(payload), ((chip.id, 0),), chip.cpu_kinds[0])
    data = header.pack().ljust(PAYLOAD_AT, b"\xFF") + payload.ljust(rnd(len(payload)), b"\0")
    return Image(data, name)


# ---- 3. what has to happen -------------------------------------------------------------------------------------------------------
# 3. 일어나야 할 동작

@dataclass(frozen=True)
class Chip:
    """[1, 9] The chip table, read from chips/<name>.json."""
    name: str
    id: int
    rom_version: int
    rom_board: int                                       # board id the ROM knows, 0 = unknown
                                                         # ROM이 아는 보드 ID로 0이면 모른다.
    rom: tuple                                           # (base, size)
                                                         # (기준 주소, 크기)
    code_ram: tuple
    data_ram: tuple
    loader_area: int                                     # bytes at the end of code RAM
                                                         # 코드 RAM 끝의 바이트 수
    loader_data: int                                     # bytes at the end of data RAM [6]
                                                         # 데이터 RAM 끝의 바이트 수 [6]
    cores: int
    cpu_kinds: tuple
    clock_hz: int
    devices: dict = field(default_factory=dict, hash=False, compare=False)
    cpu: str = "cortex-m0"                               # what the simulator runs: cortex-m0 or cortex-m3
                                                         # 시뮬레이터가 실행하는 cortex-m0 또는 cortex-m3
    irq_lines: int = 32
    priority_bits: int = 2
    test_port: bool = True                               # the way of the stand-in firmware to the state words
                                                         # 대체 펌웨어가 상태 워드에 접근하는 경로
    boards: dict = field(default_factory=dict, hash=False, compare=False)

    @property
    def vtor(self):
        """The CPU has a vector base register, so the exceptions of an image do not go through the relay word [5.5]."""
        return self.cpu != "cortex-m0"

    def window(self, bl1=None):
        """[6] Where a loader may put an image: the ROM (bl1 None) all of code RAM, a BL1 what is below itself."""
        base, size = self.code_ram
        return (base, size) if bl1 is None else (base, bl1.header.load_addr - base)


@dataclass(frozen=True)
class Loader:
    """What one loader knows when it checks an image [2.3]."""
    name: str                                            # "rom" or "bl1"
                                                         # "rom" 또는 "bl1"
    chip: Chip
    board: int
    window: tuple
    version: int = 0                                     # of the BL1 itself
                                                         # BL1 자체의 값

    def reject(self, data, kind, slot_size):
        """[2.3] The checks 0x10..0x1A in their order. `data` None = the medium cannot be read.
        A LOST state block is no reject."""
        if data is None or data[:BLOCK] == LOST:
            return 0x10
        h, chip = Header.parse(data), self.chip
        if h.magic != MAGIC:
            return 0x11
        if h.hdr_version != 1:
            return 0x12
        if crc32(data[:124]) != h.hdr_crc:
            return 0x13
        if kind and h.type != kind or h.type not in (BL1, FIRMWARE):
            return 0x14
        if h.flags_req:
            return 0x15
        if h.cpu not in chip.cpu_kinds:
            return 0x16
        if not any(c == chip.id and (b == 0 or self.board == 0 or b == self.board) for c, b in h.ids):
            return 0x17
        low, size = self.window
        total = rnd(h.payload_size) + rnd(h.sig_size)
        if not (8 <= h.payload_size <= slot_size - PAYLOAD_AT and h.sig_size <= SIG_MAX and total <= slot_size - PAYLOAD_AT
                and h.load_addr % 4 == 0 and low <= h.load_addr and h.load_addr + total <= low + size
                and h.entry % 4 == 0 and h.load_addr <= h.entry <= h.load_addr + h.payload_size - 8):
            return 0x18
        if h.min_rom > chip.rom_version:
            return 0x19
        if h.type == FIRMWARE and (h.min_bl1 != 0 if self.name == "rom" else h.min_bl1 > self.version):
            return 0x1A
        return 0

    @staticmethod
    def load(data):
        """[2.3] 0x21, the check of the loaded payload. No loader of this test has a signature hook."""
        h = Header.parse(data)
        return 0 if crc32(data[PAYLOAD_AT:PAYLOAD_AT + h.payload_size]) == h.payload_crc else 0x21


LOST = b"\xE1\x0C" * (BLOCK // 2)                        # stands in the content of a slot for a block that the device cannot read
                                                         # slot 내용에서 장치가 읽지 못하는 블록을 나타낸다.


def state(data):
    """[2.5] (confirmed, trial, number of tried words) of a slot. A state block that cannot be read has no word set [2.3]."""
    if data[STATE_AT:STATE_AT + BLOCK] == LOST:
        return False, False, 0
    crc = struct.unpack_from("<I", data, 124)[0]

    def is_set(at, xor):
        return struct.unpack_from("<I", data, at)[0] == crc ^ xor
    return is_set(CONFIRM_AT, CONFIRM_XOR), is_set(TRIAL_AT, TRIAL_XOR), sum(is_set(at, TRIED_XOR) for at in TRIED_AT)


@dataclass
class Start:
    """One image that has to start."""
    stage: str                                           # "bl1" or "fw"
                                                         # "bl1" 또는 "fw"
    slot: int
    how: int
    version: int
    info: Info


@dataclass
class Prediction:
    starts: list
    end: str                                             # "fw", "stream" (the ROM asks with `?`), "bl1-reset" (BL1 found nothing)
                                                         # "fw", "stream"(ROM이 `?`로 요청), "bl1-reset"(BL1이 아무것도 찾지 못함)
    info: Info                                           # after the last start, or what the rejects are when the ROM asks
                                                         # 마지막 시작 후의 값 또는 ROM이 요청할 때의 거부 코드
    tried: tuple = None                                  # (slot, n): BL1 sets tried[n] of this slot before it loads it
                                                         # (slot, n)이면 BL1이 해당 slot을 로드하기 전에 tried[n]을 설정한다.


def _pair(loader, content, kind, classes, rejects, trial_of):
    """[4.1] One pass over one pair. Returns (slot, how) of the image that starts, or None; fills `rejects`."""
    usable = []
    for slot in PAIRS[kind]:
        data = content(slot)
        code = loader.reject(data, kind, SLOT_SIZE[slot])
        rejects[slot - 1] = code or USABLE
        if not code:
            confirmed, _, _ = state(data)
            rank = "TCU".index("T" if trial_of(slot, data) else "C" if confirmed else "U")
            usable.append((rank, -Header.parse(data).version, slot, confirmed))
    for rank, _, slot, confirmed in sorted(usable):
        if "TCU"[rank] not in classes:
            continue
        code = loader.load(content(slot))
        rejects[slot - 1] = code or STARTED
        if not code:
            return slot, HOW_CONFIRMED if confirmed else HOW_TRIAL if rank == 0 else HOW_LAST
    return None


def predict(chip, media, cmd=None, bl1_board=0, trials=1):
    """[4.1] What one start must do.

    media: [(medium code, slot content as a function of the slot number, None = unreadable)] in the order of the ROM.
    cmd: the cmd word of a valid request, or None. bl1_board: the board id the BL1 images were built for.
    """
    cmd = cmd or 0
    asked = [{1: 1, 2: 2}.get(cmd & 3), {1: 3, 2: 4}.get(cmd >> 2 & 3)]     # 3 is no slot in either field
        # 두 필드 모두 3은 slot을 뜻하지 않는다.
    info = Info(rom=chip.id << 16 | chip.rom_version, cores=chip.cores, flags=1 if cmd & 0xFF else 0)
    if cmd & RECOVERY:
        return Prediction([], "stream", info)
    rom = Loader("rom", chip, chip.rom_board, chip.window())
    for medium, content in media:
        rejects = [0, 0, 0, 0]
        for classes in ("TC", "TCU"):                                       # pass 1, pass 2
            # 1차, 2차
            for kind in (BL1, FIRMWARE):
                found = _pair(rom, content, kind, classes, rejects, lambda slot, data: slot in asked)
                if not found:
                    continue
                slot, how = found
                version = Header.parse(content(slot)).version
                info = replace(info, medium=medium, reject=tuple(rejects))
                if kind == FIRMWARE:
                    info = replace(info, fw_slot=slot, fw_how=how)
                    return Prediction([Start("fw", slot, how, version, info)], "fw", info)
                info = replace(info, bl1_slot=slot, bl1_how=how, bl1_version=version)
                first = Start("bl1", slot, how, version, info)
                after = predict_bl1(chip, Image(content(slot)), content, info, bl1_board, trials)
                return Prediction([first] + after.starts, after.end, after.info, after.tried)
        info = replace(info, medium=medium, reject=tuple(rejects))
    return Prediction([], "stream", info)


def predict_bl1(chip, image, content, info, board, trials=1, own_version=None):
    """[4.1] The part of a BL1 that was started with `info`: the firmware pair in one pass."""
    loader = Loader("bl1", chip, board, chip.window(image), image.header.version if own_version is None else own_version)
    rejects = list(info.reject)

    def on_trial(slot, data):
        confirmed, trial, tried = state(data)
        return not confirmed and trial and tried < trials
    found = _pair(loader, content, FIRMWARE, "TCU", rejects, on_trial)
    tried = next(((s, state(content(s))[2]) for s in PAIRS[FIRMWARE]
                  if not loader.reject(content(s), FIRMWARE, SLOT_SIZE[s]) and on_trial(s, content(s))), None)
    info = replace(info, reject=tuple(rejects))
    if not found:
        return Prediction([], "bl1-reset", info, tried)
    slot, how = found
    info = replace(info, fw_slot=slot, fw_how=how)
    return Prediction([Start("fw", slot, how, Header.parse(content(slot)).version, info)], "fw", info, tried)
