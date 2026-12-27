#!/usr/bin/env python3
"""Runs the chain with binaries that several releases of arm-none-eabi-gcc made.

    python3 toolchains.py --rom-builds DIR --bl1-builds DIR [--bl1-next DIR] [--fw-builds DIR] [--fw-next DIR] [--chip NAME ...]
            [--board NAME ...] [--scenario NAME ...] [--across] TOOLCHAIN ...

A TOOLCHAIN is a directory with bin/arm-none-eabi-gcc. ROM, BL1 and firmware are finished files, as everywhere here:

    <DIR>/<version>/<board>/rom.bin, .../bl1.img            what the programs toolchains.py of the ROM and of the BL1 project leave
    <DIR>/<version>/<board>/images/boot_shell/boot_shell.img        what "kw matrix -o DIR" of kw-rtos leaves

--bl1-next and --fw-next are further ones of that kind, from copies of the projects with a higher version (README.md, "Which builds
fit together"); without them the scenario `mixed-builds` does not run. For the chips with a Cortex-M0 there is no firmware of kw-rtos: the
toolchain makes the stand-in. A chip with boards runs with kw-rtos only.

For each version: every scenario, or those of --scenario, for each chip on the eMMC boot areas and on the NOR, or for each of its boards.
--across: also the ROM of the oldest version with BL1 and firmware of the newest, and the reverse, because a mask stays and the rest is
built again for years. Exit status 0: everything passed; 1: something failed; 2: nothing failed, but something did not run.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
GCC = "arm-none-eabi-gcc"
#       chip            board       medium       ROM         BL1         BL1 of another board, with a stream; its trial starts
# 칩, 보드, 매체, ROM, BL1, 스트림이 있는 다른 보드의 BL1과 시험 시작 횟수
RUNS = [("kwref_arm_m3", "ref_m3", None, "ref_m3", "ref_m3", "ref_m3_n", "ref_m3_rec", 1),
        ("kwref_arm_m3", "ref_m3_n", None, "ref_m3", "ref_m3_n", "ref_m3", "ref_m3_rec", 2),
        ("kwref_arm", None, "emmc-boot", "ref_m0", "ref_m0", "ref_m0_n", "ref_m0_rec", 1),
        ("kwref_arm", None, "nor", "ref_m0", "ref_m0", "ref_m0_n", "ref_m0_rec", 1),
        ("kwref_arm_s", None, "emmc-boot", "ref_m0_s", "ref_m0_s", "ref_m0_s_n", "ref_m0_s_rec", 1),
        ("kwref_arm_s", None, "nor", "ref_m0_s", "ref_m0_s", "ref_m0_s_n", "ref_m0_s_rec", 1),
        ("kwref_arm_h", None, "emmc-boot", "ref_m0_h", None, None, None, 1),
        ("kwref_arm_h", None, "nor", "ref_m0_h", None, None, None, 1)]
CHIPS = list(dict.fromkeys(run[0] for run in RUNS))
BOARDS = [run[1] for run in RUNS if run[1]]
IMAGE = os.path.join("images", "boot_shell", "boot_shell.img")
DIRECT = ["direct", "direct-refused", "trial-request", "power-cycle"]     # what can run without a BL1
    # BL1 없이 실행할 수 있는 것


def make_firmware(toolchain, chip, folder):
    env = dict(os.environ, PATH=os.path.join(os.path.abspath(toolchain), "bin") + os.pathsep + os.environ["PATH"])
    images = []
    for version, size in ((0x10000, 5001), (0x20000, 9000)):
        images.append(os.path.join(folder, f"{chip}-{version:x}.img"))
        subprocess.run([sys.executable, "-B", os.path.join(HERE, "standin", "make_fw.py"), "--chip", chip,
                        "--version", hex(version), "--size", str(size), "-o", images[-1]], env=env, check=True)
    return images


def command(args, run, rom, rest, standin):
    """The call of run.py: the ROM of the version `rom`, BL1 and firmware of the version `rest`."""
    chip, board, medium, rom_board, own, other, stream, trials = run

    def bl1(place, name):
        return os.path.join(place, rest, name, "bl1.img")
    line = [sys.executable, "-B", os.path.join(HERE, "run.py"), "--rom", os.path.join(args.rom_builds, rom, rom_board, "rom.bin")]
    line += ["--board", board] if board else ["--chip", chip, "--medium", medium]
    if board:
        line += ["--fw", os.path.join(args.fw_builds, rest, board, IMAGE)]
        line += ["--fw2", os.path.join(args.fw_next, rest, board, IMAGE)] if args.fw_next else []
    else:
        line += ["--fw", standin[0], "--fw2", standin[1]]
    names = args.scenario
    if own:
        line += ["--bl1", bl1(args.bl1_builds, own), "--bl1b", bl1(args.bl1_builds, other), "--bl1-stream", bl1(args.bl1_builds, stream),
                 "--bl1-trials", str(trials)] + (["--bl1b", bl1(args.bl1_next, own)] if args.bl1_next else [])
    else:
        names = names or DIRECT + (["emmc-half-way"] if medium != "nor" else [])
    return line + (["--scenario"] + names if names else [])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--rom-builds", required=True, metavar="DIR")
    parser.add_argument("--bl1-builds", required=True, metavar="DIR")
    parser.add_argument("--bl1-next", metavar="DIR")
    parser.add_argument("--fw-builds", metavar="DIR")
    parser.add_argument("--fw-next", metavar="DIR")
    parser.add_argument("--chip", action="append", choices=CHIPS, help="may be repeated; default: all")
    parser.add_argument("--board", action="append", choices=BOARDS, help="only this board of a chip with boards; may be repeated")
    parser.add_argument("--scenario", action="append", metavar="NAME", help="may be repeated; default: all")
    parser.add_argument("--across", action="store_true")
    parser.add_argument("toolchain", nargs="+")
    args = parser.parse_args()
    runs = [run for run in RUNS if (not args.chip or run[0] in args.chip) and (not args.board or run[1] in args.board)]
    if not runs:
        parser.error("no such board on this chip")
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
        standin = {}
        for version, toolchain in versions.items():
            os.mkdir(os.path.join(folder, version))
            for chip in {run[0] for run in runs if not run[1]}:
                standin[version, chip] = make_firmware(toolchain, chip, os.path.join(folder, version))
        for rom, rest in pairs:
            for run in runs:
                what = f"ROM {rom}, rest {rest}, {run[0]}, {run[1] or run[2]}"
                if run[1] and not args.fw_builds:
                    worst.add(2)
                    print(f"{what}: NOT RUN, needs --fw-builds: this chip has no stand-in", flush=True)
                    continue
                done = subprocess.run(command(args, run, rom, rest, standin.get((rest, run[0]))), stdout=subprocess.PIPE,
                                      stderr=subprocess.STDOUT, text=True, errors="replace")
                lines = done.stdout.splitlines() or ["no output"]
                worst.add(done.returncode if done.returncode in (0, 2) else 1)
                print(f"{what}: {lines[-1]}", flush=True)
                for line in lines:
                    if re.match("FAILED|NOT RUN", line) or done.returncode not in (0, 1, 2):
                        print("    " + line, flush=True)
    return 1 if 1 in worst else max(worst)


if __name__ == "__main__":
    sys.exit(main())
