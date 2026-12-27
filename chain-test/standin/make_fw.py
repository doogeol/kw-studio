#!/usr/bin/env python3
"""Makes the stand-in firmware image (standin.c). It is NOT kw-rtos: it takes its place on the chips with a Cortex-M0.

    python3 standin/make_fw.py --chip kwref_arm --version 0x10000 -o firmware.img

Needs arm-none-eabi-gcc and -objcopy in PATH. The image is made for every board of the chip.
"""
import argparse
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(HERE))
import bench                                             # noqa: E402  (needs the path above)
import contract as c                                     # noqa: E402

LINK = """SECTIONS {{ . = {base:#x}; .text : {{ KEEP(*(.table)) *(.text*) *(.rodata*) }}
  /DISCARD/ : {{ *(.ARM.*) *(.comment) *(.note*) }} .data : {{ *(.data* .bss* COMMON) }} }} ASSERT(SIZEOF(.data) == 0, "RAM used")"""


def make(chip, version, size, confirm_line, trial_bits, board=0, min_bl1=0):
    if not chip.test_port or chip.cpu != "cortex-m0":
        sys.exit(f"{chip.name} has no test port: only a firmware with drivers of its own can run there, no stand-in")
    base, uart = chip.code_ram[0], chip.devices["uart"]
    with tempfile.TemporaryDirectory() as tmp:
        script, elf, raw = (os.path.join(tmp, name) for name in ("fw.ld", "fw.elf", "fw.bin"))
        with open(script, "w", encoding="ascii") as file:
            file.write(LINK.format(base=base))
        subprocess.run(["arm-none-eabi-gcc", "-mcpu=cortex-m0", "-mthumb", "-Os", "-std=c11", "-ffreestanding", "-nostdlib",
                        "-Wall", "-Wextra", "-Werror", "-Wshadow", "-Wstrict-prototypes", "-Wl,--build-id=none", "-T", script,
                        f"-DUART_BASE={uart['base']:#x}u", f"-DUART_DIVIDER={round(uart['clock_hz'] / uart['baud'])}u",
                        f"-DSTACK_TOP={sum(chip.data_ram):#x}u", f'-DCONFIRM_LINE="{confirm_line}"',
                        f"-DTRIAL_BIT={trial_bits << 16:#x}u", os.path.join(HERE, "standin.c"), "-o", elf], check=True)
        subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", elf, raw], check=True)
        with open(raw, "rb") as file:
            payload = file.read()
    if len(payload) > size:
        sys.exit(f"the program has {len(payload)} bytes, --size is {size}")
    value = version                                      # filler that differs from build to build: every block is worth a check
                                                         # 빌드마다 다른 값으로 채워 모든 블록을 검사할 의미가 있게 한다.
    while len(payload) < size:
        value = value * 1664525 + 1013904223 & 0xFFFFFFFF
        payload += (value >> 16 & 0xFF).to_bytes(1, "little")
    header = c.Header(c.FIRMWARE, len(payload), base, base, version, c.crc32(payload), ((chip.id, board),), chip.cpu_kinds[0],
                      min_bl1=min_bl1)
    return header.pack().ljust(c.PAYLOAD_AT, b"\xFF") + payload.ljust(c.rnd(len(payload)), b"\0")


def main():
    def number(text):
        return int(text, 0)
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--chip", default="kwref_arm", help="name in chips/ or path of a chip file")
    parser.add_argument("--version", type=number, default=0x10000)
    parser.add_argument("--size", type=number, default=5001, help="bytes of payload; the program is filled up to it")
    parser.add_argument("--confirm-line", default="update confirm", help="what run.py --fw-confirm has to say")
    parser.add_argument("--trial-bits", type=number, default=0x2, help="bit of request bits 31:16 that means: a trial was asked for")
    parser.add_argument("-o", "--output", required=True)
    args = parser.parse_args()
    data = make(bench.load_chip(args.chip), args.version, args.size, args.confirm_line, args.trial_bits)
    faults = c.Image(data).file_faults()
    if faults:
        sys.exit("; ".join(faults))
    with open(args.output, "wb") as file:
        file.write(data)


if __name__ == "__main__":
    main()
