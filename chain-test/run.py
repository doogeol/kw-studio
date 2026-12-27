#!/usr/bin/env python3
"""Chain test: the finished ROM code, BL1 and firmware, one after the other, as machine code against models of the storage.

    python3 run.py --rom rom.bin --bl1 bl1.img --fw firmware.img [--fw2 newer.img] [--bl1b other.img ...] [--bl1-stream rec.img]
            [--chip kwref_arm [--medium emmc-boot|emmc-user|nor] | --board ref_m3] [--scenario NAME ...] [-v]

One line per scenario. Exit status 0: every chosen scenario passed; 1: one failed; 2: none failed, but one could not run because an
image file was not given. README.md explains the scenarios and the virtual chips.
"""
import argparse
import os
import sys
import time

sys.dont_write_bytecode = True
import bench                                             # noqa: E402  (no __pycache__ in this folder)
import contract as c                                     # noqa: E402
from scenarios import SCENARIOS, Failed, NotRun, Test, names_for           # noqa: E402

MEDIA = {"emmc-boot": c.EMMC_BOOT, "emmc-user": c.EMMC_USER, "nor": c.NOR}
STANDIN = b"chain-test stand-in, not kw-rtos"


def read_image(path):
    with open(path, "rb") as file:
        return c.Image(file.read(), os.path.basename(path))


def run_scenarios(test, names, out=print):
    """Runs the scenarios with the images of `test`. Returns {name: (verdict, text)}."""
    results = {}
    for name in names:
        function, test.benches, begun = SCENARIOS[name], [], time.process_time()
        try:
            text = function(test)
            test.finish()
            verdict = "ok"
        except NotRun as reason:
            verdict, text = "NOT RUN", str(reason)
        except Failed as reason:
            faults = [f for b in test.benches for f in b.faults if f not in str(reason)]
            verdict, text = "FAILED", "; ".join([str(reason)] + faults[:4])
        results[name] = verdict, text
        label = f"{name} ({function.story})" if function.story else name
        out(f"{verdict:8}{label:26}{text}  [{time.process_time() - begun:.1f} s]")
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--rom", required=True, help="rom.bin")
    parser.add_argument("--bl1", help="bl1.img. Without it only the scenarios of the direct path can run")
    parser.add_argument("--fw", required=True, help="firmware.img")
    parser.add_argument("--fw2", help="a firmware with a higher version")
    parser.add_argument("--bl1b", action="append", default=[], help="another BL1: for the same board with a higher version, or for "
                        "another board. May be given twice; the identity in the header tells which it is")
    parser.add_argument("--bl1-stream", help="a BL1 that can receive a firmware on its own stream")
    parser.add_argument("--bl1-trials", type=int, choices=(1, 2, 3, 4), default=1, metavar="N",
                        help="how often --bl1 starts a firmware on trial: a build option of the BL1, 1 to 4 (contract 4.1)")
    parser.add_argument("--chip", help="name in chips/ or path of a chip file; default: the chip of --board, else kwref_arm")
    parser.add_argument("--board", help="a board that a chip file describes: which memories are fitted. It chooses chip and medium")
    parser.add_argument("--medium", choices=MEDIA, help="where the slots are; default: that of the board, else emmc-boot")
    parser.add_argument("--scenario", action="append", nargs="+", default=[], metavar="NAME", help="default: all of them; `nor` = "
                        "all of them on the SPI NOR layout")
    parser.add_argument("--fw-confirm", default="update confirm", metavar="LINE", help="console line that makes the firmware confirm")
    parser.add_argument("--fw-trial", default="update trial {slot} {seconds}", metavar="LINE", help="console line that makes it try a slot")
    parser.add_argument("--fw-put", default="update put {kind} {size}", metavar="LINE", help="console line that makes it take an image "
                        "file; kind is bl1 or fw")
    parser.add_argument("--fw-trial-bits", type=lambda text: int(text, 0), default=0x2, metavar="BITS",
                        help="request bits 31:16 that tell this firmware that it had asked for a trial")
    parser.add_argument("-v", "--verbose", action="store_true", help="show every jump with registers and shared block")
    args = parser.parse_args()
    names = [name for group in args.scenario for name in group]
    if "nor" in names:
        args.medium = "nor"
        names.remove("nor")
    unknown = [name for name in names if name not in SCENARIOS]
    if unknown:
        parser.error(f"unknown scenario {', '.join(unknown)}; there are: {', '.join(SCENARIOS)}, nor")
    chip = bench.load_chip(args.chip) if args.chip else bench.chip_of_board(args.board) if args.board else bench.load_chip("kwref_arm")
    if chip is None or args.board and args.board not in chip.boards or chip.boards and not args.board:
        parser.error(f"--board: {args.board or 'is needed for this chip'}; there are: " + ", ".join(bench.boards()))
    args.medium = args.medium or (chip.boards[args.board]["medium"] if args.board else "emmc-boot")
    with open(args.rom, "rb") as file:
        rom = file.read()
    optional = {key: read_image(path) if path else None for key, path in
                (("bl1", args.bl1), ("fw", args.fw), ("fw2", args.fw2), ("bl1_stream", args.bl1_stream))}
    others = [read_image(path) for path in args.bl1b]

    print(f"chip {chip.name} {chip.id:04X}, {chip.cores} x {chip.cpu}, " + (f"board {args.board}, " if args.board else "")
          + f"medium {args.medium}, {len(rom)} bytes of ROM")
    failed = False
    for image in [i for i in optional.values() if i] + others:
        h, faults = image.header, image.file_faults()
        kind = "BL1" if h.type == c.BL1 else "firmware"
        note = "" if h.type == c.BL1 else "; no stand-in" if STANDIN not in image.payload else \
            "; STAND-IN, NOT kw-rtos: it only takes the place of a firmware"
        if STANDIN in image.payload and not chip.test_port:
            faults = faults + ["this chip has no test port, so a stand-in cannot run on it"]
        print(f"{'FAILED' if faults else 'ok':8}image {image.name}: {kind} version {h.version:#x} for "
              + ", ".join(f"{a:04X}:{b:04X}" for a, b in h.ids) + note + "".join(f"; {fault}" for fault in faults))
        failed |= bool(faults)
    if failed:
        return 1
    test = Test(chip, MEDIA[args.medium], rom, bl1b=others, confirm_line=args.fw_confirm, trial_bits=args.fw_trial_bits,
                trials=args.bl1_trials, verbose=args.verbose, board=args.board, trial_line=args.fw_trial, put_line=args.fw_put,
                **optional)
    results = run_scenarios(test, names or names_for(chip, MEDIA[args.medium]))
    verdicts = [verdict for verdict, _ in results.values()]
    print(f"{verdicts.count('ok')} passed, {verdicts.count('FAILED')} failed, {verdicts.count('NOT RUN')} not run"
          + (" (with a stand-in instead of kw-rtos)" if STANDIN in optional["fw"].payload else ""))
    return 1 if "FAILED" in verdicts else 2 if "NOT RUN" in verdicts else 0


if __name__ == "__main__":
    sys.exit(main())
