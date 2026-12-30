#!/usr/bin/env python3
"""kw-rom: checks the machine code of the ROM, and that no command which writes to a medium exists in its sources.

usage: check_insn.py rom.elf --arch v6m|v7m|rv32 [--objdump PROGRAM] [--root DIR]

In rom.elf:
 - v6m: every instruction exists on ARMv6-M. The assembler accepts some that do not, for example "msr basepri" for a
   Cortex-M0, without a word. Allowed 32-bit instructions: BL, MSR, MRS, DSB, DMB, ISB, and for MSR and MRS only the
   special registers of ARMv6-M. CBZ, CBNZ and IT do not exist there either.
 - every architecture: nothing that raises an exception by itself, sleeps, or lets interrupts in: SVC, BKPT, UDF, WFI,
   CPSIE; ECALL, EBREAK, WFI, MRET.
 - no helper of the compiler (__aeabi_*): it would bring divisions or 64-bit arithmetic into the ROM.
 - no initialised data: nothing would copy it to RAM.
In the sources below drivers/, lib/ and subsys/ of the project (DIR, default: the parent of this file's directory), because the
ROM must never be able to change a medium:
 - the HC_CMD* words in the header of every eMMC host contain only the commands of contract 3.1, the function table of the host
   holds these words under the names of the class, KW_MMC_CMD*, and kw_mmc_host_cmd() is called with such a name only;
 - only the opcodes of contract 3.2, written as plain numbers, are the second argument of op() and of the first kw_spi_xfer()
   behind a kw_spi_cs(bus, 1), and that byte goes to the same bus.
 - nothing reaches a function table except through the class headers in include/kw/drivers/, whose calls are looked at above: the
   type and the name of a table appear in its definition only, and nobody uses KW_API() or the member api;
 - the functions behind .cmd and .xfer of a table, which take any command word and any byte, are named in their definition
   and in the table only: not even their own driver can call them.
The first two are lists of what is allowed: nobody can name every command that some part may take for a write.
The check reads those places. What it cannot see: a driver that writes a number of its own into the command register of its
IP. The models of the tests refuse every such command that a test makes the ROM send. Exit code 1 with one line per finding."""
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
TABLE = re.compile(r'^const struct kw_\w+_ops \w+_api = \{.*?\};', flags=re.S | re.M)
ANY_COMMAND = re.compile(r'\.\s*(?:cmd|xfer)\s*=\s*(\w+)')        # members of a table that take whatever they are given
    # 전달받은 값을 그대로 쓰는 테이블 멤버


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
                                                        # 어셈블러가 데이터로 표시한 리터럴 풀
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
    """name, text = the header of one host driver. Returns (findings, number of command words)."""
    errors, count = [], 0
    for macro, value in re.findall(r'^[ \t]*#[ \t]*define[ \t]+(HC_CMD\w*)[ \t]+(.*)$', strip_comments(text), flags=re.M):
        count += 1
        m = re.fullmatch(r'HC\(([^,]*),.*\)', value.strip())    # DWC_mshc: the index is the first argument
                                                                # DWC_mshc는 첫 인자가 인덱스다
        index = number(m[1] if m else value)                    # DW MSHC: the index is in bits 5:0
                                                                # DW MSHC는 비트 5:0이 인덱스다
        if index is None:
            errors.append('%s: %s: the command index cannot be read' % (name, macro))
        elif index & 0x3F not in EMMC_ALLOWED:
            errors.append('%s: %s is CMD%d: not one of the commands the ROM may send' % (name, macro, index & 0x3F))
        elif re.fullmatch(r'HC_CMD(\d+)(_INIT)?', macro) and int(re.sub(r'\D', '', macro)) != index & 0x3F:
            errors.append('%s: %s is CMD%d' % (name, macro, index & 0x3F))
    return errors, count


def check_word_table(name, text, commands):
    """name, text = one host driver; commands = the names KW_MMC_CMD* of the class. Every command must have its own word."""
    table = re.search(r'\.word\s*=\s*\{([^}]*)\}', strip_comments(text))
    entries = [' '.join(e.split()) for e in table[1].split(',') if e.strip()] if table else []
    errors, found = [], []
    for entry in entries:
        m = re.fullmatch(r'\[KW_MMC_(CMD\w+)\] = HC_(CMD\w+)', entry)
        if not m or m[1] != m[2]:
            errors.append('%s: .word has "%s", not [KW_MMC_CMDn] = HC_CMDn' % (name, entry))
        else:
            found.append('KW_MMC_' + m[1])
    if not errors and sorted(found) != sorted(commands):
        errors.append('%s: .word must name every command of the class once' % name)
    return errors


def calls(text, function):
    """(position behind it, arguments) of every call of `function`; its definitions and declarations are among them."""
    found = []
    for m in re.finditer(r'\b%s\(' % function, text):
        depth, args, at = 0, [''], m.end()
        while at < len(text) and (depth or text[at] != ')'):
            depth += {'(': 1, ')': -1}.get(text[at], 0)
            if text[at] == ',' and not depth:
                args.append('')
            else:
                args[-1] += text[at]
            at += 1
        found.append((at + 1, [' '.join(a.split()) for a in args]))
    return found


def check_nor(name, text):
    """The first byte behind every "chip select active", also through the helper op(bus, code), whose callers are looked at
    instead of its body. Returns (findings, number of opcodes found)."""
    text, errors, places = strip_comments(text), [], []
    helper = re.search(r'^static uint32_t op\(const struct kw_device \*bus, uint32_t code\)\n\{.*?^\}', text, flags=re.S | re.M)
    inside = helper.span() if helper else (0, 0)
    for at, args in calls(text, 'op'):
        if not inside[0] < at < inside[1]:                          # else it is the head of its definition
            # 아니면 정의의 시작 부분이다
            places.append(args if re.fullmatch(r'(\w+->)?bus', args[0]) else ['?', ''])
    selects = calls(text, 'kw_spi_cs')
    for at, (bus, on, *_) in [(at, args + ['']) for at, args in selects]:
        if not re.fullmatch('1u?', on):
            continue
        first = (calls(text[at:], 'kw_spi_xfer') or [(0, ['?', ''])])[0][1]
        if inside[0] < at < inside[1] and first == ['bus', 'code']:
            continue
        places.append(first if first[0] == bus else ['?', ''])
    ends = [re.fullmatch('([01])u?', args[-1]) for _, args in selects]
    if None in ends or sum(int(m[1]) for m in ends) * 2 != len(ends):
        errors.append('%s: kw_spi_cs() must be called with a plain 1 and, once for each, a plain 0' % name)
    for args in places:
        value = number(args[1]) if len(args) == 2 else None
        if args[0] == '?':
            errors.append('%s: a command that does not go to the bus of the flash' % name)
        elif value is None:
            errors.append('%s: the opcode "%s" is no plain number' % (name, args[1]))
        elif value not in NOR_ALLOWED:
            errors.append('%s: opcode 0x%02X: not one of the opcodes the ROM may send' % (name, value))
    return errors, len(places)


def check_tables(name, text):
    """name, text = one source: is every device used through its class header, and every command given through it?"""
    text, errors = strip_comments(text), []
    rest = TABLE.sub('', text)
    for m in re.finditer(r'\bKW_API\b|(?:->|\.)\s*api\b|\bstruct\s+kw_\w+_ops\b|\b\w+_api\b', rest):
        errors.append('%s: "%s": a device is used through the functions of its class header only' % (name, ' '.join(m[0].split())))
    for function in sorted({f for table in TABLE.findall(text) for f in ANY_COMMAND.findall(table)}):
        if len(re.findall(r'\b%s\b' % function, rest)) != 1:
            errors.append('%s: %s() takes any command, so only its definition and the function table may name it' % (name, function))
    return errors


def check_sources(root):
    errors = []

    def read(path):
        with open(os.path.join(root, path), encoding='utf-8') as f:
            return f.read()

    code = sorted(os.path.relpath(os.path.join(folder, name), root).replace(os.sep, '/') for top in ('drivers', 'lib', 'subsys')
                  for folder, _, names in os.walk(os.path.join(root, top)) for name in names if name.endswith(('.c', '.h')))
    path = 'include/kw/drivers/mmc.h'
    commands = re.findall(r'\bKW_MMC_CMD\w+', re.search(r'enum \{(.*?)\}', strip_comments(read(path)), flags=re.S)[1])
    hosts = [p for p in code if re.search(r'\bstruct kw_mmc_ops \w+ = \{', read(p))]
    errors += [] if hosts and commands else ['drivers/: no eMMC host found']
    for path in hosts:
        header = path[:-1] + 'h'
        e, n = check_emmc_words(header, read(header)) if os.path.exists(os.path.join(root, header)) else ([], 0)
        errors += (e if n else ['%s: no HC_CMD* word found' % header]) + check_word_table(path, read(path), commands)
    for path in code:
        text = strip_comments(read(path))
        for _, args in calls(text, 'kw_mmc_host_cmd'):
            if len(args) < 2 or args[1] not in commands:
                errors.append('%s: kw_mmc_host_cmd(%s): not a command of the class' % (path, ', '.join(args)))
        errors += check_tables(path, text)
    opcodes = 0
    for path in code:
        e, n = check_nor(path, read(path))
        errors, opcodes = errors + e, opcodes + n
    return errors + ([] if opcodes else ['drivers/: no opcode of the SPI NOR found'])


def main():
    p = argparse.ArgumentParser(description='Checks the instructions of the ROM and its storage commands.')
    p.add_argument('elf')
    p.add_argument('--arch', choices=('v6m', 'v7m', 'rv32'), required=True)
    p.add_argument('--objdump', help='default: the one of the usual toolchain, from PATH')
    p.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    a = p.parse_args()
    objdump = a.objdump or ('riscv32-unknown-elf-objdump' if a.arch == 'rv32' else 'arm-none-eabi-objdump')

    def run(*args):
        return subprocess.run([objdump, *args, a.elf], check=True, capture_output=True, text=True).stdout

    errors = check_code(run('-d'), a.arch) + check_symbols(run('-h', '-t')) + check_sources(a.root)
    if errors:
        sys.exit('\n'.join('check_insn.py: ' + e for e in errors))


if __name__ == '__main__':
    main()
