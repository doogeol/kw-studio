#!/usr/bin/env python3
"""Runs the chain with binaries that several releases of arm-none-eabi-gcc made.

    python3 toolchains.py --rom-builds DIR --bl1-builds DIR [--bl1-next DIR] [--chip NAME ...] [--across] TOOLCHAIN ...

A TOOLCHAIN is a directory with bin/arm-none-eabi-gcc; it makes the stand-in firmware. The ROM and the BL1 are finished files, as
everywhere here: <DIR>/<version>/<board>/rom.bin and .../bl1.img, the directories that the program toolchains.py of each of these
projects leaves with --work. --bl1-next is a third one of that kind, from a copy of the BL1 project with a higher version of the BL1
(README.md, "Which builds fit together"); without it the scenario `mixed-builds` does not run.

For each version: every scenario of each chip on the eMMC boot areas and on the NOR. --across: also the ROM of the oldest version
with BL1 and firmware of the newest, and the reverse, because a mask stays and the rest is built again for years.
Exit status 0: everything passed; 1: something failed; 2: nothing failed, but something did not run.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
GCC = "arm-none-eabi-gcc"
#        chip          ROM and BL1   BL1 of another board  BL1 with a stream
CHIPS = {"kwref_arm": ("ref_m0", "ref_m0_n", "ref_m0_rec"),
         "kwref_arm_s": ("ref_m0_s", "ref_m0_s_n", "ref_m0_s_rec"),
         "kwref_arm_h": ("ref_m0_h", None, None)}
DIRECT = ["direct", "direct-refused", "trial-request", "power-cycle"]     # what can run without a BL1


def make_firmware(toolchain, chip, folder):
    env = dict(os.environ, PATH=os.path.join(os.path.abspath(toolchain), "bin") + os.pathsep + os.environ["PATH"])
    images = []
    for version, size in ((0x10000, 5001), (0x20000, 9000)):
        images.append(os.path.join(folder, f"{chip}-{version:x}.img"))
        subprocess.run([sys.executable, "-B", os.path.join(HERE, "standin", "make_fw.py"), "--chip", chip,
                        "--version", hex(version), "--size", str(size), "-o", images[-1]], env=env, check=True)
    return images


def command(args, chip, medium, rom, rest, firmware):
    """The call of run.py: the ROM of the version `rom`, BL1 and firmware of the version `rest`."""
    board, other, stream = CHIPS[chip]

    def bl1(place, name):
        return os.path.join(place, rest, name, "bl1.img")
    line = [sys.executable, "-B", os.path.join(HERE, "run.py"), "--chip", chip, "--medium", medium, "--rom",
            os.path.join(args.rom_builds, rom, board, "rom.bin"), "--fw", firmware[0], "--fw2", firmware[1]]
    if not other:
        return line + ["--scenario"] + DIRECT + (["emmc-half-way"] if medium != "nor" else [])
    line += ["--bl1", bl1(args.bl1_builds, board), "--bl1b", bl1(args.bl1_builds, other),
             "--bl1-stream", bl1(args.bl1_builds, stream)]
    return line + (["--bl1b", bl1(args.bl1_next, board)] if args.bl1_next else [])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--rom-builds", required=True, metavar="DIR")
    parser.add_argument("--bl1-builds", required=True, metavar="DIR")
    parser.add_argument("--bl1-next", metavar="DIR")
    parser.add_argument("--chip", action="append", choices=CHIPS, help="may be repeated; default: all")
    parser.add_argument("--across", action="store_true")
    parser.add_argument("toolchain", nargs="+")
    args = parser.parse_args()
    versions = {}
    for toolchain in args.toolchain:
        done = subprocess.run([os.path.join(toolchain, "bin", GCC), "-dumpfullversion"], check=True, capture_output=True, text=True)
        versions[done.stdout.strip()] = toolchain
    pairs = [(version, version) for version in versions]
    ordered = sorted(versions, key=lambda version: [int(n) for n in version.split(".")])
    if args.across and len(ordered) > 1:
        pairs += [(ordered[0], ordered[-1]), (ordered[-1], ordered[0])]
    worst = {0}
    with tempfile.TemporaryDirectory(prefix="chain-") as folder:
        firmware = {}
        for version, toolchain in versions.items():
            os.mkdir(os.path.join(folder, version))
            for chip in args.chip or CHIPS:
                firmware[version, chip] = make_firmware(toolchain, chip, os.path.join(folder, version))
        for rom, rest in pairs:
            for chip in args.chip or CHIPS:
                for medium in ("emmc-boot", "nor"):
                    done = subprocess.run(command(args, chip, medium, rom, rest, firmware[rest, chip]), stdout=subprocess.PIPE,
                                          stderr=subprocess.STDOUT, text=True, errors="replace")
                    lines = done.stdout.splitlines() or ["no output"]
                    worst.add(done.returncode if done.returncode in (0, 2) else 1)
                    print(f"ROM {rom}, rest {rest}, {chip}, {medium}: {lines[-1]}", flush=True)
                    for line in lines:
                        if re.match("FAILED|NOT RUN", line) or done.returncode not in (0, 1, 2):
                            print("    " + line, flush=True)
    return 1 if 1 in worst else max(worst)


if __name__ == "__main__":
    sys.exit(main())
