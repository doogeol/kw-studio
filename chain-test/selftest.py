#!/usr/bin/env python3
"""Tests of the chain test itself: contract.py against every byte vector of the contract, the simulator and the models against small
stubs, the Cortex-M3 of the simulator against QEMU. Needs none of the three projects.

    python3 selftest.py [NAME ...]      one line per test. Exit status 0: all passed; 1: one failed; 2: none failed, but one could not
                                        run (cortex_m3_like_qemu needs arm-none-eabi-gcc and qemu-system-arm)
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
import contract as c                                     # noqa: E402  (no __pycache__ in this folder)
from bench import Bench, load_chip                       # noqa: E402
from hosts import Clocks, DwMshc, PlaceholderSpi, PlaceholderUart, Sdhci     # noqa: E402
from cmsim import Machine                                # noqa: E402
from media import Emmc, Nor, Sender                      # noqa: E402

TESTS = []


class NotRun(Exception):
    pass


def test(function):
    TESTS.append(function)
    return function


def equal(got, wanted, what=""):
    if got != wanted:
        raise AssertionError(f"{what}: got {got!r}, expected {wanted!r}")


# ---- the vectors of contract section 10 -----------------------------------------------------------------------------------------------
# 계약 10절의 벡터

def image_of(header, crc, payload, words=()):
    """The bytes of a slot from the notation of section 10: the first bytes of the header, hdr_crc, the state words, the payload."""
    data = bytearray(b"\xFF" * c.PAYLOAD_AT)
    data[:128] = bytes.fromhex(header).ljust(124, b"\0") + bytes.fromhex(crc)
    for at, word in words:
        data[at:at + 4] = bytes.fromhex(word)
    return bytes(data) + bytes.fromhex(payload).ljust(512, b"\0")


FW_PAYLOAD = "00 00 01 20 09 00 00 10 FE E7 FE E7 FE E7 FE E7"
E1 = image_of("""4B 49 4D 47 01 02 01 01 00 00 00 00 10 00 00 00  00 00 00 10 00 00 00 10 02 00 01 00 00 00 00 00
                 00 00 00 00 00 00 00 00 24 12 26 20 28 78 6C 14  01 4B 01 00""", "22 DC 78 BE", FW_PAYLOAD, [(0x200, "6D 97 37 F5")])
E2 = image_of("""4B 49 4D 47 01 01 01 01 00 00 00 00 10 00 00 00  00 C0 01 10 00 C0 01 10 03 00 00 00 00 00 00 00
                 00 00 00 00 00 00 00 00 07 00 00 00 66 3F 07 5A  01 4B 00 00""", "46 92 0D 0D",
              "00 00 01 20 09 C0 01 10 FE E7 FE E7 FE E7 FE E7")
E6 = image_of("""4B 49 4D 47 01 02 01 01 00 00 00 00 10 00 00 00  00 00 00 10 00 00 00 10 03 00 01 00 00 00 00 00
                 00 00 00 00 00 00 00 00 00 00 00 00 28 78 6C 14  7F 4B 00 00""", "9A 67 2F 13", FW_PAYLOAD)
E7 = image_of("""4B 49 4D 47 01 02 01 01 00 00 00 00 00 20 00 00  00 F0 01 10 00 F0 01 10 03 00 01 00 00 00 00 00
                 00 00 00 00 00 00 00 00 00 00 00 00 78 56 34 12  01 4B 00 00""", "E8 71 B3 42", FW_PAYLOAD)
E8 = image_of("""4B 49 4D 47 01 02 01 02 00 00 00 00 10 00 00 00  00 00 00 10 00 00 00 10 00 00 02 00 00 00 00 00
                 02 00 00 00 01 00 00 00 00 00 00 00 28 78 6C 14  7F 4B 00 00 01 4B 02 00""", "1E 6F 8A 2E", FW_PAYLOAD)
E9 = image_of("""4B 49 4D 47 01 02 01 01 00 00 00 00 10 00 00 00  00 00 00 10 00 00 00 10 02 00 01 00 00 00 00 00
                 00 00 00 00 00 00 00 00 24 12 26 20 28 78 6C 14  01 4B 01 00""", "22 DC 78 BE", FW_PAYLOAD,
              [(0x210, "76 8E 31 F2"), (0x220, "76 8E 31 FA")])
CHIP = load_chip("kwref_arm")
ROM = c.Loader("rom", CHIP, 0, CHIP.window())
EMPTY = b"\xFF" * 0x1000


def bl1_loader(version, board):
    return c.Loader("bl1", CHIP, board, CHIP.window(c.Image(E2)), version)


def start(slots, **options):
    return c.predict(CHIP, [(c.EMMC_BOOT, lambda slot: slots.get(slot, EMPTY))], **options)


@test
def crc_vectors():
    for data, crc in ((b"123456789", 0xCBF43926), (b"KIMG", 0xBF755314), (bytes(124), 0x15D70E0C)):
        equal(c.crc32(data), crc, "CRC-32")
    crc = 0xFFFFFFFF                                     # and the definition of section 1, bit by bit
                                                         # 1절의 정의도 비트 단위로 확인한다.
    for byte in b"123456789":
        crc ^= byte
        for _ in range(8):
            crc = crc >> 1 ^ (0xEDB88320 if crc & 1 else 0)
    equal(crc ^ 0xFFFFFFFF, 0xCBF43926, "definition of the CRC")


@test
def e1_firmware():
    image = c.Image(E1)
    equal(image.file_faults(), [], "E1")
    equal((image.header.version, image.header.payload_crc, image.header.ids), (0x10002, 0x146C7828, ((0x4B01, 1),)), "E1 fields")
    equal(image.header.pack(), E1[:128], "E1 packed again")
    equal((ROM.reject(E1, c.FIRMWARE, 0x70000), ROM.load(E1), c.state(E1)), (0, 0, (True, False, 0)), "E1 verdict")
    equal(bl1_loader(3, 1).reject(E1, c.FIRMWARE, 0x70000), 0, "E1 for a BL1")
    equal([(s.stage, s.slot, s.how) for s in start({3: E1}).starts], [("fw", 3, 1)], "E1 direct")
    confirmed_bl1 = c.slot_bytes(c.Image(E2), confirm=True)
    equal([(s.stage, s.slot, s.how) for s in start({1: confirmed_bl1, 3: E1}).starts], [("bl1", 1, 1), ("fw", 3, 1)], "E1 with a BL1")
    equal(c.slot_bytes(c.Image(E1)), E1, "nothing repacked")


@test
def e2_bl1():
    equal(c.Image(E2).file_faults(), [], "E2")
    equal((ROM.reject(E2, c.BL1, 0x10000), c.state(E2)), (0, (False, False, 0)), "E2 verdict")
    equal(c.slot_bytes(c.Image(E2), confirm=True)[0x200:0x204].hex(" "), "09 d9 42 46", "E2 confirmed")
    equal([(s.stage, s.slot, s.how) for s in start({1: E2, 3: E1}).starts], [("fw", 3, 1)], "a confirmed firmware goes first")
    equal([(s.stage, s.slot, s.how) for s in start({1: E2, 3: E1}, cmd=1).starts], [("bl1", 1, 2), ("fw", 3, 1)], "E2 requested")
    equal([(s.stage, s.slot, s.how) for s in start({1: E2}).starts], [("bl1", 1, 3)], "E2 alone")


@test
def e3_to_e5_damage():
    e3 = c.flip(E1, 0x18)
    equal(e3[0x18], 3, "E3")
    equal((c.crc32(e3[:124]), ROM.reject(e3, c.FIRMWARE, 0x70000)), (0xCBE71ABF, 0x13), "E3")
    e4 = c.flip(E1, 0x100F, 7)
    equal(e4[0x100F], 0x67, "E4")
    equal((ROM.reject(e4, c.FIRMWARE, 0x70000), ROM.load(e4), c.crc32(e4[0x1000:0x1010])), (0, 0x21, 0xF9D4FB08), "E4")
    e5 = E1[:0x200] + bytes.fromhex("09D94246") + E1[0x204:]
    equal((ROM.reject(e5, c.FIRMWARE, 0x70000), c.state(e5)), (0, (False, False, 0)), "E5")


@test
def e6_to_e8_refused():
    equal(ROM.reject(E6, c.FIRMWARE, 0x70000), 0x17, "E6")
    equal(ROM.reject(E7, c.FIRMWARE, 0x70000), 0x18, "E7")
    equal(ROM.reject(E8, c.FIRMWARE, 0x70000), 0x1A, "E8 for the ROM")
    for version, board, code in ((1, 2, 0x1A), (1, 0, 0x1A), (2, 2, 0), (2, 0, 0), (1, 1, 0x17), (2, 1, 0x17)):
        equal(bl1_loader(version, board).reject(E8, c.FIRMWARE, 0x70000), code, f"E8 for BL1 {version} of board {board}")
    equal([(s.slot, s.how) for s in c.predict_bl1(CHIP, c.Image(E2), lambda s: {4: E8}.get(s, EMPTY), c.Info(), 2).starts], [(4, 3)], "E8")


@test
def e9_after_one_trial():
    image = c.Image(E1)
    equal(c.slot_bytes(c.Image(c.reheader(image).data[:0x200] + b"\xFF" * 512 + E1[0x400:]), trial=True, tried=1), E9, "E9 made")
    equal(c.state(E9), (False, True, 1), "E9")
    for trials, how, tried in ((1, 3, None), (2, 2, (3, 1))):
        found = c.predict_bl1(CHIP, c.Image(E2), lambda s: {3: E9}.get(s, EMPTY), c.Info(), 1, trials)
        equal((found.starts[0].how, found.tried), (how, tried), f"E9 with N = {trials}")
    equal(start({3: E9}).starts[0].how, 3, "E9 for the ROM")
    equal(start({3: E9}, cmd=c.try_slot(3)).starts[0].how, 2, "E9 requested")


@test
def lost_blocks():
    """[2.3, 4.1] A state block that cannot be read is no reject: class U. A header block is one."""
    good = c.slot_bytes(c.Image(E1), confirm=True)
    lost = good[:0x200] + c.LOST + good[0x400:]
    equal(c.state(lost), (False, False, 0), "no word")
    equal([(s.slot, s.how) for s in start({3: lost}).starts], [(3, 3)], "alone")
    equal([(s.slot, s.how) for s in start({3: lost, 4: good}).starts], [(4, 1)], "beside a confirmed one")
    equal([(s.slot, s.how) for s in start({3: lost}, cmd=c.try_slot(3)).starts], [(3, 2)], "requested")
    equal(start({3: c.LOST + good[0x200:], 4: good}).info.reject, (0x11, 0x11, 0x10, 1), "header block")


@test
def every_reject_code():
    """The checks one by one and in their order [2.3]."""
    image = c.Image(E1)

    def code(**changes):
        return ROM.reject(c.reheader(image, **changes).data, c.FIRMWARE, 0x70000)
    equal(ROM.reject(None, c.FIRMWARE, 0x70000), 0x10, "unreadable")
    equal(ROM.reject(EMPTY, c.FIRMWARE, 0x70000), 0x11, "erased")
    top = 0x10020000
    for wanted, changes in (
            (0x11, {"magic": 0}), (0x12, {"hdr_version": 2}), (0x14, {"type": 1}), (0x15, {"flags_req": 4}), (0, {"flags_opt": 4}),
            (0x16, {"cpu": 3}), (0x17, {"ids": ((0x4B02, 0),)}), (0, {"ids": ((1, 0),) * 7 + ((0x4B01, 9),)}), (0x17, {"n_ids": 0}),
            (0x18, {"payload_size": 7}), (0x18, {"payload_size": 0x6F001}), (0x18, {"payload_size": 0xFFFFFFF0}),
            (0x18, {"load_addr": 0x10000002, "entry": 0x10000004}), (0x18, {"load_addr": 0x0FFFFFFC}),
            (0x18, {"entry": 0x10000002}), (0x18, {"entry": 0x1000000C}), (0, {"entry": 0x10000008}), (0x18, {"sig_size": 4097}),
            (0, {"load_addr": top - 512, "entry": top - 512}), (0x18, {"load_addr": top - 508, "entry": top - 508}),
            (0x18, {"load_addr": top - 512, "entry": top - 512, "sig_size": 1}), (0x19, {"min_rom": 2}), (0, {"min_rom": 1}),
            (0x1A, {"min_bl1": 1}), (0x19, {"min_rom": 2, "min_bl1": 1})):
        equal(code(**changes), wanted, str(changes))
    low = c.Image(E2).header.load_addr
    equal(bl1_loader(3, 1).reject(c.reheader(image, load_addr=low - 512, entry=low - 512).data, 2, 0x70000), 0, "below the BL1")
    equal(bl1_loader(3, 1).reject(c.reheader(image, load_addr=low - 508, entry=low - 508).data, 2, 0x70000), 0x18, "reaches the BL1")


@test
def information_blocks():
    vectors = {
        "I1": ("01 00 00 00 01 00 01 4B 01 01 02 20 01 01 03 01 01 02 01 02 03 00 00 00 00 6C DC 02 B9 71 6F 9C",
               c.Info(0x4B010001, 1, 1, 2, 0x20, 1, 1, 3, 1, (1, 2, 1, 2), 3, 48_000_000)),
        "I2": ("01 00 00 00 01 00 01 4B 03 04 02 05 00 00 04 02 11 11 02 01 00 00 00 00 00 12 7A 00 84 28 B7 52",
               c.Info(0x4B010001, 3, 4, 2, 0x05, 0, 0, 4, 2, (0x11, 0x11, 2, 1), 0, 8_000_000)),
        "I3": ("01 00 00 00 01 00 01 4B 01 03 02 00 01 01 03 03 01 21 01 13 03 00 00 00 00 12 7A 00 04 70 DD 4A",
               c.Info(0x4B010001, 1, 3, 2, 0x00, 1, 1, 3, 3, (1, 0x21, 1, 0x13), 3, 8_000_000))}
    for name, (text, info) in vectors.items():
        data = bytes.fromhex(text)
        equal(info.pack(), data, name)
        equal(c.Info.parse(data).valid, True, name)
    i4 = bytearray.fromhex(vectors["I1"][0])
    i4[0x12 - 4] = 4
    equal((c.Info.parse(bytes(i4)).valid, c.crc32(bytes(i4[:28]))), (False, 0xF9A2DB79), "I4")


@test
def requests():
    r1, r2, r3, r4, r5, r1_after, r3_after = (bytes.fromhex(t) for t in (
        "4B 52 51 31 08 0A 00 00 F7 F5 FF FF", "4B 52 51 31 08 0A 00 00 F6 F5 FF FF", "4B 52 51 31 01 00 01 00 FE FF FE FF",
        "4B 52 51 31 10 00 00 00 EF FF FF FF", "4B 52 51 31 10 00 33 00 EF FF CC FF",
        "4B 52 51 31 00 0A 00 00 FF F5 FF FF", "4B 52 51 31 00 00 01 00 FF FF FE FF"))
    equal(c.request(c.try_slot(4, 10)), r1, "R1")
    equal(c.request_cmd(r2), None, "R2")
    equal(c.request(c.try_slot(1, 0, 1)), r3, "R3")
    equal(c.request(c.RECOVERY), r4, "R4")
    equal(c.request(c.RECOVERY | 0x00330000), r5, "R5")
    equal((c.request_after_rom(r1), c.request_after_rom(r3)), (r1_after, r3_after), "after the ROM")
    equal(c.request_after_rom(r2)[:4], bytes(4), "R2 after the ROM")
    equal(c.request_after_bl1(r1_after), c.request(0), "after the BL1")


@test
def places():
    """No two slots of a medium overlap, and the numbers of section 3."""
    for medium, slots in c.PLACES.items():
        spans = sorted((area, at, at + c.SLOT_SIZE[slot]) for slot, (area, at) in slots.items())
        for one, two in zip(spans, spans[1:]):
            equal(one[0] != two[0] or one[2] <= two[1], True, f"medium {medium}: {one} {two}")
    equal(c.PLACES[c.NOR][4][1] + c.SLOT_SIZE[4], 0x100000, "end of slot 4 on NOR")


# ---- the simulator ----------------------------------------------------------------------------------------------------------------------
# 시뮬레이터

@test
def simulator_stub():
    """A hand-assembled ROM: core 0 counts to 3 in RAM, core 1 reads its number and stays. Two stop addresses."""
    code = (0x4806,          # 08  ldr r0, [pc, #24]   -> core number register
                             # 08 ldr r0, [pc, #24]로 코어 번호 레지스터 주소를 읽는다.
            0x6800,          # 0A  ldr r0, [r0]
                             # 0A ldr r0, [r0] 명령
            0x2800,          # 0C  cmp r0, #0
                             # 0C cmp r0, #0 명령
            0xD1FE,          # 0E  bne .               core 1 stays here
                             # 0E bne . 에서 코어 1은 여기 머문다.
            0x4905,          # 10  ldr r1, [pc, #20]   -> RAM
                             # 10 ldr r1, [pc, #20]으로 RAM 주소를 읽는다.
            0x2000,          # 12  movs r0, #0
                             # 12 movs r0, #0 명령
            0x3001,          # 14  adds r0, #1
                             # 14 adds r0, #1 명령
            0x6008,          # 16  str r0, [r1]
                             # 16 str r0, [r1] 명령
            0x2803,          # 18  cmp r0, #3
                             # 18 cmp r0, #3 명령
            0xD1FB,          # 1A  bne 0x14
                             # 1A bne 0x14 명령
            0x6010,          # 1C  str r0, [r2]        r2 = 0: a write to ROM is a fault
                             # 1C str r0, [r2]에서 r2 = 0이다. ROM에 쓰면 fault가 난다.
            0xE7FE)          # 1E  b .
                             # 1E b . 명령
    rom = struct.pack("<II", 0x20001000, 0x09) + struct.pack("<12H", *code)
    rom += struct.pack("<3I", 0, 0x40000000, 0x20000000)
    # the literals: 0x08 + 4 + 24 = 0x24, 0x10 + 4 + 20 = 0x28
    # 리터럴 주소는 0x08 + 4 + 24 = 0x24, 0x10 + 4 + 20 = 0x28이다.
    m, faults = Machine(ncores=2), []
    m.map_rom(0, rom)
    m.map_ram(0x20000000, 0x1000, 0xA5)
    m.map_mmio(0x40000000, 4, lambda addr, size, core: core)
    m.on_fault = lambda cpu, reason: (faults.append((cpu.index, reason)), m.stop("fault"))
    m.reset()
    equal((m.run(100, {0x14, 0x1C}), m.cores[0].pc), ("until", 0x14), "first stop")
    equal((m.run(100, {0x14, 0x1C}), m.cores[0].pc), ("until", 0x14), "second time round")
    equal((m.run(100, {0x1C, 0x1000}), m.cores[0].pc, m.read32(0x20000000)), ("until", 0x1C, 3), "last stop")
    equal((m.run(100), faults[0][0]), ("fault", 0), "write to ROM")
    equal(m.cores[1].pc, 0x0E, "core 1")


@test
def interrupt_lines():
    """An interrupt line with a level, on both kinds of core: its handler runs again and again until the line is low."""
    for options in ({}, {"cpu": "cortex-m3", "irqs": 32, "prio_bits": 3}):
        m = Machine(**options)
        rom = struct.pack("<II", 0x20001000, 0x51).ljust(0x40, b"\0") + struct.pack("<I", 0x61)
        rom = rom.ljust(0x50, b"\0") + struct.pack("<H", 0xE7FE)                                    # 50  b .
            # 50 b . 명령
        m.map_rom(0, rom.ljust(0x60, b"\0") + struct.pack("<2H", 0x3401, 0x4770))                   # 60  adds r4, #1; bx lr
            # 60 adds r4, #1과 bx lr 명령
        m.map_ram(0x20000000, 0x1000)
        m.reset()
        core, seen = m.cores[0], []
        core.watch_arrival(0x60, 0x64, lambda cpu: seen.append(cpu.pc))
        core.set_line(0, True)
        m.run(20)
        equal((core.regs[4], core.pending >> 16), (0, 1), "a line that is not enabled")
        core.enabled |= 1 << 16
        core.attn = True
        m.run(40)
        equal((core.regs[4] > 3, seen), (True, [0x60]), "the line stays high")
        core.set_line(0, False)
        m.run(20)
        count = core.regs[4]
        m.run(20)
        equal((core.regs[4], core.pending), (count, 0), "the line is low")
        core.enabled &= ~(1 << 16)
        core.set_line(0, True)
        core._scs_write(0xE000E280, 4, 1)
        equal(core.pending >> 16, 1, "the pending bit is taken back while the line is high")


@test
def cortex_m3_like_qemu():
    """selftest_m3.S in the simulator and on QEMU: arithmetic and flags, IT, exceptions with BASEPRI, stacking, faults."""
    gcc, qemu = shutil.which("arm-none-eabi-gcc"), shutil.which("qemu-system-arm")
    if not gcc or not qemu:
        raise NotRun("needs arm-none-eabi-gcc and qemu-system-arm")
    here = os.path.dirname(os.path.abspath(__file__))
    with tempfile.TemporaryDirectory() as folder:
        elf, raw, sent = (os.path.join(folder, name) for name in ("m3.elf", "m3.bin", "sent.bin"))
        subprocess.run([gcc, "-mcpu=cortex-m3", "-mthumb", "-nostdlib", "-Wl,--build-id=none", "-Wl,--section-start=.vectors=0",
                        "-Wl,-Ttext=0x200", "-Wl,-e,start", os.path.join(here, "selftest_m3.S"), "-o", elf], check=True)
        subprocess.run([gcc.replace("-gcc", "-objcopy"), "-O", "binary", elf, raw], check=True)
        subprocess.run([qemu, "-M", "mps2-an385", "-display", "none", "-monitor", "none", "-serial", "file:" + sent,
                        "-semihosting-config", "enable=on,target=native", "-kernel", elf], check=True, timeout=60)
        with open(raw, "rb") as file:
            code = file.read()
        with open(sent, "rb") as file:
            wanted = file.read()
    for schedule in ("lockstep", "cycles"):
        m, out = Machine(cpu="cortex-m3", irqs=32, prio_bits=3, undefined="fault", schedule=schedule), bytearray()
        m.map_rom(0, code.ljust(0x4000, b"\xFF"))
        m.map_ram(0x20000000, 0x20000)
        m.map_mmio(0x40004000, 0x20, None, lambda addr, size, value, core: addr == 0x40004000 and out.append(value & 0xFF))
        m.on_bkpt = lambda cpu, number: m.stop("end") or True
        m.reset()
        equal(m.run(100_000), "end", "the program in the simulator")
        words = [struct.unpack(f"<{len(x) // 4}I", bytes(x)) for x in (out, wanted)]
        equal(len(words[1]) > 80, True, "words from QEMU")
        for number, (got, want) in enumerate(zip(*words)):
            equal(hex(got), hex(want), f"word {number}, {schedule}")
        equal(len(words[0]), len(words[1]), "number of words")


# ---- the models -------------------------------------------------------------------------------------------------------------------------
# 모델

class World:
    """What media.py asks for, with a clock that every register access moves on by two CPU cycles."""

    def __init__(self):
        self.now, self.cpu_hz, self.stage, self.notes, self.writes = 0, 8_000_000, "rom", [], []

    def violation(self, text):
        self.notes.append(text)

    def touched(self):
        pass

    def fifo(self, depth):
        return depth if self.stage == "fw" else 1

    def on_write(self, area, offset, old, new):
        self.writes.append((area, offset, len(new)))


class Stub:
    """The shortest driver that can use an eMMC host model: one method per host for a command and for a data block."""

    def __init__(self, host_class, **device):
        self.world = World()
        self.card = Emmc(self.world, **device)
        self.host = host_class(self.world, self.card, 8_000_000)

    def rd(self, offset, size=4):
        self.world.now += 8
        return self.host.read(offset, size)

    def wr(self, offset, value, size=4):
        self.world.now += 8
        self.host.write(offset, size, value)

    def wait(self, offset, mask, value, size=4, tries=20000):
        for _ in range(tries):
            if self.rd(offset, size) & mask == value:
                return
        raise AssertionError(f"register {offset:#x} never reaches {value:#x} under {mask:#x}")

    def identify(self):
        self.clock(10)
        self.world.now += 2000                           # 100 card clocks
                                                         # 카드 클록 100회
        self.command(0, 0, None)
        for _ in range(1000):
            self.world.now += 800
            ocr = self.command(1, 0x40FF8080, "R3")
            if ocr >> 31:
                break
        else:
            raise AssertionError("the device stays busy")
        self.command(2, 0, "R2")
        self.command(3, 0x10000)
        self.command(7, 0x10000)
        self.clock(1)
        return ocr


class DwStub(Stub):
    def __init__(self, **device):
        super().__init__(DwMshc, **device)
        self.power_up()

    def power_up(self):
        self.wr(0x04, 1)
        self.wr(0x00, 7)
        self.wait(0x00, 7, 0)

    def clock(self, divider):
        for enable in (0, 0, 1):
            self.wr(0x10, enable)
            self.wr(0x08, divider)
            self.wr(0x2C, 0x80200000)
            self.wait(0x2C, 1 << 31, 0)

    def command(self, index, arg, response="R1", data=0):
        self.wr(0x44, 0xFFFFFFFF)
        self.wr(0x28, arg)
        flags = {None: 0x8000, "R1": 0x140, "R3": 0x40, "R2": 0x1C0}[response]
        self.wr(0x2C, 0x80000000 | flags | data | index)
        self.wait(0x44, 4, 4)
        if self.rd(0x44) & 0x100:
            return None
        return self.rd(0x30)

    def read(self, block, index=17):
        self.command(index, block, data=0x200)
        out = b""
        while len(out) < 512:
            if self.rd(0x48) >> 17 & 0x1FFF:
                out += self.rd(0x200).to_bytes(4, "little")
        self.wait(0x44, 8, 8)
        return out

    def write(self, block, data):
        self.command(24, block, data=0x600)
        for at in range(0, 512, 4):
            self.wait(0x48, 8, 0)
            self.wr(0x200, int.from_bytes(data[at:at + 4], "little"))
        self.wait(0x44, 8, 8)
        self.wait(0x48, 1 << 9, 0)


class SdhciStub(Stub):
    def __init__(self, **device):
        super().__init__(Sdhci, **device)
        self.power_up()

    def power_up(self):
        self.wr(0x2F, 1, 1)
        self.wait(0x2F, 1, 0, 1)
        self.wr(0x29, 0x0F, 1)
        self.wr(0x34, 0x01FF00FF)

    def clock(self, divider):
        self.wr(0x2C, 0, 2)
        self.wr(0x2C, divider << 8 | 1, 2)
        self.wait(0x2C, 2, 2, 2)
        self.wr(0x2C, divider << 8 | 5, 2)

    def command(self, index, arg, response="R1", data=False, mode=0x10):
        self.wr(0x30, 0xFFFFFFFF)
        self.wr(0x04, 512, 2)
        self.wr(0x08, arg)
        self.wr(0x0C, mode if data else 0, 2)
        self.wr(0x0E, index << 8 | {None: 0, "R1": 0x1A, "R3": 0x02, "R2": 0x09}[response] | (0x20 if data else 0), 2)
        for _ in range(1000):
            status = self.rd(0x30)
            if status >> 16:
                self.wr(0x2F, 2, 1)
                self.wait(0x2F, 2, 0, 1)
                return None
            if status & 1:
                self.wr(0x30, 1)
                return self.rd(0x10)
        raise AssertionError(f"CMD{index} does not complete")

    def read(self, block, index=17):
        self.command(index, block, data=True)
        self.wait(0x30, 0x20, 0x20)
        out = b"".join(self.rd(0x20).to_bytes(4, "little") for _ in range(128))
        self.wait(0x30, 2, 2)
        return out

    def write(self, block, data):
        self.command(24, block, data=True, mode=0)
        self.wait(0x30, 0x10, 0x10)
        for at in range(0, 512, 4):
            self.wr(0x20, int.from_bytes(data[at:at + 4], "little"))
        self.wait(0x30, 2, 2)


def _through_host(stub_class):
    """Identification, boot areas, read, write, status, through one host model; then a reset in the middle of a write."""
    pattern = bytes(range(256)) * 2
    for sector in (True, False):
        s = stub_class(sector=sector)
        unit = 1 if sector else 512
        s.card.areas["boot2"].write(3 * 512, pattern)
        equal(s.identify(), 0xC0FF8080 if sector else 0x80FF8080, "OCR")
        for arg in (0x02B30700, 0x01B30200):
            s.command(6, arg)
            for _ in range(1000):
                status = s.command(13, 0x10000)
                if status >> 8 & 0x1F == 0x09:           # state tran, ready for data
                                                         # tran 상태로 데이터 전송 준비가 됐다.
                    break
            equal(status & 0x80, 0, "SWITCH_ERROR")
        equal(s.read(3 * unit), pattern, "boot area 2")
        s.write(5 * unit, pattern[::-1])
        equal(s.card.areas["boot2"].read(5 * 512, 512), pattern[::-1], "written block")
        equal(s.read(5 * unit), pattern[::-1], "read back")
        equal(s.command(17, 0x400000 * unit) >> 31, 1, "address out of range")
        equal(s.read(0, 8)[192], 8, "EXT_CSD")
        equal(s.world.notes, [], "violations")
        s.card.leave_writing("user", 0, pattern, 4000)
        s.host.reset()
        s.world.now += 80_000_000                        # ten seconds without a card clock change nothing
                                                         # 카드 클록이 없으면 10초가 지나도 바뀌지 않는다.
        equal(s.card.dat0_low(), True, "DAT0 without a clock")
        s.power_up()                                     # the driver starts again with the same device
                                                         # 드라이버가 같은 장치로 다시 시작한다.
        equal(s.identify(), 0xC0FF8080 if sector else 0x80FF8080, "OCR after the reset")
        equal(s.read(0), pattern, "the block that was being written")
        equal(s.world.notes, [], "violations after the reset")


@test
def dw_mshc_model():
    _through_host(DwStub)


@test
def sdhci_model():
    _through_host(SdhciStub)


def _noted_after(world, action, part):
    world.notes.clear()
    action()
    _noted(world, part)


def _noted(world, part):
    if not any(part in note for note in world.notes):
        raise AssertionError(f"no violation with {part!r}: {world.notes}")


@test
def host_models_see_mistakes():
    s = DwStub()
    s.command(0, 0, None)
    _noted(s.world, "clock is off")
    s = DwStub()
    s.identify()
    s.rd(0x200)
    _noted(s.world, "empty FIFO")
    s.command(17, 0, data=0x200)
    s.wait(0x44, 0x4, 0x4)
    s.command(17, 1, data=0x200)
    _noted(s.world, "FIFO that is not empty")
    s = DwStub()
    s.wr(0x2C, 0x80200000)
    s.wr(0x28, 0)
    _noted(s.world, "while start_cmd is set")
    s = DwStub()
    s.identify()
    s.command(1, 0x40FF8080, "R3")
    _noted(s.world, "CMD1 40FF8080 in state tran")
    s = SdhciStub()
    s.clock(1)
    s.command(0, 0, None)
    s.command(2, 0, "R2")
    _noted(s.world, "during identification")
    s = SdhciStub()
    s.identify()
    s.rd(0x20)
    _noted(s.world, "without a block")
    s = SdhciStub()
    s.clock(10)
    s.wr(0x2C, 5 << 8 | 5, 2)
    _noted(s.world, "divider changed")


@test
def emmc_multi_block():
    """CMD18 and CMD25, with CMD23 and with CMD12: a loader may use them."""
    world = World()
    card = Emmc(world)
    card.clock(400_000)
    world.now += 200_000
    card.command(0, 0)
    world.now += 200_000
    equal(card.command(1, 0x40FF8080)[2], 0xC0FF8080, "OCR")
    for index, arg in ((2, 0), (3, 0x10000), (7, 0x10000)):
        card.command(index, arg)
    card.command(23, 2)
    card.command(25, 8)
    equal([card.write_block(bytes([n]) * 512) for n in (1, 2)], [True, True], "CMD25")
    equal(card.dat0_low(), True, "busy after the write")
    world.now += 100_000
    card.command(18, 8)
    equal([card.read_block()[0] for _ in range(3)], [1, 2, 0], "CMD18")
    equal(card.command(12, 0)[2] >> 9 & 15, 5, "CMD12 in state data")
    equal(card.command(13, 0x10000)[2] >> 9 & 15, 4, "state tran")
    card.areas["user"].lost.add(8)
    card.command(17, 8)
    equal(card.read_block(), None, "a lost block")
    equal(card.command(12, 0)[2] >> 21 & 1, 1, "CARD_ECC_FAILED")
    card.command(24, 8)
    card.write_block(b"\3" * 512)
    world.now += 100_000
    card.command(17, 8)
    equal(card.read_block()[0], 3, "written anew")
    equal(world.notes, [], "violations")


@test
def spi_nor_model():
    world = World()
    flash = Nor(world)
    spi = PlaceholderSpi(world, flash)

    def frame(*out, take=0):
        spi.write(0, 4, 0x10001)
        answer = b""
        for byte in out + (0,) * take:
            spi.write(8, 4, byte)
            while spi.read(0xC, 4) & 3 != 2:
                world.now += 2
            answer += bytes([spi.read(8, 4)])
        spi.write(0, 4, 1)
        return answer[len(out):]
    spi.write(4, 4, 0)
    spi.write(0, 4, 1)

    def ready():
        while frame(5, take=1)[0] & 1:
            pass
    flash.store.write(0x20000, bytes(range(256)) * 4)
    frame(0xB9)
    frame(0x03, 2, 0, 0)
    _noted(world, "deep power-down")
    world.notes.clear()
    for command in (0xAB, 0x66, 0x99):
        frame(command)
    equal(frame(5, take=1)[0] & 1, 1, "busy after the reset")
    ready()
    equal(frame(0x03, 0x02, 0x00, 0xFE, take=600), (bytes(range(256)) * 4)[0xFE:0xFE + 600], "read")
    frame(0x06)
    frame(0x02, 0x03, 0x02, 0x20, 0x11, 0x22)
    ready()
    equal(flash.store.read(0x30220, 3), b"\x11\x22\xFF", "programmed")
    frame(0x06)
    frame(0x20, 0x03, 0x02, 0x20)
    ready()
    equal(flash.store.read(0x30220, 2), b"\xFF\xFF", "erased")
    equal(world.notes, [], "violations")
    flash.program(0x30300, b"\x0F")
    flash.program(0x30308, b"\x0F")
    _noted(world, "programmed twice")
    frame(0x99)
    _noted(world, "99 without 66")
    frame(0x02, 0, 0, 0, 0)
    _noted(world, "without write enable")
    world.notes.clear()
    spi.write(0, 4, 0x10001)
    spi.write(8, 4, 0x05)
    equal(spi.read(0xC, 4) & 7, 5, "busy, room for one byte")
    spi.write(8, 4, 0xFF)
    equal(spi.read(0xC, 4) & 7, 1, "no room for a loader")
    spi.write(8, 4, 0xFF)
    _noted(world, "full FIFO")
    spi.write(0, 4, 1)
    _noted(world, "while a byte is on the wire")
    world.now += 100
    _noted_after(world, lambda: spi.read(8, 4), "was lost")
    spi.write(0, 4, 0)
    _noted_after(world, lambda: spi.read(8, 4), "before a byte was through")


@test
def spi_nor_on_four_lines():
    """The fast read EB and the program 32 as a firmware with the FIFOs uses them."""
    world = World()
    world.stage = "fw"
    flash = Nor(world, 0x1000000, (0xEF, 0x40, 0x18))
    spi = PlaceholderSpi(world, flash, 8_000_000)
    on, quad_out, quad_in, no_rx = 0x10001, 0x6000, 0x2000, 0x8000

    def phase(control, *out):
        while spi.read(0xC, 4) & 1:
            world.now += 1
        spi.write(0, 4, on | control)
        for byte in out:
            spi.write(8, 4, byte)
        while spi.read(0xC, 4) & 1:
            world.now += 1

    def end():
        spi.write(0, 4, 1)
    equal(spi.read(0x14, 4), 0x610, "CAPS: 16 bytes, four lines, RXDIS")
    spi.write(4, 4, 0)
    spi.write(0, 4, 1)
    phase(no_rx, 0x06)
    end()
    phase(no_rx, 0x32, 0xAB, 0xCD, 0x00)
    phase(quad_out, 0x11, 0x22, 0x33)
    end()
    world.now += 1000
    equal(flash.store.read(0xABCD00, 4), b"\x11\x22\x33\xFF", "programmed on four lines, above the first MiB")
    begun = world.now
    phase(no_rx, 0xEB)
    phase(quad_out, 0xAB, 0xCD, 0x00, 0xFF, 0xFF, 0xFF)
    phase(quad_in, *[0xFF] * 4)
    equal(world.now - begun, 16 + 10 * 4, "clocks of one byte on one line and ten on four")
    equal(bytes(spi.read(8, 4) for _ in range(4)), b"\x11\x22\x33\xFF", "read on four lines")
    end()
    phase(0, 0x9F, 0, 0, 0)
    equal([spi.read(8, 4) for _ in range(4)][1:], [0xEF, 0x40, 0x18], "ID")
    end()
    equal(world.notes, [], "violations")
    phase(no_rx, 0xEB, 0xAB)
    _noted(world, "byte 1 on 1 lines")
    end()
    phase(no_rx, 0xEB)
    phase(quad_out, 0, 0, 0, 0xA0)
    _noted(world, "continuous read")
    end()
    flash.status[1] = 0
    phase(no_rx, 0x6B, 0, 0, 0, 0xFF)
    _noted(world, "quad enable")


@test
def uart_and_sender():
    world = World()
    sender = Sender(world)
    uart = PlaceholderUart(world, sender, 8_000_000, 115200)
    uart.write(12, 4, 69)
    uart.write(8, 4, 0x301)

    def put(byte):
        while not uart.read(4, 4) & 4:
            world.now += 8
        uart.write(0, 4, byte)

    def get(count, pause=8):
        out = b""
        for _ in range(count):
            for _ in range(2000):
                if uart.read(4, 4) & 1:
                    break
                world.now += 8
            else:
                break
            out += bytes([uart.read(0, 4)])
            world.now += pause
        return out
    file = bytes(range(256)) * 4
    sender.offer(file)
    world.now += 10_000_000
    equal(uart.read(4, 4) & 1, 0, "nothing unasked")
    received = b""
    for _ in range(2):
        put(0x3F)
        received += get(600)                             # stops after 512: no more comes without a `?`
                                                         # 512에서 멈춘다. `?` 없이는 더 오지 않는다.
    equal((received, sender.asked), (file, 2), "two blocks")
    put(0x4B)
    get(1)
    equal((sender.answers, world.notes), (["K"], []), "K")
    sender.offer(file)
    put(0x3F)
    get(3, pause=3000)
    _noted(world, "was lost")
    put(0x45)
    put(0x1A)
    while not uart.read(4, 4) & 4:
        world.now += 8
    equal(sender.answers, ["K", "E1A"], "E and its code")
    before = len(world.notes)
    uart.write(12, 4, 69)
    equal((uart.sending(), len(world.notes)), (False, before), "set up again after the last byte is allowed")
    put(0x3F)
    equal(uart.sending(), True, "a byte is on the line")
    uart.write(12, 4, 69)
    _noted(world, "cut off")
    put(0x3F)
    uart.write(0, 4, 0x3F)
    equal(uart.read(4, 4) & 6, 0, "one byte on the line, one behind it")
    uart.write(0, 4, 0x3F)
    _noted(world, "has no room")
    uart.write(8, 4, 0)
    uart.write(12, 4, 60)
    uart.write(8, 4, 0x301)
    uart.write(0, 4, 0x3F)
    _noted(world, "divider")


@test
def uart_with_interrupts():
    """The line of the UART under a firmware: 16 bytes in each direction, and a person who types waits for the receiver."""
    world = World()
    world.stage = "fw"
    sender = Sender(world)
    sender.console = True
    uart = PlaceholderUart(world, sender, 8_000_000, 115200, 16)
    sender.type_line("x" * 30)
    world.now += 100_000
    uart._sync()
    equal((uart.received, len(sender.queue)), ([], 31), "the UART is off")
    uart.write(12, 4, 69)
    uart.write(8, 4, 0x303)
    equal((uart.raised(), uart.next_event() > world.now), (False, True), "nothing yet, but soon")
    world.now = uart.next_event()
    uart._sync()
    equal(uart.raised(), True, "a byte is there")
    world.now += 100_000
    uart._sync()
    equal((len(uart.received), len(sender.queue)), (16, 15), "the FIFO is full")
    for _ in range(16):
        uart.read(0, 4)
    equal(uart.raised(), False, "the FIFO is empty")
    uart.write(8, 4, 0x305)
    for byte in b"0123456789abcdefg":
        uart.write(0, 4, byte)
    equal((uart.read(4, 4) & 6, uart.raised()), (0, False), "16 bytes and the one on the line")
    world.now = uart.next_event()
    uart._sync()
    equal((uart.read(4, 4) & 6, uart.raised()), (2, True), "room again")
    world.now += 100_000
    uart._sync()
    equal((bytes(sender.output), world.notes), (b"0123456789abcdefg", []), "everything went out")


@test
def clocks_and_system_block():
    world = World()
    clocks = Clocks(world, {4: 2, 8: 0, 0x10: 0xFFE})
    equal((clocks.read(4, 4), clocks.open([1, 11]), clocks.open([0])), (2, True, False), "after a reset")
    clocks.write(0x10, 4, 0xFFC)
    _noted(world, "a loader writes")
    equal(clocks.open([1]), False, "a gate that was closed")
    world.stage = "fw"
    clocks.write(4, 4, 0)
    _noted(world, "another rate")
    chip = load_chip("kwref_arm_m3")
    bench = Bench(chip, bytes(16384), board=chip.boards["ref_m3"])
    write, system = bench.machine.cores[0]._raw[5], chip.devices["system"]["base"]
    equal([core._raw[2](system) for core in bench.machine.cores], [0, 1], "number of the core")
    write(system + 4, 2)
    equal("system block: write" in bench.faults[-1], True, "a loader has nothing to do there")
    bench.stage = "fw"
    write(system + 4, 2)
    equal([core.lines >> 16 for core in bench.machine.cores], [0, 1 << 31], "the line of core 1")
    write(system + 8, 2)
    equal([core.lines for core in bench.machine.cores], [0, 0], "taken back")
    write(chip.devices["clocks"]["base"] + 0x10, 0xFFC)
    bench.machine.cores[0]._raw[2](chip.devices["uart"]["base"] + 4)
    equal("while its clock is off" in bench.faults[-1], True, "a UART without a clock")


@test
def bench_sees_writes():
    """A loader that writes what it must not is noticed, and a wrong size of rom.bin."""
    bench = Bench(CHIP, bytes(16384), c.NOR)
    bench.place(4, c.Image(E9))
    equal((bench.faults, bench.word_set(4, 0x220, c.TRIED_XOR)), ([], True), "placed by the test")
    value = c.Image(E9).crc ^ c.TRIED_XOR
    base = c.PLACES[c.NOR][4][1]
    bench.stage = "bl1"
    bench.nor.program(base + 0x230, value.to_bytes(4, "little"))
    equal(bench.faults, [], "a tried word of a BL1")
    bench.nor.program(base + 0x200, value.to_bytes(4, "little"))
    equal("not a tried word" in bench.faults[-1], True, "a confirm word of a BL1")
    bench.nor.program(base + 0x230, b"\0\0\0\0")
    equal(any("programmed twice" in fault for fault in bench.faults), True, "one program per unit")
    bench.stage, bench.faults = "rom", []
    bench.emmc.areas["user"].write(0, b"x")
    equal(bench.faults[0].startswith("rom: writes"), True, "a write of the ROM")
    equal("bytes, the ROM of" in Bench(CHIP, bytes(100), c.NOR).faults[0], True, "size of rom.bin")


@test
def chip_files():
    for name in ("kwref_arm", "kwref_arm_s", "kwref_arm_h"):
        chip = load_chip(name)
        equal((chip.name, chip.loader_area, chip.loader_data), (name, 16384, 4096), name)
    equal((CHIP.id, CHIP.rom_version, CHIP.cores, CHIP.code_ram, CHIP.data_ram, CHIP.clock_hz),
          (0x4B01, 1, 2, (0x10000000, 0x20000), (0x20000000, 0x10000), 8_000_000), "contract 9.3")
    equal((load_chip("kwref_arm_s").id, load_chip("kwref_arm_s").rom_version), (0x4B02, 3), "contract 9.2")
    m3 = load_chip("kwref_arm_m3")
    equal((m3.id, m3.rom_version, m3.cpu_kinds, m3.cores, m3.code_ram, m3.data_ram, m3.clock_hz, m3.vtor, m3.test_port),
          (0x4B03, 4, (3,), 2, (0x10000000, 0x20000), (0x20000000, 0x10000), 8_000_000, True, False), "contract 9.2, 9.3")
    equal({name: (board["id"], board["medium"], bool(board["emmc_bytes"])) for name, board in m3.boards.items()},
          {"ref_m3": (0x11, "emmc-boot", True), "ref_m3_n": (0x1A, "nor", False)}, "boards of contract 9.2")


def main():
    chosen, failed, missing = sys.argv[1:], 0, 0
    for function in TESTS:
        if chosen and function.__name__ not in chosen:
            continue
        try:
            function()
            print(f"ok      {function.__name__}")
        except NotRun as reason:
            missing += 1
            print(f"NOT RUN {function.__name__}: {reason}")
        except Exception as error:                       # one broken test must not hide the others
                                                         # 한 테스트가 망가져도 다른 테스트 결과를 가리면 안 된다.
            failed += 1
            print(f"FAILED  {function.__name__}: {type(error).__name__}: {error}")
    print(f"{failed} failed" if failed else f"{missing} not run" if missing else "all passed")
    return 1 if failed else 2 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
