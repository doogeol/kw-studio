#!/usr/bin/env python3
"""Does the chain test notice a mistake? This program makes copies of rom.bin and bl1.img with ONE wrong number, or with the clean-up of
the medium taken out, and runs scenarios until one fails. A wrong copy that passes everything is a hole in the chain test.

    python3 wrong_copies.py --rom rom.bin --bl1 bl1.img --fw firmware.img [--chip kwref_arm]
    python3 wrong_copies.py --rom rom.bin --bl1 bl1.img --fw firmware.img --board ref_m3
            --bl1-nor bl1.img --fw-nor firmware.img --board-nor ref_m3_n [--trials-nor 2]
                                                    for a chip whose slots in SPI NOR are on another board; its BL1 starts trials twice

One line per copy with the scenario that found it. Exit status 0 = every copy was made and found. The binaries are changed in memory
only. A number is found by its value, not by its address, so a new build of a project needs no change here as long as the compiler
keeps the number as a constant; a copy that cannot be made any more is reported as an error.
"""
import argparse
import struct
import sys
from dataclasses import replace
from functools import partial

sys.dont_write_bytecode = True
import bench                                             # noqa: E402  (no __pycache__ in this folder)
from bench import Bench                                  # noqa: E402
import contract as c                                     # noqa: E402
from run import read_image, run_scenarios                # noqa: E402
from scenarios import Test                               # noqa: E402

FIRST = ("good", "direct", "trial-bl1path", "trial-request", "fw-trial-hang", "last-resort", "no-firmware", "power-cycle", "warm-busy")
NOP = b"\x00\xBF"


class CannotMake(Exception):
    pass


def run_traced(test, seen):
    """A good start through BL1. seen(bench, pc) is called behind every instruction of core 0, with the address of the instruction."""
    b, last = test.bench(), [None]
    b.place(1, test.bl1, confirm=True)
    b.place(3, test.fw, confirm=True)

    def trace(core, pc, text):
        if not core:
            if last[0] is not None:
                seen(b, last[0])
            last[0] = pc
    b.machine.trace = trace
    b.power_cycle()


def by_effect(test, name, over, right):
    """A wrong number that is found by what it does. A compiler for a Cortex-M3 makes numbers out of others, so they cannot always be
    looked for. The ROM is run with single bits changed in the immediate operands of the instructions that were executed last before
    over(bench) was true, until right(before, after) is: the information blocks of a power-on and of a reset with a request."""
    path, done = [], []

    def seen(b, pc):
        if b.stage == "rom" and not done:
            path.append(pc)
            if over(b):
                done.append(b)
    run_traced(test, seen)

    def blocks(code):
        b, found = Bench(test.chip, code, test.medium, board=test.board), []
        b.limit = 4_000_000                              # a changed ROM may hang: no reason to wait
                                                         # 변경된 ROM이 멈출 수 있어 기다릴 이유가 없다.
        b.place(1, test.bl1, confirm=True)
        for cmd in (None, c.try_slot(1, 0)):
            if cmd is not None:
                b.write_request(cmd)
            entries = (b.reset() if cmd is not None else b.power_cycle()).entries
            if not entries:
                return None
            found.append({key: value for key, value in vars(entries[0].info).items() if key != "crc"})
        return found

    def change(code):
        before = blocks(code)
        for pc in list(dict.fromkeys(reversed(path)))[:30]:
            low = pc + 2 if struct.unpack_from("<H", code, pc)[0] >> 11 >= 0x1D else pc           # where imm8 is
                # imm8의 위치
            for bit in range(8):
                copy = bytearray(code)
                copy[low] ^= 1 << bit
                after = blocks(bytes(copy))
                if after and right(before, after):
                    return bytes(copy)
        raise CannotMake(f"no immediate operand decides {name}")
    return change


def info_field(test, name, value):
    """Another value in one field of the information block, a higher one, and nothing else in the block."""
    at, size = {"rom": (8, 4), "cores": (14, 1), "clk_hz": (28, 4)}[name]

    def over(b):
        return b.machine.read_bytes(test.chip.data_ram[0] + at, size) == value.to_bytes(size, "little")

    def right(before, after):
        return all({key for key in old if old[key] != new[key]} == {name} and new[name] > old[name] for old, new in zip(before, after))
    return by_effect(test, name, over, right)


def request_magic(test):
    """The ROM does not know a valid request any more, and is right in everything else."""
    def over(b):
        return b.block()[c.REQUEST_AT:c.REQUEST_AT + 4] == bytes(4)

    def right(before, after):
        return before[0] == after[0] and before[1]["flags"] & 1 and not after[1]["flags"] & 1
    return by_effect(test, "the magic of the request", over, right)


def without_vtor_back(test):
    """The store with which a BL1 gives VTOR back to the ROM [7], replaced by a NOP."""
    state = {}

    def seen(b, pc):
        vtor = b.machine.cores[0]._scs_read(bench.VTOR, 4)
        if b.stage == "bl1" and state.get("vtor") and vtor == test.chip.rom[0]:
            state["site"] = pc
        state["vtor"] = vtor
    run_traced(test, seen)
    if "site" not in state:
        raise CannotMake("no store that puts VTOR back")

    def change(code):
        at = state["site"] - test.bl1.header.load_addr
        size = 4 if struct.unpack_from("<H", code, at)[0] >> 11 >= 0x1D else 2
        return code[:at] + NOP * (size // 2) + code[at + size:]
    return change


def immediate(old, new):
    """The operand `old` of the 32-bit instructions with a modified immediate constant becomes `new`; both are eight bits wide at most."""
    def encoded(value):
        low, high = value & 0xFF, value >> 8 & 0xFF
        for number, pattern in enumerate((low, low * 0x10001, high * 0x1000100, low * 0x1010101)):
            if value == pattern:
                return number << 8 | (high if number == 2 else low)
        for shift in range(8, 32):
            if value >> 32 - shift << 32 - shift == value and value >> 32 - shift & ~0xFF == 0 and value >> 32 - shift & 0x80:
                return shift << 7 | value >> 32 - shift & 0x7F
        raise CannotMake(f"{value:X} is no such constant")

    def change(code):
        code, found, (was, now) = bytearray(code), 0, map(encoded, (old, new))
        for at in range(0, len(code) - 3, 2):
            first, second = struct.unpack_from("<HH", code, at)
            if first & 0xFA00 == 0xF000 and not second >> 15 and \
                    (first >> 10 & 1) << 11 | (second >> 12 & 7) << 8 | second & 0xFF == was:
                struct.pack_into("<HH", code, at, first & ~0x400 | (now >> 11) << 10, second & ~0x70FF | (now >> 8 & 7) << 12 | now & 0xFF)
                found += 1
        if not found:
            raise CannotMake(f"no instruction has the operand {old:08X}")
        return bytes(code)
    return change


def either(*changes):
    """The first of these that can be made."""
    def change(code):
        for attempt in changes[:-1]:
            try:
                return attempt(code)
            except CannotMake:
                pass
        return changes[-1](code)
    return change


def halves(code):
    """Every MOVW and MOVT of Thumb-2: (offset, is MOVT, register, value). Data that looks like one is found, too: a copy has a wrong
    number then in one more place."""
    for at in range(0, len(code) - 3, 2):
        first, second = struct.unpack_from("<HH", code, at)
        if first & 0xFB70 == 0xF240 and not second >> 15:
            value = (first & 0xF) << 12 | (first >> 10 & 1) << 11 | (second >> 12 & 7) << 8 | second & 0xFF
            yield at, bool(first & 0x80), second >> 8 & 0xF, value


def with_half(code, at, value):
    first, second = struct.unpack_from("<HH", code, at)
    struct.pack_into("<HH", code, at, first & ~0x40F | value >> 12 | (value >> 11 & 1) << 10,
                     second & ~0x70FF | (value >> 8 & 7) << 12 | value & 0xFF)


def constant(old, new, size=1, thumb2=False):
    """Every aligned word `old` becomes `new`; with a size every address inside the block old..old+size moves by the same distance.
    On a Cortex-M3 a constant may also stand in the instructions: a MOVW, with a MOVT for the same register close behind it."""
    def change(code):
        code, found = bytearray(code), 0
        for at in range(0, len(code) - 3, 4):
            value = struct.unpack_from("<I", code, at)[0]
            if old <= value < old + size:
                struct.pack_into("<I", code, at, value - old + new)
                found += 1
        parts = list(halves(code)) if thumb2 else []
        for i, (at, top, register, low) in enumerate(parts):
            if top:
                continue
            high = next((part for part in parts[i + 1:i + 4] if part[1:3] == (True, register) and part[0] - at <= 16), None)
            value = low | (high[3] << 16 if high else 0)
            if old <= value < old + size:
                with_half(code, at, value - old + new & 0xFFFF)
                if high:
                    with_half(code, high[0], value - old + new >> 16)
                found += 1
        if not found:
            raise CannotMake(f"the word {old:08X} does not occur")
        return bytes(code)
    return change


def place(slot, offset):
    """The place of a slot on the SPI NOR, in a table of four 16-bit block numbers."""
    def change(code):
        table = [c.PLACES[c.NOR][s][1] // 512 for s in (1, 2, 3, 4)]
        old = struct.pack("<4H", *table)
        if code.count(old) != 1:
            raise CannotMake("the table of places was not found")
        table[slot - 1] = offset // 512
        return code.replace(old, struct.pack("<4H", *table))
    return change


def without_last_cmd0(stage, test):
    """The call that puts the eMMC to rest before the jump, replaced by two NOPs. It is found by watching a good run: the outermost
    BL of `stage` in which nothing but CMD0 is sent and after which no command follows."""
    b = test.bench()
    b.place(1, test.bl1, confirm=True)
    b.place(3, test.fw, confirm=True)
    calls, log = [], []                                  # open calls: (site, return address, commands before it)
                                                         # 끝나지 않은 호출은 (호출 위치, 복귀 주소, 앞선 명령들)로 나타낸다.
    original = b.emmc.command

    def command(index, arg):
        log.append((b.stage, index, list(calls)))
        return original(index, arg)

    def trace(core, pc, text):
        if core:
            return
        while calls and pc == calls[-1][1]:
            calls.pop()
        half = int.from_bytes(b.machine.read_bytes(pc, 4), "little")
        if half & 0xF800 == 0xF000 and half >> 16 & 0xD000 == 0xD000:                        # BL
            # BL 명령
            calls.append((pc, pc + 4, len(log)))
    b.emmc.command, b.machine.trace = command, trace
    b.power_cycle()
    last = max(i for i, entry in enumerate(log) if entry[0] == stage)
    if log[last][1] != 0:
        raise CannotMake("the last command is not CMD0")
    sites = [site for site, _, before in log[last][2] if before == last]
    if not sites:
        raise CannotMake("no call that only sends CMD0")
    base = 0 if stage == "rom" else test.bl1.header.load_addr

    def change(code):
        at = sites[0] - base
        return code[:at] + NOP * 2 + code[at + 4:]
    return change


def copies(chip, test):
    """(name, which binary, medium, the change). "stops": the ROM, and kw-rtos itself has to stop at what it reads."""
    words = partial(constant, thumb2=chip.vtor)
    host, uart = chip.devices["emmc"]["base"], chip.devices["uart"]["base"]
    top = chip.code_ram[0] + chip.code_ram[1]
    boot, nor = c.EMMC_BOOT, c.NOR
    yield "ROM: another chip id in its check", "rom", boot, words(chip.id, chip.id ^ 3)
    if chip.vtor:
        yield "ROM: another chip id or ROM version in the block", "rom", boot, info_field(test, "rom", chip.id << 16 | chip.rom_version)
    else:
        yield "ROM: another ROM version in the information block", "rom", boot, words(chip.id << 16 | chip.rom_version, chip.id << 16 | 9)
    yield "ROM: r1 at the jump", "rom", boot, words(c.BOOT_WORD, c.BOOT_WORD ^ 1)
    yield "ROM: eMMC host 4 KiB further", "rom", boot, words(host, host + 0x1000, 0x1000)
    yield "ROM: UART 4 KiB further", "rom", boot, words(uart, uart + 0x1000, 0x1000)
    yield "ROM: code RAM ends at the loader area", "rom", boot, either(
        words(top, top - chip.loader_area), immediate(chip.code_ram[1], chip.code_ram[1] - chip.loader_area))
    # 4B4F4B4F may come as two operands of EOR, each a pattern of one byte: 4B004B00 and 004F004F, or 4B4B4B4B and 00040004
    # 4B4F4B4F는 각각 한 바이트 패턴인 EOR 피연산자 두 개로 나타날 수 있다. 4B004B00과 004F004F 또는 4B4B4B4B와 00040004다.
    low = c.CONFIRM_XOR & 0x00FF00FF, c.CONFIRM_XOR ^ (c.CONFIRM_XOR >> 24) * 0x01010101
    yield "ROM: other confirm constant", "rom", boot, either(words(c.CONFIRM_XOR, c.CONFIRM_XOR ^ 1),
                                                             *(immediate(part, part ^ 0x00010001) for part in low))
    yield "ROM: wrong place of slot 3 (NOR)", "rom", nor, place(3, 0x30000)
    yield "ROM: wrong place of slot 1 (NOR)", "rom", nor, place(1, 0x8000)
    if chip.cores > 1:
        yield "ROM: gate word GO", "rom", boot, words(c.GATE_GO, c.GATE_GO ^ 0x20)
    yield "ROM: magic of the request", "rom", boot, either(words(c.REQUEST_MAGIC, c.REQUEST_MAGIC + (1 << 24)), request_magic(test))
    yield "ROM: loader data area 1 KiB lower", "rom", boot, words(sum(chip.data_ram) - 4096, sum(chip.data_ram) - 5120)
    yield "ROM: no CMD0 before the jump", "rom", boot, without_last_cmd0("rom", test)
    if not chip.test_port:                               # a firmware that looks at them: kw-rtos stops with a wrong one
                                                         # 이 값을 확인하는 펌웨어다. 값이 틀리면 kw-rtos는 멈춘다.
        yield "ROM: another reset clock in the information block", "stops", boot, info_field(test, "clk_hz", chip.clock_hz)
        yield "ROM: more cores in the information block", "stops", boot, info_field(test, "cores", chip.cores)
    if chip.vtor:
        yield "BL1: VTOR is not put back", "bl1", boot, without_vtor_back(test)
    # A BL1 takes the chip id from the information block, so its own copy of that number shows only in the header of its image.
    # BL1은 정보 블록에서 칩 ID를 가져오므로 자체적으로 보관한 번호는 이미지 헤더에만 나타난다.
    yield "BL1: packed for another chip", "ids", boot, ((chip.id ^ 3, 0),)
    yield "BL1: header with a load address 4 KiB too low", "load", boot, -0x1000
    yield "BL1: eMMC host 4 KiB further", "bl1", boot, words(host, host + 0x1000, 0x1000)
    yield "BL1: other tried constant", "bl1", boot, words(c.TRIED_XOR, c.TRIED_XOR ^ 1)
    yield "BL1: other trial constant", "bl1", boot, words(c.TRIAL_XOR, c.TRIAL_XOR ^ 1)
    yield "BL1: magic of the request", "bl1", boot, words(c.REQUEST_MAGIC, c.REQUEST_MAGIC + (1 << 24))
    yield "BL1: wrong place of slot 4 (NOR)", "bl1", nor, place(4, 0xA0000)
    yield "BL1: no CMD0 before the jump", "bl1", boot, without_last_cmd0("bl1", test)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("--rom", "--bl1", "--fw"):
        parser.add_argument(name, required=True)
    parser.add_argument("--chip", help="default: the chip of --board, else kwref_arm")
    for name in ("--board", "--bl1-nor", "--fw-nor", "--board-nor"):
        parser.add_argument(name)
    parser.add_argument("--skip-unchanged", action="store_true", help="do not run the binaries as they are first")
    parser.add_argument("--trials-nor", type=int, choices=(1, 2, 3, 4), default=1)
    args = parser.parse_args()
    if len({bool(args.board), bool(args.bl1_nor), bool(args.fw_nor), bool(args.board_nor)}) > 1:
        parser.error("--board, --board-nor, --bl1-nor and --fw-nor go together")
    chip = bench.load_chip(args.chip) if args.chip else bench.chip_of_board(args.board) if args.board else bench.load_chip("kwref_arm")
    if chip is None or bool(chip.boards) != bool(args.board) or args.board and not {args.board, args.board_nor} <= set(chip.boards):
        parser.error("--board, --board-nor: boards of a chip file; there are: " + ", ".join(bench.boards()))
    with open(args.rom, "rb") as file:
        rom = file.read()
    holes, built = 0, {c.EMMC_BOOT: (read_image(args.bl1), read_image(args.fw), args.board)}
    built[c.NOR] = (read_image(args.bl1_nor), read_image(args.fw_nor), args.board_nor) if args.board else built[c.EMMC_BOOT]

    def test_of(medium, rom, bl1):
        return Test(chip, medium, rom, bl1, built[medium][1], board=built[medium][2],
                    trials=args.trials_nor if medium == c.NOR else 1)

    def quiet(*_):
        pass
    for medium in (c.EMMC_BOOT, c.NOR) if not args.skip_unchanged else ():
        for name, (verdict, text) in run_scenarios(test_of(medium, rom, built[medium][0]), FIRST, quiet).items():
            if verdict != "ok":
                print(f"the unchanged binaries do not pass {name}: {text}")
                return 1
    try:
        for name, which, medium, change in copies(chip, test_of(c.EMMC_BOOT, rom, built[c.EMMC_BOOT][0])):
            bl1 = built[medium][0]
            wrong_rom, wrong_bl1 = rom, bl1
            if which in ("rom", "stops"):
                wrong_rom = change(rom)
            elif which == "ids":
                wrong_bl1 = c.reheader(bl1, ids=change)
            elif which == "load":
                wrong_bl1 = c.reheader(bl1, load_addr=bl1.header.load_addr + change, entry=bl1.header.entry + change)
            else:
                payload = change(bl1.payload)
                header = replace(bl1.header, payload_crc=c.crc32(payload), hdr_crc=None)
                wrong_bl1 = c.Image(header.pack() + bl1.data[128:c.PAYLOAD_AT] + payload.ljust(c.rnd(len(payload)), b"\0"), "bl1")
            test, found = test_of(medium, wrong_rom, wrong_bl1), None
            for scenario in FIRST:
                verdict, text = run_scenarios(test, [scenario], quiet)[scenario]
                if verdict == "FAILED":
                    found = scenario, text
                    break
            if which == "stops" and found:               # not only the bench has to notice this one
                                                         # 이 경우는 테스트 벤치 외에서도 알아채야 한다.
                b = test.bench()
                b.place(3, built[medium][1], confirm=True)
                b.power_cycle()
                found = (found[0], "kw-rtos stops; " + found[1]) if not b.settle() else None
            holes += not found
            print(f"{'found' if found else 'MISSED':8}{name:52}" + (f"{found[0]}: {found[1][:150]}" if found else ""), flush=True)
    except CannotMake as error:
        print(f"ERROR   a wrong copy cannot be made: {error}")
        return 1
    unchanged = "; the unchanged binaries were not run" if args.skip_unchanged else ""
    print((f"{holes} missed" if holes else "every wrong copy was found") + unchanged)
    return 1 if holes else 0


if __name__ == "__main__":
    sys.exit(main())
