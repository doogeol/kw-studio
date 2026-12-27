#!/usr/bin/env python3
"""The cache operations of a Cortex-M7 (arch/arm/kw_arm_cache.c) against a model of its data cache, and kw_arch_reset().

  test_arm_cache.py [--out DIR]

scripts/kwemu has no Cortex-M7, but the file is plain C: it runs here as Cortex-M0 code whose cache registers are at the
address of a model. The model knows which lines are changed and not in memory yet. What only a chip can show stays open:
that the real cache does the same. The reset itself is checked in the object code of every CPU kind.

The negative controls look for a line that a wrong loop leaves out. Exit status: 0 good, 1 bad, 77 no compiler."""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path[:0] = [os.path.join(ROOT, 'scripts'), os.path.join(ROOT, 'tests', 'devicetree')]
import dt_run                                                                   # noqa: E402
from kwemu import Machine                                                       # noqa: E402

ARM_CC = 'arm-none-eabi-gcc'
FLAGS = '-mthumb -Os -std=c11 -ffreestanding -ffunction-sections -Wall -Wextra -Werror -Wundef'.split()
SYSTEM, MODEL = 0xE000E000, 0x40100000                                          # the system control space and its stand-in
    # 시스템 제어 공간과 그 대역
CCR, CCSIDR, CSSELR, DCISW, DCCMVAC, DCCSW = 0xD14, 0xD80, 0xD84, 0xF60, 0xF68, 0xF6C
ICIALLU, ICIMVAU, DCIMVAC, DCCMVAU = 0xF50, 0xF58, 0xF5C, 0xF64
IC, DC = 1 << 17, 1 << 16                                                       # in CCR
    # CCR 안의 값
RAM, SP = 0x20000000, 0x20001000

# The registers are ordinary words elsewhere. kw_internal.h and the options are those of an M7, which this compiler run is not.
# 레지스터 대신 다른 곳의 일반 워드를 쓴다. 이번 컴파일은 M7 대상이 아니지만 kw_internal.h와 옵션은 M7용이다.
WRAPPER = '''#include <stdint.h>
#include <stddef.h>
#define KW_INTERNAL_H
#define KW_CFG_ARM_CACHE 1
#define KW_CFG_ARM_DCACHE 1
#define KW_CFG_ARM_ICACHE 1
#define KW_CFG_NUM_CORES 1
#include "kw_arm_scs.h"
#undef KW_SCS
#define KW_SCS(addr) (*(volatile uint32_t *)((addr) - 0x%xu + 0x%xu))
void kw_arm_dcache_clean_all(void);
void kw_arch_dcache_clean(const void *addr, uint32_t len);
void kw_arch_dcache_invalidate(void *addr, uint32_t len);
void kw_arch_code_sync(const void *addr, uint32_t len);
void kw_arm_cache_init(void);
#include "%s"
''' % (SYSTEM, MODEL, '%s')
RESET = '#include <kw/kw_arch.h>\nvoid reset(void);\nvoid reset(void) { kw_arch_reset(); }\n'


class Cache:
    """A data cache of `size` bytes with four ways of 32-byte lines, every line changed."""

    def __init__(self, machine, size):
        self.sets, self.selected, self.on = size // 128, None, False
        self.dirty = {(s, w) for s in range(self.sets) for w in range(4)}
        self.log, self.ccr, self.code_stale = [], 0, True
        machine.map_mmio(MODEL, 0x1000, self.read, self.write)

    def read(self, addr, size, core):
        at = addr - MODEL
        if at == CCR:
            return self.ccr
        if at == CCSIDR:
            assert self.selected == 0, 'CCSIDR was read before CSSELR has selected the data cache'
            return (self.sets - 1) << 13 | 3 << 3 | 1                           # line size 1: 8 words
                # 라인 크기 1은 8워드다.
        return 0

    def write(self, addr, size, value, core):
        at = addr - MODEL
        if at == CSSELR:
            self.selected = value
        elif at in (DCCSW, DCISW):
            assert value & 0x3FFFFFFF & ~((self.sets - 1) << 5) == 0, f'no such set: {value:#x}'
            line = (value >> 5) % self.sets, value >> 30
            self.log.append((at, line))
            assert not (at == DCISW and self.on), 'changed lines are thrown away'
            self.dirty.discard(line)
        elif at in (DCCMVAC, DCIMVAC, DCCMVAU, ICIMVAU):
            self.log.append((at, value))
        elif at == ICIALLU:
            self.code_stale = False
        elif at == CCR:
            assert not value & DC or not self.dirty, 'the data cache is switched on with random contents'
            assert not value & IC or not self.code_stale, 'the instruction cache is switched on with random contents'
            self.ccr, self.on = value, bool(value & DC)
        else:
            raise AssertionError(f'write of {value:#x} to the unknown register {at:#x}')


def compile_source(out, name, text, *flags):
    path = os.path.join(out, name)
    with open(path + '.c', 'w', encoding='utf-8') as f:
        f.write(text)
    dt_run.must([ARM_CC, *FLAGS, *flags, *(f'-I{os.path.join(ROOT, d)}' for d in (
        'include', 'arch/arm', 'arch/arm/include', 'kernel', 'soc/kwref_arm', 'lib/libc/include')), '-c', path + '.c', '-o', path + '.o'])
    return path + '.o'


def model(out, source):
    """Runs the operations on caches of three sizes; returns the problems."""
    problems = []
    o = compile_source(out, 'cache', WRAPPER % source, '-mcpu=cortex-m0')
    elf = os.path.join(out, 'cache.elf')
    dt_run.must([ARM_CC, '-mcpu=cortex-m0', '-mthumb', '-nostdlib', '-Wl,-Ttext=0x100,--entry=0', o, '-lgcc', '-o', elf])
    for size in (4096, 16384, 65536):
        def fresh():
            m = Machine()
            m.map_rom(0, 0x4000)
            m.map_ram(RAM, 0x1000, fill=0xA5)
            m.load_elf(elf)
            m.write32(0, SP)
            m.write32(4, m.elfs[0].symbol('kw_arm_dcache_clean_all') | 1)
            m.reset()
            return m, Cache(m, size)

        def call(m, name, *args):
            m.cores[0].call(m.elfs[0].symbol(name), *args, max_steps=200_000)
        try:
            m, cache = fresh()
            cache.on = True
            call(m, 'kw_arm_dcache_clean_all')
            if cache.dirty or len(cache.log) != cache.sets * 4 or {at for at, _ in cache.log} != {DCCSW}:
                problems.append(f'{size} bytes: {len(cache.dirty)} changed lines are left after {len(cache.log)} operations')
            m, cache = fresh()
            call(m, 'kw_arm_cache_init')
            if cache.ccr != IC | DC or len(cache.log) != cache.sets * 4 or {at for at, _ in cache.log} != {DCISW}:
                problems.append(f'{size} bytes: start: CCR {cache.ccr:#x}, {len(cache.log)} operations')
            m, cache = fresh()
            call(m, 'kw_arch_dcache_clean', RAM + 40, 32)
            if cache.log != [(DCCMVAC, RAM + 32), (DCCMVAC, RAM + 64)]:
                problems.append(f'clean of a range: {cache.log}')
            m, cache = fresh()
            call(m, 'kw_arch_dcache_invalidate', RAM + 64, 64)
            if cache.log != [(DCIMVAC, RAM + 64), (DCIMVAC, RAM + 96)]:
                problems.append(f'invalidate of a range: {cache.log}')
            m, cache = fresh()
            call(m, 'kw_arch_code_sync', RAM + 2, 40)       # memory first, then the instruction cache reads it again
                                                            # 먼저 메모리에 반영한 뒤 명령 캐시에서 다시 읽는다.
            if cache.log != [(DCCMVAU, RAM), (DCCMVAU, RAM + 32), (ICIMVAU, RAM), (ICIMVAU, RAM + 32)]:
                problems.append(f'new code: {cache.log}')
        except AssertionError as e:
            problems.append(f'{size} bytes: {e}')
    return problems


def reset_code(out, cpu, *options):
    """What kw_arch_reset() consists of, in order: 'cpsid', 'clean', 'dsb', 'request'."""
    o = compile_source(out, 'reset', RESET, f'-mcpu={cpu}', '-DKW_CFG_NUM_CORES=1', '-DKW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP',
                       '-include', 'kw/kw_config.h', *options)
    text = subprocess.run(['arm-none-eabi-objdump', '-dr', o], capture_output=True, text=True, check=True).stdout
    found = re.findall(r'\t(cpsid|dsb|str)\b|R_ARM_THM_(?:CALL|JUMP24)\t(kw_arm_dcache_clean_all)', text)
    return [{'str': 'request'}.get(a, a) or 'clean' for a, _ in found]


def main():
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    p.add_argument('--out')
    a = p.parse_args()
    if not shutil.which(ARM_CC):
        print(f'skipped: no {ARM_CC}')
        return 77
    with tempfile.TemporaryDirectory(prefix='cache-') as d:
        out = a.out or d
        os.makedirs(out, exist_ok=True)
        source = os.path.join(ROOT, 'arch', 'arm', 'kw_arm_cache.c')
        with open(source, encoding='utf-8') as f:
            good = f.read()
        problems = model(out, source)
        for old, new in (('(w << 30)', '(w << 29)'), ('s < sets', 's + 1u < sets'), ('w < ways', 'w + 2u < ways'),
                         ('every_line(&SCB_DCCSW)', 'every_line(&SCB_DCISW)'),
                         ('by_line(&SCB_DCIMVAC,', 'by_line(&SCB_DCCMVAC,'),
                         ('    by_line(&SCB_DCCMVAU, r->addr, r->len);', ''),
                         ('    by_line(&SCB_ICIMVAU, r->addr, r->len);', ''),
                         ('SCB_ICIALLU = 0;', ''), ('SCB_CCR |= 1u << 17;', ''), ('SCB_CCR |= 1u << 16;', '')):
            bad = os.path.join(out, 'defect.c')
            with open(bad, 'w', encoding='utf-8') as f:
                f.write(good.replace(old, new))
            if good.count(old) != 1 or not model(out, bad):
                problems.append(f'negative control: "{new}" is not noticed')
        plain = ['cpsid', 'dsb', 'request', 'dsb']
        m7 = ('-mfloat-abi=soft', '-DKW_CPU_KIND=0x06u', '-DKW_CFG_ARM_CACHE=1')
        for cpu, options, want in (
                ('cortex-m0', ('-DKW_CPU_KIND=0x01u',), plain), ('cortex-m3', ('-DKW_CPU_KIND=0x03u',), plain),
                ('cortex-m7', (*m7, '-DKW_CFG_ARM_DCACHE=0'), plain), ('cortex-m7', m7, ['cpsid', 'clean', *plain[1:]])):
            have = reset_code(out, cpu, *options)
            if have != want:
                problems.append(f'kw_arch_reset() {cpu} {" ".join(options)}: {have}')
    print('\n'.join(problems) or 'cache model: ok; negative controls: ok; reset: ok')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
