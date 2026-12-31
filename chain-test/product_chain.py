#!/usr/bin/env python3
"""Run direct_m0 or custom_m0 with optional BL1 with the same Cortex-M0 stand-in in PRD1 and KIMG."""
import argparse
import struct
import subprocess
import sys
import tempfile
from dataclasses import replace
from functools import partial
from pathlib import Path

sys.dont_write_bytecode = True
import bench
import contract as c

# Independent wire description for this example product only. No loader or packer imports.
PRODUCT = struct.Struct("<4sHH8I")
FACTORY = c.PLACES[c.NOR][3][1]
PRODUCT_SLOT = c.PLACES[c.NOR][4][1]
UNKNOWN_MAGIC, BAD_PAYLOAD = 0x11, 0x21


def check(condition, message):
    if not condition:
        raise ValueError(message)


def kimg(path, kind, slot):
    image = c.Image(path.read_bytes(), path.name)
    faults = image.file_faults()
    check(not faults, f"{path} {', '.join(faults)}")
    check(image.header.type == kind and len(image.data) <= c.SLOT_SIZE[slot], f"{path} incompatible with slot {slot}")
    return image


def product_offset(data, fw, chip_id=0x4B01):
    magic, product, chip, _, block, size, load, entry, checksum, flags, crc = PRODUCT.unpack_from(data)
    check((magic, product, chip, flags) == (b"PRD1", 0x42, chip_id, 1), "unexpected PRD1 identity or flags")
    check(c.crc32(data[:36]) == crc, "bad PRD1 header CRC")
    offset = c.BLOCK * block
    check(block and offset + c.rnd(size) == len(data) <= c.SLOT_SIZE[4], "bad PRD1 extent")
    check((size, load, entry, checksum) == (len(fw.payload), fw.header.load_addr, fw.header.entry, c.crc32(fw.payload))
          and data[offset:offset + size] == fw.payload, "PRD1 and KIMG must carry the same firmware")
    return offset


def changed(data, at, value):
    """Modify one field while keeping the header CRC valid."""
    out = bytearray(data)
    struct.pack_into("<I", out, at, value)
    struct.pack_into("<I", out, 36, c.crc32(out[:36]))
    return bytes(out)


class ProductBench(bench.Bench):
    """Identify identical firmware by its actual SPI source, independent of the loader's shared block."""

    def __init__(self, rom, bl1, fw, data, offset, *, product_only=False, second=None, chip=None, board=None):
        super().__init__(chip or bench.load_chip("kwref_arm"), rom, c.NOR, board=board)
        self.rom_media = (c.NOR,)
        self.emmc.present = self.fitted = False
        if not product_only:
            if bl1 is not None:
                self.place(1, bl1, confirm=True)
            self.place(3, fw, confirm=True)
            if second is not None:
                self.place(2, second)
        self.place(4, data)
        self.before = self.stored()
        self.bl1_version = bl1.header.version if bl1 is not None else 0
        self.product_start = PRODUCT_SLOT + offset
        # The stand-in supplies the PC, stack and expected RAM bytes for the bench.
        # Only the original PRD1 bytes are written to the simulated product slot.
        self.product = None
        if data.startswith(b"PRD1"):
            self.product = c.Image(fw.data, "PRD1")
            self.product.place, self.product.slot = (c.NOR, 4), 4

    def _images(self):
        images = super()._images()
        if self.product:
            images.append(self.product)
        return images

    def _last_read(self):
        # PRD1 can start well before the KIMG payload offset that Bench normally expects.
        for stage, area, at in reversed(self.nor.reads[self.marks[3]:]):
            if stage == self.stage and at in (self.product_start, FACTORY + c.PAYLOAD_AT):
                return area, at
        return super()._last_read()

    def boot(self, name, *, cmd=0, repeat=False, bl1_status=(0, 0), fw_status=(0, c.STARTED)):
        """Derive the expected jump sequence from the four independent slot outcomes."""
        if cmd:
            self.write_request(cmd)
        run = self.reset() if cmd or repeat else self.power_cycle()
        via = 1 + bl1_status.index(c.STARTED) if c.STARTED in bl1_status else 0
        selected = 3 + fw_status.index(c.STARTED)
        path = ([("bl1", via)] if via else []) + [("fw", selected)]
        actual = [(e.stage, e.slot) for e in run.entries]
        check(run.end == "fw" and not run.resets and actual == path,
              f"{name} expected {path}, got {actual}, end={run.end}, resets={run.resets}, faults={self.faults}")
        expected_request = c.request(0) if cmd or repeat else bytes(8) + b"\xff" * 4
        check(run.first_request == expected_request, f"{name} KRQ1 at first media access {run.first_request!r}")
        info = c.Info(rom=self.chip.id << 16 | self.chip.rom_version, medium=c.NOR, cores=self.chip.cores,
                      flags=int(bool(cmd)), clk_hz=self.chip.clock_hz, reject=bl1_status + (0, 0))
        if via:
            info = replace(info, bl1_slot=via, bl1_how=c.HOW_CONFIRMED, bl1_version=self.bl1_version)
        for e in run.entries:
            if e.stage == "fw":
                info = replace(info, fw_slot=selected, fw_how=c.HOW_CONFIRMED, reject=bl1_status + fw_status)
            check(e.info.valid and e.info.pack() == info.pack(),
                  f"{name} at {e.stage} got {e.info}, expected {c.Info.parse(info.pack())}")
            check(e.request == expected_request, f"{name} at {e.stage} KRQ1 {e.request!r}")

        self.check_reads(name, bl1_status, fw_status)
        self.check_finish(name)
        route = " -> ".join(f"{stage.upper()}[{slot}]" for stage, slot in actual)
        print(f"PASS  {name:31} ROM -> {route}  rejects " + " ".join(f"{n:02x}" for n in info.reject))

    def recovery(self, bl1, fw):
        """The direct_m0 UART must reject BL1 after one header, then load the firmware."""
        self.write_request(c.RECOVERY)
        self.offer(bl1 if bl1 is not None else c.hanging(c.BL1, self.chip, 1))
        self.offer(fw)
        run = self.reset()
        check(run.end == "fw" and not run.resets and [(e.stage, e.slot) for e in run.entries] == [("fw", 0)],
              f"UART recovery ended with {run}, faults={self.faults}")
        check(run.transfers == [(1 + len(fw.data) // c.BLOCK, ["E14", "K"])], f"UART responses {run.transfers}")
        check(not self.nor.frames, "UART recovery accessed NOR")
        entry = run.entries[0]
        expected = c.Info(rom=self.chip.id << 16 | self.chip.rom_version, medium=c.STREAM, cores=self.chip.cores,
                          flags=1, clk_hz=self.chip.clock_hz, fw_how=c.HOW_STREAM)
        check(entry.info.valid and entry.info.pack() == expected.pack() and entry.request == c.request(0),
              f"UART recovery handoff {entry.info}, KRQ1 {entry.request!r}")
        self.check_finish("UART recovery")
        print("PASS  UART recovery                   ROM -> FW[0]  BL1 rejected E14, firmware accepted K")

    def check_finish(self, name):
        check(self.settle(), f"{name} second core did not enter the firmware")
        writes = set(self.nor.PROGRAMS) | {0x06, 0x20}
        check(not any(op in writes for _, op, _ in self.nor.frames), f"{name} NOR write command")
        check(not self.emmc.log and not self.state_writes and self.before == self.stored(), f"{name} media changed or eMMC used")
        check(not self.faults, f"{name} {self.faults}")

    def check_reads(self, name, bl1_status, fw_status):
        recent = self.nor.reads[self.marks[3]:]
        rom_reads = [at for stage, _, at in recent if stage == "rom"]
        if bl1_status == (0, 0):
            # A NOR alias check reads the first block of slot 2 immediately after the slot 4 header.
            # No other access below the factory slot is needed when both BL1 slots are skipped.
            for i, address in enumerate(rom_reads):
                if address < FACTORY:
                    check(i and address == c.PLACES[c.NOR][2][1] and rom_reads[i - 1] == PRODUCT_SLOT,
                          f"{name} unexpected BL1 storage read at {address:#x}")
        for slot, status in enumerate(bl1_status, 1):
            start = c.PLACES[c.NOR][slot][1] + c.PAYLOAD_AT
            check((start in rom_reads) == (status in (c.STARTED, BAD_PAYLOAD)), f"{name} unexpected BL1[{slot}] access")
        loader = "bl1" if c.STARTED in bl1_status else "rom"
        reads = [at for stage, _, at in recent if stage == loader]
        check(PRODUCT_SLOT in reads, f"{name} {loader} never read slot 4")
        if fw_status[1] == c.STARTED:
            check(self.product_start in reads, f"{name} {loader} never read slot 4 payload")
            check(FACTORY + c.PAYLOAD_AT not in reads, f"{name} unexpected factory payload read")
        else:
            check(FACTORY in reads and FACTORY + c.PAYLOAD_AT in reads, f"{name} missing factory fallback")
            # Reading the factory header also probes its mirror in slot 4. Count only earlier reads.
            attempted = self.product_start in reads[:reads.index(FACTORY)]
            check(attempted == (fw_status[1] == BAD_PAYLOAD), f"{name} incorrect product load before fallback")


def run(rom_path, bl1_path, fw_path, product_path, direct_only):
    rom = rom_path.read_bytes()
    bl1 = kimg(bl1_path, c.BL1, 1) if bl1_path is not None else None
    # In direct-only mode even a populated, explicitly requested BL1 must be ignored.
    scan = (0, 0) if direct_only else (c.STARTED if bl1 is not None else UNKNOWN_MAGIC, UNKNOWN_MAGIC)
    second = c.slot_bytes(bl1, confirm=True) if bl1 is not None else None
    new_bench = partial(ProductBench, rom, bl1, second=second if direct_only else None)
    fw = kimg(fw_path, c.FIRMWARE, 3)
    data = product_path.read_bytes()
    offset = product_offset(data, fw)

    # One persistent chip, the same unmodified flash, no request written on the last reset.
    rig = new_bench(fw, data, offset)
    rig.boot("power on")
    rig.boot("KRQ1 slot 1", cmd=1, bl1_status=scan)
    rig.boot("reset after KRQ1", repeat=True)

    new_bench(fw, data, offset, product_only=True).boot("PRD1 only, no BL1 or KIMG")
    if bl1 is None or direct_only:
        label = "absent" if bl1 is None else "ignored"
        new_bench(fw, data, offset).boot(f"KRQ1 slot 2 {label}", cmd=2, bl1_status=scan)
    else:
        # Slot 1 is valid throughout. A request for missing or damaged slot 2 must go straight to PRD1.
        for label, image, status in (
            ("valid", second, c.STARTED),
            ("absent", None, UNKNOWN_MAGIC),
            ("payload CRC", c.flip(second, c.PAYLOAD_AT + len(bl1.payload) - 1), BAD_PAYLOAD),
        ):
            rig = new_bench(fw, data, offset, second=image)
            rig.boot(f"KRQ1 slot 2 {label}", cmd=2, bl1_status=(c.USABLE, status))

    first_outside = (c.SLOT_SIZE[4] - c.rnd(len(fw.payload))) // c.BLOCK + 1
    # Move the same payload to each extreme legal position and renew its header CRC.
    for block in (1, first_outside - 1):
        at = block * c.BLOCK
        edge = changed(data[:PRODUCT.size], 12, block).ljust(at, b"\xff") + data[offset:]
        new_bench(fw, edge, at).boot(f"boundary block {block} + KRQ1", cmd=1, bl1_status=scan)

    for name, damaged, code in (
        ("header CRC", c.flip(data, 8), 0x13),
        ("payload CRC", c.flip(data, offset + len(fw.payload) - 1), BAD_PAYLOAD),
        ("wrong product", changed(data, 4, 0x4B010043), 0x17),
        ("slot overrun", changed(data, 12, first_outside), 0x18),
        ("block overflow", changed(data, 12, 0xFFFFFFFF), 0x18),
        ("unknown magic", c.flip(data, 0), UNKNOWN_MAGIC),
    ):
        for cmd in (0, 1):
            # An unrecognized magic selects the standard pair scan, even without a request.
            expected = scan if cmd or code == UNKNOWN_MAGIC else (0, 0)
            rig = new_bench(fw, damaged, offset)
            rig.boot(name + (" + KRQ1" if cmd else ""), cmd=cmd, bl1_status=expected, fw_status=(c.STARTED, code))

    # A real KIMG in slot 4 must still participate in the standard version comparison.
    older, newer = c.reheader(fw, version=1), c.reheader(fw, version=2)
    rig = new_bench(older, c.slot_bytes(newer, confirm=True), c.PAYLOAD_AT)
    rig.boot("newer standard KIMG", bl1_status=scan, fw_status=(c.USABLE, c.STARTED))
    if direct_only:
        new_bench(fw, data, offset).recovery(bl1, fw)


def build_and_run(args):
    """Use the same local stand-in builder and the user-supplied packer as separate commands."""
    builder = Path(__file__).resolve().parent / "standin" / "make_fw.py"
    with tempfile.TemporaryDirectory(prefix="product-chain-") as directory:
        fw, raw, product = (Path(directory) / name for name in ("fw.img", "fw.bin", "product.img"))
        subprocess.run([sys.executable, "-B", builder, "--chip", "kwref_arm", "--version", "7",
                        "--size", "5001", "-o", fw], check=True)
        raw.write_bytes(c.Image(fw.read_bytes()).payload)
        subprocess.run([sys.executable, "-B", args.pack.resolve(), raw, product, "--version", "7",
                        "--block", "2"], check=True)
        run(args.rom, args.bl1, fw, product, args.direct_only)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path, help="direct_m0 or custom_m0 ROM binary")
    parser.add_argument("--direct-only", action="store_true", help="expect direct_m0 to ignore BL1 even when requested")
    parser.add_argument("--bl1", type=Path, help="optional custom_m0 BL1 KIMG (omit to leave both BL1 slots empty)")
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--pack", type=Path, help="build the stand-in and execute this product pack.py")
    source.add_argument("--fw", type=Path, help="already built stand-in KIMG, requires --product")
    parser.add_argument("--product", type=Path, help="already packed PRD1 with the same payload as --fw")
    args = parser.parse_args()
    if bool(args.fw) != bool(args.product):
        parser.error("supply --pack alone or both --fw and --product")
    try:
        if args.pack:
            build_and_run(args)
        else:
            run(args.rom, args.bl1, args.fw, args.product, args.direct_only)
    except (OSError, ValueError, struct.error, subprocess.CalledProcessError) as exc:
        sys.exit(f"FAIL  {exc}")


if __name__ == "__main__":
    main()
