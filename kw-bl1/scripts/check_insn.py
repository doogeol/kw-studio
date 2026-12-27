#!/usr/bin/env python3
"""Checks the machine code of BL1: no instruction the CPU does not have or that BL1 must not use.

  check_insn.py bl1.elf --arch v6m|v7m|rv32

v6m   every 32-bit instruction is BL, MSR, MRS, DSB, DMB or ISB: ARMv6-M has no other.
v7m   no coprocessor or FPU instruction: the FPU is off when BL1 runs.
both  no SVC, BKPT, WFI, WFE, CPSIE and no write to PRIMASK, BASEPRI, FAULTMASK or CONTROL: BL1 runs with interrupts
      masked, enables none and must not stop. No symbol __aeabi_*: BL1 is linked without the compiler's library.
rv32  no ECALL, EBREAK, WFI, MRET and no write to mstatus or mie.
Data between the code is told from code by the mapping symbols ($t, $d, $x) that the assembler leaves in the file.
"""
import argparse
import struct
import sys

from bl1img import EM_ARM, EM_RISCV, Elf, ImageError

SHF_EXECINSTR = 4


def code_ranges(elf, index):
    """Halfword-aligned stretches of code in a section: [(offset, end)]."""
    _, _, _, addr, body = elf.sections[index]
    marks = {}
    for name, value, shndx in elf.symbols:
        if shndx == index and name[:2] in ('$t', '$a', '$d', '$x') and name[2:3] in ('', '.', 'r'):
            marks.setdefault(value - addr, set()).add(name[1])
    points = sorted(marks)
    if not points or points[0] != 0:
        raise ImageError('section %s has no mapping symbol at its start' % elf.sections[index][0])
    for off, end in zip(points, points[1:] + [len(body)]):
        if 'a' in marks[off]:
            raise ImageError('Arm (not Thumb) code at 0x%08X' % (addr + off))
        if marks[off] != {'d'}:
            yield off, end


def thumb_fault(arch, w1, w2):
    """What is wrong with a Thumb instruction, or None. w2 is None for a 16-bit instruction."""
    if w2 is None:
        if w1 & 0xFF00 == 0xDF00:
            return 'SVC'
        if w1 & 0xFF00 == 0xBE00:
            return 'BKPT'
        if w1 in (0xBF20, 0xBF30):
            return 'WFE' if w1 == 0xBF20 else 'WFI'
        if w1 & 0xFFF8 == 0xB660:
            return 'CPSIE'
        return None
    msr = w1 & 0xFFE0 == 0xF380 and w2 & 0xD000 == 0x8000
    if msr and w2 & 0xFF in (16, 17, 18, 19, 20):
        return 'MSR to an interrupt mask or CONTROL'
    if w1 == 0xF3AF and w2 & 0xFFFE == 0x8002:
        return 'WFE' if w2 == 0x8002 else 'WFI'
    if arch == 'v6m':
        bl = w1 & 0xF800 == 0xF000 and w2 & 0xD000 == 0xD000
        mrs = w1 == 0xF3EF and w2 & 0xF000 == 0x8000
        barrier = w1 == 0xF3BF and w2 & 0xFFF0 in (0x8F40, 0x8F50, 0x8F60)
        if not (bl or msr or mrs or barrier):
            return 'no ARMv6-M instruction'
    elif w1 & 0xEC00 == 0xEC00:
        return 'coprocessor or FPU instruction'
    return None


def riscv_fault(w):
    if w & 3 != 3:
        return 'EBREAK' if w & 0xFFFF == 0x9002 else None
    names = {0x00000073: 'ECALL', 0x00100073: 'EBREAK', 0x10500073: 'WFI', 0x30200073: 'MRET'}
    if w in names:
        return names[w]
    if w & 0x7F == 0x73 and w >> 12 & 3 and w >> 20 in (0x300, 0x304):
        reads_only = w >> 12 & 3 != 1 and not w >> 15 & 31      # csrrs / csrrc with x0
                                                                # x0을 쓰는 csrrs / csrrc
        return None if reads_only else 'write to mstatus or mie'
    return None


def check(data, arch):
    """(number of instructions, error lines)"""
    elf = Elf(data)
    if elf.machine != (EM_RISCV if arch == 'rv32' else EM_ARM):
        raise ImageError('ELF machine %d is not %s' % (elf.machine, arch))
    errors = ['library function %s in the image' % n for n, _, _ in elf.symbols if n.startswith('__aeabi_')]
    count = 0
    for index, (_, kind, flags, addr, body) in enumerate(elf.sections):
        if kind != 1 or not flags & SHF_EXECINSTR or not body:
            continue
        for off, end in code_ranges(elf, index):
            while off < end:
                w1, = struct.unpack_from('<H', body, off)
                long = w1 & 3 == 3 if arch == 'rv32' else w1 >= 0xE800
                if long and off + 4 > end:
                    raise ImageError('half an instruction at 0x%08X' % (addr + off))
                w2 = struct.unpack_from('<H', body, off + 2)[0] if long else None
                fault = riscv_fault(w1 | (w2 or 0) << 16) if arch == 'rv32' else thumb_fault(arch, w1, w2)
                if fault:
                    errors.append('0x%08X: %04X%s: %s' % (addr + off, w1, ' %04X' % w2 if long else '', fault))
                off += 4 if long else 2
                count += 1
    if not count:
        errors.append('no code found')
    return count, errors


def main():
    p = argparse.ArgumentParser(description='Checks the machine code of BL1.')
    p.add_argument('elf')
    p.add_argument('--arch', required=True, choices=('v6m', 'v7m', 'rv32'))
    a = p.parse_args()
    try:
        with open(a.elf, 'rb') as f:
            count, errors = check(f.read(), a.arch)
    except ImageError as e:
        count, errors = 0, [str(e)]
    for e in errors:
        print('check_insn.py: ' + e, file=sys.stderr)
    print('%d instructions, %s' % (count, 'FAILED' if errors else 'right for ' + a.arch))
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())
