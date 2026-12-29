#!/usr/bin/env python3
"""kwlint: may this ELF file run on its CPU?

  kwlint.py ELF --isa v6m|v7m|v7m-fp|none --cpu NAME [--attrs TAG=VALUE,!TAG,...] [--objects LIST --nm PROGRAM]
            [--vectors SYMBOL [--facts devicetree_facts.h]] [--devicetree devicetree_generated.json [--map MAP]]
            [--thin ALLOW] [--max N] [-o lint.txt]

Findings: Thumb instructions that the CPU does not have; ARM-state code; addresses of system registers that
ARMv6-M reserves (in literal pools); build attributes of another CPU or float ABI; undefined weak symbols of the
objects; with --vectors, words of the vector table at SYMBOL that do not lead to the handler
of their exception (VECTORS below) or, behind them, of their interrupt line: the facts name the line of the
inter-processor interrupt; with --devicetree, objects that reach for the chip select of a flash or a DMA channel past
the functions that check (DOORS and lint_tables below) or for an eMMC past the functions of kw/emmc.h (lint_emmc), with --map, the link map of the image, also whether what else was
linked, a library for example, names a function of DOORS; with --thin, functions of at most 12 bytes that contain a call.  Such a function only passes
its arguments on: 13 cycles, 8 bytes of code and 8 of stack on ARMv6-M, where GCC makes no tail call.  ALLOW is a text
file with the names of those that must exist, one per line, # comments.
LIST is a text file with the object files of the image, one per line; only the line ends separate them.  PROGRAM is the
gcc-nm of the compiler, which also reads objects built with LTO.  With --isa none only the weak references are checked.
Exit status: 0 clean (the report is written), 1 findings, 2 bad input.
"""
import argparse
import bisect
import json
import os
import re
import struct
import subprocess
import sys

from kwelf import (Elf, ElfError, EM_ARM, ET_REL, SHF_ALLOC, SHF_EXECINSTR, SHT_NOBITS, STT_FUNC, STT_OBJECT, remove_report,
                   write_report)

# special register numbers of MSR / MRS: xPSR views, MSP, PSP, PRIMASK, CONTROL; ARMv7-M adds BASEPRI,
# BASEPRI_MAX, FAULTMASK
# MSR / MRS의 특수 레지스터 번호다. xPSR의 각 뷰, MSP, PSP, PRIMASK, CONTROL이 있고 ARMv7-M은 BASEPRI, BASEPRI_MAX, FAULTMASK도
# 쓴다.
V6M_SYSM = frozenset((0, 1, 2, 3, 5, 6, 7, 8, 9, 16, 20))
V7M_SYSM = V6M_SYSM | {17, 18, 19}
# System control space addresses that ARMv6-M reserves; VTOR and the MPU only on Cortex-M0 (SoC options on M0+)
# ARMv6-M의 시스템 제어 공간에서 예약한 주소다. VTOR와 MPU는 Cortex-M0에서만 예약한다(M0+에서는 SoC 옵션).
V6M_RESERVED = {0xE000ED18: 'SHPR1', 0xE000ED28: 'CFSR', 0xE000ED2C: 'HFSR', 0xE000ED34: 'MMFAR', 0xE000ED38: 'BFAR',
                0xE000ED3C: 'AFSR', 0xE000ED88: 'CPACR', 0xE000EF00: 'STIR', 0xE000EDFC: 'DEMCR'}
CM0_ABSENT = {0xE000ED08: 'VTOR', 0xE000ED90: 'MPU_TYPE', 0xE000ED94: 'MPU_CTRL', 0xE000ED98: 'MPU_RNR',
              0xE000ED9C: 'MPU_RBAR', 0xE000EDA0: 'MPU_RASR'}


# Handler of every exception of the architecture. An image that has the function must have it in the word of its number.
# 아키텍처가 정의한 각 예외의 핸들러다. 이미지에 이 함수가 있으면 해당 예외 번호의 워드에 함수가 있어야 한다.
VECTORS = {1: 'kw_reset', 2: 'NMI_Handler', 3: 'HardFault_Handler', 4: 'MemManage_Handler', 5: 'BusFault_Handler',
           6: 'UsageFault_Handler', 11: 'SVC_Handler', 12: 'DebugMon_Handler', 14: 'PendSV_Handler', 15: 'SysTick_Handler'}
# Words that belong to no exception; ARMv6-M has no fault but the HardFault.
# 예외를 배정하지 않은 워드다. ARMv6-M의 결함 예외는 HardFault뿐이다.
RESERVED = {'v7m': (7, 8, 9, 10, 13), 'v6m': (4, 5, 6, 7, 8, 9, 10, 12, 13)}
# Entry of an interrupt line (word 16 + line) and of the line of the inter-processor interrupt.
# 인터럽트 라인(워드 16 + 라인 번호)과 프로세서 간 인터럽트 라인의 항목
LINE_ENTRY, IPI_ENTRY = 'kw_arm_irq_entry', 'kw_arm_ipi_isr'


def reserved(word, cpu):
    if word in V6M_RESERVED:
        return V6M_RESERVED[word]
    if word in CM0_ABSENT and cpu == 'cortex-m0':
        return CM0_ABSENT[word]
    if 0xE0001000 <= word <= 0xE0001FFF:
        return 'the DWT cycle counter block'
    return 'ARMv7-M ID register' if 0xE000ED40 <= word <= 0xE000ED7F else None


def read_text(path):
    with open(path, encoding='utf-8') as f:
        try:
            return f.read()
        except UnicodeDecodeError as e:
            raise ElfError(f'{path}: byte {e.start} is not UTF-8 text: is this the right file?') from None


def intact(path, read, *args):
    """read(*args); a file whose tables lead outside of it is bad input like any other."""
    try:
        return read(*args)
    except (struct.error, IndexError, ValueError, OverflowError) as e:
        raise ElfError(f'{path}: damaged ELF file ({e}): link it again') from None


def wide(hw1):
    return hw1 >> 11 in (0b11101, 0b11110, 0b11111)


def check16(hw, isa):
    """Reason why a 16-bit instruction is refused, or None.  UDF (0xDExx) is the deliberate trap."""
    if isa != 'v6m':
        return None
    if hw >> 10 == 0x11:                                    # 0x4400-0x47FF: high registers, BX, BLX
                                                            # 0x4400-0x47FF는 상위 레지스터, BX, BLX다.
        kind, hm, hd = hw >> 8 & 3, hw >> 3 & 15, hw >> 4 & 8 | hw & 7
        if kind == 3 and hw & 7:
            return 'BX/BLX with non-zero low bits (UNPREDICTABLE)'
        if kind == 3 and hm == 15:
            return 'BX PC or BLX PC (leaves Thumb state, or UNPREDICTABLE)'
        if kind == 1 and ((hd < 8 and hm < 8) or hd == 15 or hm == 15):
            return 'CMP with two low registers or with PC (UNPREDICTABLE)'
        return 'ADD PC, PC (UNPREDICTABLE)' if kind == 0 and hd == 15 and hm == 15 else None
    if hw >> 12 == 0xB:                                     # miscellaneous
                                                            # 기타
        kind = hw >> 8 & 15
        if kind in (0, 2, 14):                              # ADD/SUB SP, extend, BKPT
                                                            # ADD/SUB SP, 확장, BKPT
            return None
        if kind in (4, 5, 12, 13):
            return None if hw & 0x1FF else 'PUSH/POP of no register (UNPREDICTABLE)'
        if kind == 6:
            if hw & 0xFFEF == 0xB662:
                return None                                 # CPSIE i, CPSID i
                                                            # CPSIE i, CPSID i 명령
            return 'CPS that changes A or F' if hw & 0xFFE0 == 0xB660 else 'undefined instruction'
        if kind == 10:
            return 'undefined instruction' if hw >> 6 & 3 == 2 else None
        if kind == 15:
            return 'IT (ARMv7-M only)' if hw & 0xF else None
        return 'CBZ/CBNZ (ARMv7-M only)' if kind in (1, 3, 9, 11) else 'undefined instruction'
    return 'STM/LDM of no register (UNPREDICTABLE)' if hw >> 12 == 0xC and not hw & 0xFF else None


def check32(hw1, hw2, isa):
    """Reason why a 32-bit instruction is refused, or None."""
    sysm = hw2 & 0xFF
    if isa == 'v6m':
        if hw1 & 0xF800 == 0xF000 and hw2 & 0xD000 == 0xD000:       # BL
            # BL 명령
            return None
        if hw1 & 0xFFF0 == 0xF380 and hw2 & 0xFF00 == 0x8800:
            if sysm not in V6M_SYSM:
                return f'MSR to special register {sysm}, which ARMv6-M does not have'
            return 'MSR from SP or PC (UNPREDICTABLE)' if hw1 & 15 in (13, 15) else None
        if hw1 == 0xF3EF and hw2 & 0xF000 == 0x8000:
            if sysm not in V6M_SYSM:
                return f'MRS from special register {sysm}, which ARMv6-M does not have'
            return 'MRS to SP or PC (UNPREDICTABLE)' if hw2 >> 8 & 15 in (13, 15) else None
        if hw1 == 0xF3BF and hw2 & 0xFF00 == 0x8F00 and 4 <= hw2 >> 4 & 15 <= 6:    # DSB, DMB, ISB
            # DSB, DMB, ISB 명령
            return None
        if hw1 & 0xFFF0 == 0xF7F0 and hw2 & 0xF000 == 0xA000:       # UDF.W
            # UDF.W 명령
            return None
        return '32-bit instruction that ARMv6-M does not have'
    if hw1 & 0xFFF0 == 0xF380 and hw2 & 0xD000 == 0x8000 and sysm not in V7M_SYSM:
        return f'MSR to special register {sysm}, which ARMv7-M does not have'
    if hw1 == 0xF3EF and hw2 & 0xD000 == 0x8000 and sysm not in V7M_SYSM:
        return f'MRS from special register {sysm}, which ARMv7-M does not have'
    if isa == 'v7m' and hw1 & 0xEC00 == 0xEC00:
        return 'coprocessor or floating-point instruction in an image that never enables the FPU'
    return None


def lint_code(elf, isa, cpu):
    """(address, text) per finding, and the number of instructions."""
    found, count = [], 0
    for sec in elf.sections:
        if not (sec.flags & SHF_ALLOC and sec.flags & SHF_EXECINSTR and sec.size) or sec.type == SHT_NOBITS:
            continue
        base = 0 if elf.type == ET_REL else sec.addr
        marks = sorted((y.value & ~1, y.name[:2]) for y in elf.symbols
                       if y.shndx == sec.index and y.name[:2] in ('$t', '$d', '$a') and y.name[2:3] in ('', '.'))
        if not marks or marks[0][0] > base:
            found.append((base, f'section {sec.name}: no mapping symbol at its start, cannot tell code from data'))
            continue
        if marks[0][0] < base or marks[-1][0] > base + sec.size:
            raise ElfError(f'{elf.path}: section {sec.name}: a mapping symbol lies outside of it '
                           f'({marks[0][0]:#x}..{marks[-1][0]:#x}): damaged ELF file, link it again')
        data = elf.contents(sec)
        for (start, kind), (end, _) in zip(marks, marks[1:] + [(base + sec.size, '')]):
            if kind == '$a' and end > start:
                found.append((start, 'ARM-state code: M-profile cores execute Thumb only'))
            elif kind == '$d' and isa == 'v6m':
                for at in range((start + 3) & ~3, end - 3, 4):
                    name = reserved(int.from_bytes(data[at - base:at - base + 4], 'little'), cpu)
                    if name:
                        found.append((at, f'literal {int.from_bytes(data[at - base:at - base + 4], "little"):#x}: '
                                          f'{name} does not exist on this CPU'))
            elif kind == '$t':
                pc = start
                while pc < end:
                    at = pc - base
                    if pc + 2 > end:
                        found.append((pc, 'half an instruction at the end of its code range'))
                        break
                    hw1 = data[at] | data[at + 1] << 8
                    count += 1
                    if not wide(hw1):
                        why = check16(hw1, isa)
                        text, size = f'{hw1:04x}', 2
                    elif pc + 4 > end:
                        why, text, size = 'cut by the end of its code range', f'{hw1:04x}', 4
                    else:
                        hw2 = data[at + 2] | data[at + 3] << 8
                        why = check32(hw1, hw2, isa)
                        text, size = f'{hw1:04x} {hw2:04x}', 4
                    if why:
                        found.append((pc, f'{text}: {why}'))
                    pc += size
    return found, count


def lint_attributes(elf, want):
    """The merged build attributes of the ELF against the row of cmake/kw_cpu.cmake.  The linker merges those of every
    input, so a libgcc of another CPU shows here as well."""
    have = intact(elf.path, elf.attributes)
    if have is None:
        return ['no build attributes: cannot check the CPU and the float ABI; the linker script must keep .ARM.attributes']
    bad, other = [], 'an input was built for another CPU or float ABI'
    for item in want:
        tag, _, value = item.lstrip('!').partition('=')
        value_now = have.get(int(tag))
        if item.startswith('!') and value_now is not None:
            bad.append(f'build attribute {tag} is {value_now}, must be absent: {other}')
        elif not item.startswith('!') and value_now != int(value):
            bad.append(f'build attribute {tag} is {"absent" if value_now is None else value_now}, must be {value}: {other}')
    hard = '28=1' in want
    if elf.type != ET_REL and bool(elf.flags & 0x400) != hard:
        bad.append(f'e_flags {elf.flags:#x}: {"soft" if hard else "hard"}-float file in a {"hard" if hard else "soft"}-float '
                   f'build: {other}')
    return bad


def ipi_lines(path):
    """Reserved IPI vectors. A legacy image has at most one."""
    facts = read_text(path) if path else ''
    first = re.search(r'^#define KW_DT_IPI_IRQ +(\d+)', facts, re.M)
    if not first:
        return range(0)
    count = re.search(r'^#define KW_DT_IPI_IRQ_COUNT +(\d+)', facts, re.M)
    base = int(first[1])
    return range(base, base + (int(count[1]) if count else 1))


def lint_vectors(elf, symbol, isa, ipi):
    """The vector table: a stack in the handler stacks, 15 words of the architecture, then one word for each interrupt
    line. A wrong word shows only when the exception comes, so no other check of the build would notice it. On an ARMv6-M
    without VTOR this is the table to which the ROM forwards: it jumps to whatever word it finds there."""
    base = {y.value for y in elf.symbols if y.name == symbol and y.shndx}
    if len(base) != 1:
        raise ElfError(f'{elf.path}: --vectors {symbol}: no such symbol: link the image with arch/common/image.ld.in')
    base = base.pop()
    data = next((elf.contents(s)[base - s.addr:base - s.addr + 64] for s in elf.sections
                 if s.flags & SHF_ALLOC and s.type != SHT_NOBITS and s.addr <= base < s.addr + s.size), b'')
    if len(data) < 64:
        return [f'{base:#010x}: no vector table of 16 words at {symbol}: which object has the section .kw_vectors?']
    words = struct.unpack('<16I', data)
    # LTO may give a function a suffix: name.lto_priv.0
    # LTO가 함수 이름에 name.lto_priv.0처럼 접미사를 붙일 수 있다.
    functions = {}
    for y in elf.symbols:
        if y.type == STT_FUNC and y.shndx:
            functions.setdefault(y.name.split('.')[0], set()).add(y.value | 1)
    entries = {value for values in functions.values() for value in values}
    names = {y.name: y.value for y in elf.symbols if y.shndx}
    low, high = names.get('__kw_hstack_start', 0), names.get('__kw_hstack_end', 0)
    out = []
    if not low < words[0] <= high or words[0] % 8:
        out.append(f'vector 0 is {words[0]:#x}: not the end of a handler stack ({low:#x}..{high:#x}, 8 byte aligned)')
    for n in range(1, 16):
        want = functions.get(VECTORS.get(n))
        if want and words[n] not in want:
            out.append(f'vector {n} is {words[n]:#x}: not {VECTORS[n]}, which this image contains')
        elif n == 1 and not want:
            out.append('vector 1: this image has no function kw_reset')
        elif words[n] and words[n] not in entries:
            out.append(f'vector {n} is {words[n]:#x}: no function starts there')
        elif words[n] and n in RESERVED[isa[:3]]:
            out.append(f'vector {n} is {words[n]:#x}: this CPU has no such exception, the word must be 0')
    return out + lint_lines(elf, base, functions, entries, ipi)


def lint_lines(elf, base, functions, entries, ipi):
    """The words behind the first 16. The table is as long as the object that starts at its base says."""
    size = max((y.size for y in elf.symbols if y.value == base and y.shndx and y.type == STT_OBJECT), default=0)
    if not size:
        if LINE_ENTRY in functions or IPI_ENTRY in functions:
            return [f'{base:#010x}: the vector table has no size (.type and .size), so the interrupt lines cannot be checked']
        return []
    data = next(elf.contents(s)[base - s.addr:base - s.addr + size] for s in elf.sections
                if s.flags & SHF_ALLOC and s.type != SHT_NOBITS and s.addr <= base < s.addr + s.size)
    words, out = struct.unpack(f'<{len(data) // 4 - 16}I', data[64:len(data) // 4 * 4]), []
    for line, word in enumerate(words):
        want = IPI_ENTRY if line in ipi and IPI_ENTRY in functions else LINE_ENTRY
        if want in functions and word not in functions[want]:
            out.append(f'vector {16 + line} (interrupt line {line}) is {word:#x}: not {want}')
        elif want not in functions and word not in entries:
            out.append(f'vector {16 + line} (interrupt line {line}) is {word:#x}: no function starts there')
    if IPI_ENTRY in functions and (not ipi or ipi[-1] >= len(words)):
        out.append(f'the image has {IPI_ENTRY}, but its vector table has no word for ' +
                   ('it: --facts names no line KW_DT_IPI_IRQ' if not ipi else f'interrupt line {ipi[-1]}'))
    return out


THIN = 12                               # bytes: push {r4, lr}; bl; movs r0, #n; pop {r4, pc} and one instruction more
                                        # push {r4, lr}, bl, movs r0, #n, pop {r4, pc}와 명령 하나가 더 차지하는 바이트 수


def lint_thin(elf, path):
    """Every function that is a layer of nothing but a call, and that the file `path` does not name."""
    allowed = {line.split('#')[0].strip() for line in read_text(path).split('\n')}
    out, data = [], {s.index: (s, sorted((y.value & ~1, y.name[:2]) for y in elf.symbols if y.shndx == s.index and
                                         y.name[:2] in ('$t', '$d', '$a') and y.name[2:3] in ('', '.')))
                     for s in elf.sections if s.stored and s.flags & SHF_EXECINSTR}
    for y in sorted(elf.symbols, key=lambda y: (y.value, y.name)):
        if y.type != STT_FUNC or y.shndx not in data or not 0 < y.size <= THIN or y.name.split('.')[0] in allowed:
            continue
        sec, marks = data[y.shndx]
        at, end = y.value & ~1, (y.value & ~1) + y.size
        while at + 2 <= end:
            i = bisect.bisect_right(marks, (at, '~')) - 1
            if i < 0 or marks[i][1] != '$t':
                break                                       # literals: no code behind them
                                                            # 리터럴 뒤에는 코드가 없다.
            place = sec.offset + at - (0 if elf.type == ET_REL else sec.addr)
            hw1, hw2 = struct.unpack_from('<HH', elf.data + bytes(4), place)
            if hw1 & 0xFF87 == 0x4780 or wide(hw1) and hw1 >> 11 == 0b11110 and hw2 & 0xD000 == 0xD000:         # BLX, BL
                # BLX, BL 명령
                out.append(f'{y.value & ~1:#010x} <{y.name}>: a function of {y.size} bytes that only calls another one: make it '
                           f'inline or an alias (KW_EXPORT_AS), or name it in {path}')
                break
            at += 4 if wide(hw1) else 2
    return out


def object_symbols(path, program):
    """(object, letter, name) for every symbol of the objects in the file path, as PROGRAM prints them."""
    objects = [line for line in read_text(path).split('\n') if line.strip()]
    if not objects:
        raise ElfError(f'{path}: names no object file: write the objects of the image into it, one per line')
    try:
        r = subprocess.run([program, *objects], capture_output=True, text=True, errors='replace')
    except OSError as e:
        raise ElfError(f'--nm {program}: {e.strerror}: give the gcc-nm of the compiler') from None
    if r.returncode:
        raise ElfError(f'{path}: {(r.stderr.strip() or f"{program} failed").splitlines()[0]}')
    one, out, headers = objects[0], [], {f'{name}:': name for name in objects}
    for line in r.stdout.split('\n'):
        m = re.fullmatch(r'(?:[0-9a-fA-F]+| +) ([A-Za-z?-]) (\S.*)', line)
        if line in headers:
            one = headers[line]
        elif m:
            out.append((one, m.group(1), m.group(2)))
    if any(name.startswith('__gnu_lto_') for _, _, name in out):
        # without the plugin an LTO object shows nothing but this marker, and the check would find nothing
        # 플러그인이 없으면 LTO 오브젝트에는 이 표시만 보여 검사에서 아무것도 찾지 못한다.
        raise ElfError(f'--nm {program}: cannot read objects built with LTO: give the gcc-nm of the compiler')
    return out


def lint_weak(elf, symbols):
    """GNU ld drops an undefined weak symbol from the ELF and turns the call into a branch over it: only the objects
    tell.  A symbol of the linker script or of an archive is defined in the ELF; a local one satisfies nobody."""
    defined = {y.name for y in elf.symbols if y.shndx and y.bind}
    defined |= {name for _, letter, name in symbols if letter in 'uiVW' or (letter.isupper() and letter != 'U')}
    return [f'undefined weak symbol {name} in {one}: the call does nothing or jumps to address 0; define it or drop the call'
            for one, letter, name in symbols if letter in 'wv' and name not in defined]


# Function: (class of the drivers that may call it, or the function whose object may; what everybody else does). They are in no header for
# applications, or for the drivers alone, and in no export table; an application of this image could still write the prototype by hand.
# 함수별로 호출을 허용할 드라이버 종류나 오브젝트에서 호출할 수 있는 함수 이름, 그 밖의 호출자가 할 일을 정한다. 앱 헤더와
# 드라이버 전용 헤더, 내보내기 테이블에는 없지만 이 이미지의 앱이 직접 원형을 쓸 수 있다.
DOORS = {'kw_spi_mem_owner': ('flash', 'a flash is reached with the functions of kw/drivers/flash.h'),
         'kw_spi_flash_life': ('flash', 'the driver core starts and stops a flash (kw_pm_suspend(), kw_pm_resume())'),
         'kw_spi_pass': ('spi', 'the bus is used with the functions of kw/drivers/spi.h'),
         **{f'kw_spi_dma_{f}': ('spi', 'the bus is used with the functions of kw/drivers/spi.h') for f in ('init', 'exit', 'begin', 'end')},
         'kw_dma_start_owner': ('kw_spi_dma_begin', 'a transfer is started with kw_dma_start()'),
         'kw_dma_issue_cold': ('dma', 'a transfer is started with kw_dma_start()'),
         'kw_dma_no_slot': ('dma', 'a transfer is ended with kw_dma_stop()'),
         'kw_dma_life': ('dma', 'the driver core starts and stops a DMA controller (kw_pm_suspend(), kw_pm_resume())')}


def defined_alone(symbols):
    """{object: names that it defines and no other object can define, too}: the linker lets a weak or common definition stand beside
    another one, so that proves nothing."""
    has = {}
    for one, letter, name in symbols:
        if letter.isupper() and letter not in 'UWVC':
            has.setdefault(one, set()).add(name)
    return has


def lint_doors(elf, symbols, path):
    """Undefined references to a function of DOORS from an object that has no driver object (kw_drv_<name>) of the class, and
    second names that the link has given to such a function (--defsym)."""
    try:
        devices = json.loads(read_text(path))['devices']
        may = {who: {'kw_drv_' + d['driver'] for d in devices if d['class'] == who and not d['loadable']} or {who} for who, _ in DOORS.values()}
    except (ValueError, KeyError, TypeError) as e:
        raise ElfError(f'{path}: not the devicetree_generated.json of an image: {e}') from None
    has = defined_alone(symbols)
    places = {y.value & ~1: y.name for y in elf.symbols if y.shndx and y.type == STT_FUNC and y.name in DOORS}

    def only(who):
        return f'the object of {who}()' if who.startswith('kw_') else f'the source of a driver of class "{who}" with its kw_drv_ object'
    return [f'{one} calls {name}(), which only {only(DOORS[name][0])} may: {DOORS[name][1]}'
            for one, letter, name in symbols if letter in 'Uw' and name in DOORS and name not in has.get(one, ()) and
            not has.get(one, set()) & may[DOORS[name][0]]] + \
           [f'{y.name} is another name of {places[y.value & ~1]}(): {DOORS[places[y.value & ~1]][1]}'
            for y in elf.symbols if y.shndx and y.type == STT_FUNC and y.value & ~1 in places and y.name not in DOORS]


def lint_tables(symbols, path):
    """Undefined references to the operations of a driver by name (<driver>_api, kw_drv_<driver>, <driver>_hw_init), from which
    somebody could call them past the checks of the class core: for the drivers that stand between an application and a flash, and for
    those of the DMA controllers if something is closed to DMA. The generated device objects name the two tables."""
    try:
        facts = json.loads(read_text(path))
        classes = (('spi', 'flash') if facts['spi_flash_cs'] else ()) + (('dma',) if facts['dma_closed'] else ())
        drivers = {d['driver']: d['class'] for d in facts['devices'] if d['class'] in classes and not d['loadable']}
    except (ValueError, KeyError, TypeError) as e:
        raise ElfError(f'{path}: not the devicetree_generated.json of an image: {e}') from None
    has = defined_alone(symbols)
    names = {name: (driver, table) for driver in drivers for name, table in
             ((f'{driver}_api', 1), (f'kw_drv_{driver}', 1), (f'{driver}_hw_init', 0))}
    return [f'{one} uses {name} of a driver of class "{drivers[names[name][0]]}": its functions are for the class core and the driver core, '
            f'which check first: kw/drivers/{drivers[names[name][0]]}.h'
            for one, letter, name in symbols if letter in 'Uw' and name in names and f'kw_drv_{names[name][0]}' not in has.get(one, ()) and
            not (names[name][1] and 'kw_devices' in has.get(one, ()))]


def lint_strangers(path, objects):
    """Files that the link has loaded and that are not in the list of objects: none of them may name a function of DOORS. Paths of
    the map are relative to the directory of the link, which is that of this program."""
    # A memory region may have the name LOAD: more than one space behind it.
    # 메모리 영역 이름도 LOAD일 수 있다. 그 뒤에는 공백이 두 칸 이상이다.
    known = {os.path.realpath(line) for line in read_text(objects).split('\n') if line.strip()}
    files = [m[1] for m in re.finditer(r'^LOAD (\S.*)$', read_text(path), re.M) if m[1] != 'linker stubs']
    if not known & {os.path.realpath(f) for f in files}:
        raise ElfError(f'{path}: the link has loaded no object of {objects}: give the map of this image (-Wl,-Map) and run in the directory of the link')
    out = []
    for name in dict.fromkeys(f for f in files if os.path.realpath(f) not in known):
        if re.search(r'\.(ltrans[0-9]*\.ltrans|debug\.temp|lto)\.o$', name):
            continue                                    # what LTO has made of the objects themselves, most often gone behind the link
                                                        # LTO가 오브젝트 자체를 변환한 결과로, 대부분 링크 후 사라진다.
        with open(name, 'rb') as f:
            data = f.read()
        out += [f'{name} names {door}(), and it is not an object of this image: {text}' for door, (_, text) in DOORS.items() if door.encode() in data]
    return out


# The sources of the eMMC stack that stand in every image with an eMMC, and a function that only they can define: the linker allows
# one definition that is neither weak nor common. A source without its function, because of an option, uses nothing of the others either.
# eMMC가 있는 모든 이미지에 들어가는 eMMC 스택 소스와 해당 소스만 정의할 수 있는 함수다. 링커는 weak도 common도 아닌 정의를 하나만
# 허용한다. 옵션 때문에 함수가 빠진 소스는 다른 소스의 함수도 쓰지 않는다.
EMMC_HEADER = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'include', 'kw', 'emmc.h')
EMMC_ANCHORS = {'mmc_core.c': 'kw_mmc_owner_request', 'kw_emmc.c': 'kw_emmc_attach', 'kw_emmc_storage.c': 'kw_emmc_read',
                'kw_emmc_erase.c': 'kw_emmc_erase'}


def lint_emmc(symbols, path, header):
    """The objects of the eMMC stack are a closed group (drivers/mmc/mmc_owner.h): the others may use what the public header declares,
    and nothing else that the group defines. That also sees a prototype that somebody has written by hand. A path alone does not make an
    object one of the group: an application may have a drivers/mmc/mmc_core.c of its own."""
    try:
        facts = json.loads(read_text(path))
        sources, drivers = facts['mmc_sources'], {'kw_drv_' + h['driver'] for h in facts['mmc_hosts']}
    except (ValueError, KeyError, TypeError) as e:
        raise ElfError(f'{path}: not the devicetree_generated.json of an image: {e}') from None
    if not sources:
        return []
    public = set(re.findall(r'\b(kw_emmc_\w+)\s*\(', re.sub(r'/\*.*?\*/', ' ', read_text(header), flags=re.S)))
    has, sole, group = {}, {}, set()                        # what each object defines; what of it no other object can define, too
                                                            # 각 오브젝트가 정의하는 항목과 그중 다른 오브젝트가 중복 정의할 수
                                                            # 없는 항목
    for one, letter, name in symbols:
        defined, alone = has.setdefault(one, set()), sole.setdefault(one, set())
        if letter.isupper() and letter != 'U' or letter in 'ui':
            defined.add(name)
            if letter not in 'WVCu':
                alone.add(name)
    places = {one: re.sub(r'\.(o|obj)$', '', one.replace(os.sep, '/')) for one in has}
    for source in sources:
        base = source.rpartition('/')[2]
        # Not by the path: the build tool may have shortened that to a number.
        # 빌드 도구가 경로를 숫자로 줄였을 수 있어 경로로 식별하지 않는다.
        sure = {one for one, place in places.items() if place.rpartition('/')[2] == base and
                (EMMC_ANCHORS.get(base) in sole[one] or sole[one] & drivers)}
        if not sure and base not in EMMC_ANCHORS:           # one more source of a driver has nothing but its path
                                                            # 드라이버의 추가 소스 하나에는 경로만 있다.
            sure = {one for one, place in places.items() if place.endswith('/' + source.lstrip('/'))}
        group |= sure
    closed = {name: one for one in group for name in has[one] if name not in public}
    tables = {name for driver in drivers for name in (driver, driver[len('kw_drv_'):] + '_api')}       # what a device object points at
        # 장치 오브젝트가 가리키는 대상
    return [f'{one} uses {name}, which belongs to the eMMC stack ({closed[name].rpartition("/")[2]}): an eMMC is reached with the functions '
            f'of kw/emmc.h' for one, letter, name in symbols if letter in 'Uw' and name in closed and one not in group and
            not (name in tables and 'kw_devices' in sole[one])]


def lint(a):
    """The findings and the line of the report."""
    elf, out, summary = intact(a.elf, Elf, a.elf), [], f'{a.elf}: no instruction check for {a.cpu}'
    if a.isa != 'none':
        if elf.machine != EM_ARM:
            raise ElfError(f'{a.elf}: not an ARM file (e_machine {elf.machine}): --isa {a.isa} is for ARM images')
        found, count = lint_code(elf, a.isa, a.cpu)
        functions = sorted((y.value & ~1, y.name) for y in elf.symbols if y.type == STT_FUNC and y.shndx)
        addresses = [f[0] for f in functions]
        for at, text in found:
            i = bisect.bisect_right(addresses, at) - 1
            where = f' <{functions[i][1]}+{at - functions[i][0]:#x}>' if i >= 0 and elf.type != ET_REL else ''
            out.append(f'{at:#010x}{where}: {text}')
        want = [w for w in a.attrs.split(',') if w]
        if want:
            out += lint_attributes(elf, want)
        if a.vectors:
            out += intact(a.elf, lint_vectors, elf, a.vectors, a.isa, ipi_lines(a.facts))
        if a.thin:
            out += intact(a.elf, lint_thin, elf, a.thin)
        summary = f'{a.elf}: {count} instructions, all in {a.isa}' + (f'; attributes {a.attrs}' if want else '')
    if a.objects:
        symbols = object_symbols(a.objects, a.nm)
        out += lint_weak(elf, symbols)
        if a.devicetree:
            out += lint_doors(elf, symbols, a.devicetree)
            out += lint_tables(symbols, a.devicetree)
            out += lint_emmc(symbols, a.devicetree, EMMC_HEADER)
            if a.map:
                out += lint_strangers(a.map, a.objects)
    return out, summary


def main():
    p = argparse.ArgumentParser(prog='kwlint.py', description=__doc__.split('\n')[0])
    p.add_argument('elf')
    p.add_argument('--isa', required=True, choices=('v6m', 'v7m', 'v7m-fp', 'none'))
    p.add_argument('--cpu', required=True)
    p.add_argument('--attrs', default='')
    p.add_argument('--objects', metavar='LIST')
    p.add_argument('--nm', metavar='PROGRAM')
    p.add_argument('--vectors', metavar='SYMBOL')
    p.add_argument('--facts', metavar='FILE', help='devicetree_facts.h: the line of the inter-processor interrupt')
    p.add_argument('--devicetree', metavar='FILE', help='devicetree_generated.json: the drivers of the image')
    p.add_argument('--map', metavar='FILE', help='the link map: files that were linked beside the objects of LIST')
    p.add_argument('--thin', metavar='ALLOW')
    p.add_argument('--max', type=int, default=10)
    p.add_argument('-o', dest='output')
    a = p.parse_args()
    for item in filter(None, a.attrs.split(',')):
        if not re.fullmatch(r'[0-9]+=[0-9]+|![0-9]+', item):
            p.error(f'--attrs: "{item}" is neither TAG=VALUE nor !TAG')
    if bool(a.objects) != bool(a.nm):
        p.error('--objects and --nm belong together: the symbols of the objects are read with the gcc-nm of the compiler')
    if a.devicetree and not a.objects:
        p.error('--devicetree needs --objects: it is about the symbols of the objects')
    if a.map and not a.devicetree:
        p.error('--map needs --devicetree: it is about the same functions')
    try:
        remove_report(a.output)
        findings, summary = lint(a)
    except (ElfError, OSError) as e:
        print(f'kwlint: error: {e}', file=sys.stderr)
        return 2
    for line in findings[:a.max]:
        print(f'kwlint: {a.elf}: {line}', file=sys.stderr)
    if findings:
        print(f'kwlint: error: {a.elf}: {len(findings)} findings, {min(a.max, len(findings))} shown (--max)', file=sys.stderr)
        return 1
    if a.output:
        write_report(a.output, summary + '\n')
    return 0


if __name__ == '__main__':
    sys.exit(main())
