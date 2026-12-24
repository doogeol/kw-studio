#!/usr/bin/env python3
"""Does the chain test notice a mistake? This program makes copies of rom.bin and bl1.img with ONE wrong number, or with the clean-up of
the medium taken out, and runs scenarios until one fails. A wrong copy that passes everything is a hole in the chain test.

    python3 wrong_copies.py --rom rom.bin --bl1 bl1.img --fw firmware.img [--chip kwref_arm]

One line per copy with the scenario that found it. Exit status 0 = every copy was made and found. The binaries are changed in memory
only. A number is found by its value, not by its address, so a new build of a project needs no change here as long as the compiler
keeps the number as a constant; a copy that cannot be made any more is reported as an error.
"""
import argparse
import struct
import sys
from dataclasses import replace

sys.dont_write_bytecode = True
import bench                                             # noqa: E402  (no __pycache__ in this folder)
import contract as c                                     # noqa: E402
from run import read_image, run_scenarios                # noqa: E402
from scenarios import Test                               # noqa: E402

FIRST = ("good", "direct", "trial-bl1path", "trial-request", "fw-trial-hang", "last-resort", "no-firmware", "power-cycle", "warm-busy")
NOP = b"\x00\xBF"


class CannotMake(Exception):
    pass


def words(old, new, size=1):
    """Every aligned word `old` becomes `new`; with a size every address inside the block old..old+size moves by the same distance."""
    def change(code):
        code, found = bytearray(code), 0
        for at in range(0, len(code) - 3, 4):
            value = struct.unpack_from("<I", code, at)[0]
            if old <= value < old + size:
                struct.pack_into("<I", code, at, value - old + new)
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
    """(name, which binary, medium, the change)"""
    host, uart = chip.devices["emmc"]["base"], chip.devices["uart"]["base"]
    top = chip.code_ram[0] + chip.code_ram[1]
    boot, nor = c.EMMC_BOOT, c.NOR
    yield "ROM: another chip id in its check", "rom", boot, words(chip.id, chip.id ^ 3)
    yield "ROM: another ROM version in the information block", "rom", boot, words(chip.id << 16 | chip.rom_version, chip.id << 16 | 9)
    yield "ROM: r1 at the jump", "rom", boot, words(c.BOOT_WORD, c.BOOT_WORD ^ 1)
    yield "ROM: eMMC host 4 KiB further", "rom", boot, words(host, host + 0x1000, 0x1000)
    yield "ROM: UART 4 KiB further", "rom", boot, words(uart, uart + 0x1000, 0x1000)
    yield "ROM: code RAM ends at the loader area", "rom", boot, words(top, top - chip.loader_area)
    yield "ROM: other confirm constant", "rom", boot, words(c.CONFIRM_XOR, c.CONFIRM_XOR ^ 1)
    yield "ROM: wrong place of slot 3 (NOR)", "rom", nor, place(3, 0x30000)
    yield "ROM: wrong place of slot 1 (NOR)", "rom", nor, place(1, 0x8000)
    if chip.cores > 1:
        yield "ROM: gate word GO", "rom", boot, words(c.GATE_GO, c.GATE_GO ^ 0x20)
    yield "ROM: magic of the request", "rom", boot, words(c.REQUEST_MAGIC, c.REQUEST_MAGIC + (1 << 24))
    yield "ROM: loader data area 1 KiB lower", "rom", boot, words(sum(chip.data_ram) - 4096, sum(chip.data_ram) - 5120)
    yield "ROM: no CMD0 before the jump", "rom", boot, without_last_cmd0("rom", test)
    # A BL1 takes the chip id from the information block, so its own copy of that number shows only in the header of its image.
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
    parser.add_argument("--chip", default="kwref_arm")
    args = parser.parse_args()
    chip = bench.load_chip(args.chip)
    with open(args.rom, "rb") as file:
        rom = file.read()
    bl1, fw, holes = read_image(args.bl1), read_image(args.fw), 0

    def quiet(*_):
        pass
    for medium in (c.EMMC_BOOT, c.NOR):
        for name, (verdict, text) in run_scenarios(Test(chip, medium, rom, bl1, fw), FIRST, quiet).items():
            if verdict != "ok":
                print(f"the unchanged binaries do not pass {name}: {text}")
                return 1
    try:
        for name, which, medium, change in copies(chip, Test(chip, c.EMMC_BOOT, rom, bl1, fw)):
            wrong_rom, wrong_bl1 = rom, bl1
            if which == "rom":
                wrong_rom = change(rom)
            elif which == "ids":
                wrong_bl1 = c.reheader(bl1, ids=change)
            elif which == "load":
                wrong_bl1 = c.reheader(bl1, load_addr=bl1.header.load_addr + change, entry=bl1.header.entry + change)
            else:
                payload = change(bl1.payload)
                header = replace(bl1.header, payload_crc=c.crc32(payload), hdr_crc=None)
                wrong_bl1 = c.Image(header.pack() + bl1.data[128:c.PAYLOAD_AT] + payload.ljust(c.rnd(len(payload)), b"\0"), "bl1")
            test, found = Test(chip, medium, wrong_rom, wrong_bl1, fw), None
            for scenario in FIRST:
                verdict, text = run_scenarios(test, [scenario], quiet)[scenario]
                if verdict == "FAILED":
                    found = scenario, text
                    break
            holes += not found
            print(f"{'found' if found else 'MISSED':8}{name:52}" + (f"{found[0]}: {found[1][:150]}" if found else ""), flush=True)
    except CannotMake as error:
        print(f"ERROR   a wrong copy cannot be made: {error}")
        return 1
    print(f"{holes} missed" if holes else "every wrong copy was found")
    return 1 if holes else 0


if __name__ == "__main__":
    sys.exit(main())
