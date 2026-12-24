#!/usr/bin/env python3
"""kw-rom: checks the machine code of the ROM, and that no command which writes to a medium exists in its sources.

usage: check_insn.py rom.elf --arch v6m|v7m|rv32 [--objdump PROGRAM] [--src DIR]

In rom.elf:
 - v6m: every instruction exists on ARMv6-M. The assembler accepts some that do not, for example "msr basepri" for a
   Cortex-M0, without a word. Allowed 32-bit instructions: BL, MSR, MRS, DSB, DMB, ISB, and for MSR and MRS only the
   special registers of ARMv6-M. CBZ, CBNZ and IT do not exist there either.
 - every architecture: nothing that raises an exception by itself, sleeps, or lets interrupts in: SVC, BKPT, UDF, WFI,
   CPSIE; ECALL, EBREAK, WFI, MRET.
 - no helper of the compiler (__aeabi_*): it would bring divisions or 64-bit arithmetic into the ROM.
 - no initialised data: nothing would copy it to RAM.
In the sources (src/, or DIR), because the ROM must never be able to change a medium:
 - the HC_CMD* words of the two host headers contain only the eMMC commands of contract 3.1, and host_cmd() is called with
   such a word only;
 - in nor.c only the opcodes of contract 3.2 are the argument of op() or the first byte after spi_cs(1), written as plain
   numbers.
Both are lists of what is allowed: nobody can name every command that some part may take for a write.
The check reads those places, not every number of the sources. Exit code 1 with one line per finding."""
import argparse
import os
import re
import subprocess
import sys

FORBIDDEN = {
    'arm': {'svc', 'bkpt', 'udf', 'wfi', 'cpsie'},
    'rv32': {'ecall', 'ebreak', 'wfi', 'mret', 'unimp'},
}
V6M_WIDE = {'bl', 'msr', 'mrs', 'dsb', 'dmb', 'isb'}
V6M_ABSENT = re.compile(r'(cbn?z|it[te]{0,3})$')
V6M_SPECIAL = {'apsr', 'iapsr', 'eapsr', 'xpsr', 'psr', 'ipsr', 'epsr', 'iepsr', 'msp', 'psp', 'primask', 'control',
               'cpsr_f', 'cpsr_fc', 'apsr_nzcvq'}
EMMC_ALLOWED = {0, 1, 2, 3, 6, 7, 13, 17}
NOR_ALLOWED = {0x03, 0x05, 0x66, 0x99, 0xAB}


def check_code(listing, arch):
    """listing = output of objdump -d. Returns the findings."""
    errors, count, func = [], 0, '?'
    for line in listing.splitlines():
        m = re.match(r'[0-9a-f]+ <(.+)>:$', line)
        if m:
            func = m[1]
            continue
        m = re.match(r'\s*([0-9a-f]+):\t([0-9a-f ]+?)\s*\t(\S+)\s*(.*)', line)
        if not m:
            continue
        addr, code, name, args = m[1], m[2].split(), m[3].lower(), m[4]
        if name in ('.word', '.short', '.hword', '.byte'):
            continue                                    # literal pool, marked as data by the assembler
        count += 1
        where = '%s at 0x%s: %s %s' % (func, addr, name, args.split('@')[0].split(';')[0].strip())
        base = name.split('.')[0] if arch != 'rv32' else name.replace('c.', '', 1)
        if '<undefined>' in line.lower() or name.startswith('.'):
            errors.append('%s: not an instruction' % where)
        elif base in FORBIDDEN['rv32' if arch == 'rv32' else 'arm']:
            errors.append('%s: not allowed in the ROM' % where)
        elif arch == 'v6m':
            if (len(code) > 1 or len(code[0]) > 4) and base not in V6M_WIDE or V6M_ABSENT.match(base):
                errors.append('%s: does not exist on ARMv6-M' % where)
            elif base in ('msr', 'mrs'):
                ops = [o.strip() for o in re.split(r'[@;]', args)[0].lower().split(',')]
                if ops[0 if base == 'msr' else -1] not in V6M_SPECIAL:
                    errors.append('%s: this special register does not exist on ARMv6-M' % where)
    if not count:
        errors.append('no instruction found')
    return errors


def check_symbols(table):
    """table = output of objdump -h -t. Returns the findings."""
    errors = []
    for line in table.splitlines():
        m = re.match(r'\s*\d+\s+(\.s?data\S*)\s+([0-9a-f]{8})\s', line)
        if m and int(m[2], 16):
            errors.append('%s has %d bytes: the ROM must not have initialised data' % (m[1], int(m[2], 16)))
        m = re.search(r'\s(__aeabi_\w+)$', line)
        if m:
            errors.append('%s: helper of the compiler' % m[1])
    return errors


def strip_comments(text):
    return re.sub(r'/\*.*?\*/|//[^\n]*', lambda m: re.sub(r'[^\n]', ' ', m[0]), text, flags=re.S)


def number(text):
    """Value of a constant expression of plain C numbers, or None."""
    text = re.sub(r'\b(0[xX][0-9a-fA-F]+|\d+)[uUlL]*\b', r'\1', text.strip())
    if not re.fullmatch(r'(0[xX][0-9a-fA-F]+|\d+|[()|&+<>\s])+', text):
        return None
    try:
        return int(eval(text, {'__builtins__': {}}))
    except (SyntaxError, TypeError, ValueError):
        return None


def check_emmc_words(name, text):
    """name, text = one host header. Returns (findings, number of command words)."""
    errors, count = [], 0
    for macro, value in re.findall(r'^[ \t]*#[ \t]*define[ \t]+(HC_CMD\w*)[ \t]+(.*)$', strip_comments(text), flags=re.M):
        count += 1
        m = re.fullmatch(r'HC\(([^,]*),.*\)', value.strip())    # DWC_mshc: the index is the first argument
        index = number(m[1] if m else value)                    # DW MSHC: the index is in bits 5:0
        if index is None:
            errors.append('%s: %s: the command index cannot be read' % (name, macro))
        elif index & 0x3F not in EMMC_ALLOWED:
            errors.append('%s: %s is CMD%d: not one of the commands the ROM may send' % (name, macro, index & 0x3F))
    return errors, count


def check_nor(name, text):
    """Returns (findings, number of opcodes found)."""
    text, errors, count = strip_comments(text), [], 0
    places = [m[1] for m in re.finditer(r'(?<![\w])op\(\s*([^)]*)\)', text) if m[1].strip() != 'uint32_t code']
    for m in re.finditer(r'spi_cs\(\s*1u?\s*\)\s*;', text):
        first = re.search(r'spi_xfer\(\s*([^)]*)\)', text[m.end():])
        places.append(first[1] if first else '')
    if len(re.findall(r'\bspi_cs\(', text)) != 2 * len(re.findall(r'\bspi_cs\(\s*1u?\s*\)\s*;', text)):
        errors.append('%s: spi_cs() must be called with a plain 1 and, once for each, a plain 0' % name)
    for p in places:
        if p.strip() == 'code':
            continue                                    # inside op(): its callers are looked at
        count += 1
        value = number(p)
        if value is None:
            errors.append('%s: the opcode "%s" is no plain number' % (name, p.strip()))
        elif value not in NOR_ALLOWED:
            errors.append('%s: opcode 0x%02X: not one of the opcodes the ROM may send' % (name, value))
    return errors, count


def check_sources(src):
    errors = []

    def read(name):
        with open(os.path.join(src, name), encoding='utf-8') as f:
            return f.read()

    for name in ('emmc_dw.h', 'emmc_sdhci.h'):
        e, n = check_emmc_words(name, read(name))
        errors += e if n else ['%s: no HC_CMD* word found' % name]
    for name in sorted(os.listdir(src)):
        if name.endswith('.c'):
            for arg in re.findall(r'\bhost_cmd\(\s*([^,]*),', strip_comments(read(name))):
                if not re.fullmatch(r'HC_CMD\w+|uint32_t cmd', arg.strip()):
                    errors.append('%s: host_cmd(%s, ...): not a command word of the host header' % (name, arg.strip()))
    e, n = check_nor('nor.c', read('nor.c'))
    return errors + (e if n else ['nor.c: no opcode found'])


def main():
    p = argparse.ArgumentParser(description='Checks the instructions of the ROM and its storage commands.')
    p.add_argument('elf')
    p.add_argument('--arch', choices=('v6m', 'v7m', 'rv32'), required=True)
    p.add_argument('--objdump', help='default: the one of the usual toolchain, from PATH')
    p.add_argument('--src', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src'))
    a = p.parse_args()
    objdump = a.objdump or ('riscv32-unknown-elf-objdump' if a.arch == 'rv32' else 'arm-none-eabi-objdump')

    def run(*args):
        return subprocess.run([objdump, *args, a.elf], check=True, capture_output=True, text=True).stdout

    errors = check_code(run('-d'), a.arch) + check_symbols(run('-h', '-t')) + check_sources(a.src)
    if errors:
        sys.exit('\n'.join('check_insn.py: ' + e for e in errors))


if __name__ == '__main__':
    main()
