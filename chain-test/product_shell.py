#!/usr/bin/env python3
"""Run finished PRD1 and KIMG boot_shell binaries on the simulated dual Cortex-M3 ref_m3_n."""
import argparse
import struct
import sys
from pathlib import Path

sys.dont_write_bytecode = True
import bench
import contract as c
from product_chain import BAD_PAYLOAD, UNKNOWN_MAGIC, ProductBench, check, kimg, product_offset


def console(rig, command=None):
    """Wait for the complete startup report or a fresh response to one simulated UART command."""
    out = rig.sender.output
    start = len(out) if command else 0
    if command:
        rig.sender.type_line(command)
        rig._line_of_uart()

    def finished():
        rig._line_of_uart()
        # The sample emits a prompt in both its startup thread and the shell banner.
        if not command and (b"devices " not in out or out.count(b"kw> ") < 2):
            return False
        # If a write request is accepted, stop at the first upload prompt. Never send any file bytes.
        return len(out) > start and out.endswith((b"kw> ", b">512\r\n"))

    result = rig._until(finished)
    reply = out[start:].decode("ascii", "replace").strip()
    check(not reply.endswith(">512"), f"{command} accepted an upload. Expected KW_EPERM. No data sent.")
    check(result is True and reply.endswith("kw>"), f"{command or 'startup'} did not return to the shell: {reply} {rig.faults}")
    return reply.splitlines()


def check_shell(rig, via, factory, fw_size, read_only):
    start = "\n".join(console(rig))
    # kw_cores_online() returns a bit mask. 3 means that cores 0 and 1 are online.
    check("kw-rtos boot_shell" in start and "devices 0, update 0, result 0, trial 0, cores 3" in start, start)
    boot = console(rig, "boot")
    slot = 3 if factory else 4
    path = f"BL1 v{rig.bl1_version}" if via else "direct"
    for expected in (f"path   {path}", "medium SPI NOR", f"rom    chip 0x{rig.chip.id:04x} v{rig.chip.rom_version}, 2 cores",
                     f"slot {slot} started (0x01), confirmed"):
        check(expected in boot, f"missing {expected!r} in boot response {boot}")
    if factory:
        check("slot 4 payload CRC (0x21)" in boot, f"expected a rejected PRD1 payload: {boot}")

    status = console(rig, "update status")
    rows = {int(line[0]): line for line in status if line.startswith(("3 fw ", "4 fw "))}
    check(set(rows) == {3, 4} and [n for n in sorted(rows) if rows[n].endswith(" running")] == [slot],
          f"unexpected running slot in update status: {status}")
    print(f"      boot: {path}, slot {slot} confirmed. KIMG updater: {rows[4]}")
    if read_only:
        for command in (f"update put fw {fw_size}", f"update put fw {fw_size} down force", "update revoke 4"):
            reply = console(rig, command)
            check(any(line.startswith("error: ") and line.endswith("(-5)") for line in reply),
                  f"{command} expected KW_EPERM (-5), got {reply}")
    rig.check_finish("after UART commands")
    print("PASS  boot_shell  both cores online, no storage writes" + (", 3 write requests denied" if read_only else ""))


def run(args):
    chip = bench.load_chip("kwref_arm_m3")
    board = chip.boards["ref_m3_n"]
    rom = args.rom.read_bytes()
    check(len(rom) == chip.rom[1], f"expected a {chip.rom[1]}-byte ROM")
    bl1 = kimg(args.bl1, c.BL1, 1) if args.bl1 else None
    fw = kimg(args.fw, c.FIRMWARE, 3)
    for image in (fw, bl1):
        if image is not None:
            matches = any(dev == chip.id and target in (0, board["id"]) for dev, target in image.header.ids)
            check(image.header.cpu in chip.cpu_kinds and matches, "expected KIMG for kwref_arm_m3 and ref_m3_n")
    data = args.product.read_bytes()
    offset = product_offset(data, fw, chip_id=chip.id)
    print("Slot 3 holds factory KIMG. Slot 4 holds PRD1, which the standard KIMG updater reports as invalid even when running.")
    # Damage a copy in memory only. Running the factory firmware tests protection of the inactive PRD1 slot.
    damaged = c.flip(data, offset + len(fw.payload) - 1)
    for factory, contents in ((False, data), (True, damaged)):
        for via in ([False, True] if bl1 else [False]):
            rig = ProductBench(rom, bl1, fw, contents, offset, chip=chip, board=board)
            rig.boot("PRD1 CRC fallback" if factory else "PRD1", cmd=int(via),
                     bl1_status=(c.STARTED, UNKNOWN_MAGIC) if via else (0, 0),
                     fw_status=(c.STARTED, BAD_PAYLOAD) if factory else (0, c.STARTED))
            check_shell(rig, via, factory, len(fw.data), args.check_read_only)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True, help="product Cortex-M3 rom.bin")
    parser.add_argument("--bl1", type=Path, help="also request the supplied product BL1 KIMG via KRQ1")
    parser.add_argument("--fw", type=Path, required=True, help="ref_m3_n boot_shell.img (factory KIMG)")
    parser.add_argument("--product", type=Path, required=True, help="PRD1 containing the identical boot_shell payload")
    parser.add_argument("--check-read-only", action="store_true",
                        help="require simulated put and revoke requests to fail, even when the factory image is running")
    args = parser.parse_args()
    try:
        run(args)
    except (OSError, ValueError, struct.error) as exc:
        sys.exit(f"FAIL  {exc}")


if __name__ == "__main__":
    main()
