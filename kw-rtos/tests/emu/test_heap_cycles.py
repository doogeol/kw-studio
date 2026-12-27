#!/usr/bin/env python3
"""The heap (kernel/kw_heap.c) with both of its engines as Cortex-M3 and Cortex-M0 code on scripts/kwemu: how long interrupts
are masked, and the bytes of code.

  test_heap_cycles.py [--out DIR]

Measured: the clocks from the instruction that masks interrupts to the one that restores them, in kw_heap_alloc() and
kw_heap_free(), with zero wait states. Three loads: random use of 36 KB in 8 regions; a heap that is fragmented on purpose,
with n free blocks of 16 bytes at the lowest addresses that no request can use; and the most work that one free can have in
TLSF, a block between two free ones in the last region. And the calls that do more than one thing: an allocation that is
served by the last block that a failed search looks at, one with an alignment that cuts a block at both ends, and a change
of the size that joins and cuts, in the last region.

What must hold: with TLSF the time has an upper bound, the same whatever n is; with the list it grows with n (else the load
does not show what it is for). The bounds and the bytes are those of LIMITS.

Exit status: 0 good, 1 bad, 77 no arm-none-eabi-gcc."""
import argparse
import os
import random
import shutil
import signal
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
from kwemu import Machine                                                       # noqa: E402

ARM_CC = 'arm-none-eabi-gcc'
CFLAGS = ('-mthumb -std=c11 -ffreestanding -fno-common -ffunction-sections -fdata-sections -Wall -Wextra -Werror -Wshadow '
          '-Wstrict-prototypes -DKW_CFG_NUM_CORES=1 -DKW_CFG_DRIVER_MODEL=0').split()
RAM, HEAP = 0x20000000, 0x20000400
SCRATCH = 0x2001F000                                            # behind every heap
                                                                # 각 힙의 뒤쪽
REGIONS = ((0, 8192), (256, 1024), (0, 512), (64, 96), (128, 20000), (0, 2048), (40, 256), (16, 4096))     # gap in front, bytes
    # 앞쪽 간격(바이트)
# (CPU, engine): clocks at most with interrupts masked in an allocation and in a free, bytes of code of kw_heap_init(),
# kw_heap_alloc() and kw_heap_free() with everything that they call. The list has no bound for the clocks.
# (CPU, 구현)별로 할당과 해제 시 인터럽트를 마스킹한 최대 클록 수, kw_heap_init(), kw_heap_alloc(), kw_heap_free() 및 이들이
# 호출하는 모든 함수의 코드 바이트 수를 둔다. 리스트 방식에는 클록 수 한도가 없다.
LIMITS = {('cortex-m3', 'TLSF'): (460, 640, 1700), ('cortex-m0', 'TLSF'): (720, 900, 1900),
          ('cortex-m3', 'list'): (None, None, 800), ('cortex-m0', 'list'): (None, None, 810)}
# CPU: clocks at most with interrupts masked in each of the calls of rare() with TLSF.
# CPU별로 TLSF를 써서 rare()의 각 호출에서 인터럽트를 마스킹한 최대 클록 수를 둔다.
RARE = {'cortex-m3': 690, 'cortex-m0': 1100}
# What the heap calls of the kernel. The lock is that of one core: it only masks interrupts, inside the calls.
# 힙이 호출하는 커널 기능이다. 단일 코어 잠금이라 호출 안에서 인터럽트만 마스킹한다.
REST = '''
#include "kw_internal.h"
struct kw_cpu kw_cpus[1];
kw_thread_t *kw_cur_up;
kw_heap_t heap;
uint32_t fatal;
void kw_fatal_hook(int code, kw_thread_t *t) { (void)t; fatal = (uint32_t)code; }
kw_key_t kw_lock(void) { return 0; }
void kw_unlock(kw_key_t key) { (void)key; }
kw_tick_t kw_now_locked(void) { return 0; }
void kw_unblock(kw_thread_t *t, int r) { (void)t; (void)r; }
void kw_wait_prepare_abs(kw_list_t *q, int timed, kw_tick_t at) { (void)q; (void)timed; (void)at; }
int kw_wait_commit(kw_key_t key) { (void)key; return 0; }
void *memcpy(void *d, const void *s, size_t n) { uint8_t *a = d; const uint8_t *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, size_t n) { uint8_t *a = d; while (n--) *a++ = (uint8_t)c; return d; }
'''


def must(command):
    with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, start_new_session=True) as child:
        try:
            text, _ = child.communicate(timeout=600)
        except subprocess.TimeoutExpired:
            os.killpg(child.pid, signal.SIGKILL)        # the compiler has children
                                                        # 컴파일러에 자식 프로세스가 있다.
            raise
    if child.returncode:
        raise SystemExit(' '.join(command) + '\n' + text)
    return text


def build(out, cpu, engine, optimize):
    """-> (ELF file, bytes of code of the three functions with what they call)"""
    rest = os.path.join(out, 'rest.c')
    with open(rest, 'w', encoding='utf-8') as f:
        f.write(REST)
    flags = [ARM_CC, '-mcpu=' + cpu, optimize, *CFLAGS, f'-DKW_CFG_HEAP_TLSF={int(engine == "TLSF")}',
             *('-I' + os.path.join(ROOT, d) for d in ('third_party/tlsf/libc', 'include', 'arch/arm/include', 'kernel', 'soc/kwref_arm'))]
    name = os.path.join(out, f'{cpu}-{engine}{optimize}')
    must([*flags, '-c', os.path.join(ROOT, 'kernel', 'kw_heap.c'), '-o', name + '.o'])
    must([*flags, '-c', rest, '-o', name + '-rest.o'])
    link = [ARM_CC, '-mcpu=' + cpu, '-mthumb', '-nostdlib', '-Wl,--gc-sections,-Ttext=0,-Tbss=0x20000000,-e,kw_heap_init',
            *(f'-Wl,-u,{f}' for f in ('kw_heap_alloc', 'kw_heap_free'))]

    def text(elf):
        return int(must(['arm-none-eabi-size', elf]).splitlines()[1].split()[0])
    must([*link, '-Wl,-u,kw_heap_add,-u,kw_heap_info,-u,kw_heap_alloc_aligned,-u,kw_heap_resize,-u,heap,-u,fatal', name + '.o', name + '-rest.o', '-lgcc', '-o', name + '.elf'])
    # Alone, with addresses in place of what the kernel has.
    # 단독으로 사용하며 커널이 제공하는 항목은 주소로 대신한다.
    calls = [w[1] for w in (x.split() for x in must(['arm-none-eabi-nm', '-u', name + '.o']).splitlines()) if not w[1].startswith('__')]
    must([*link, *(f'-Wl,--defsym={c}=0x100' for c in calls), name + '.o', '-lgcc', '-o', name + '-alone.elf'])
    return name + '.elf', text(name + '-alone.elf')


class Code:
    def __init__(self, elf, cpu):
        self.m = Machine(schedule='cycles', cpu=cpu if cpu == 'cortex-m3' else None)
        self.m.map_rom(0, 0x4000)
        self.m.map_ram(RAM, 0x20000, fill=0xA5)
        self.m.write_bytes(RAM, bytes(0x200))                    # .bss
            # .bss 영역
        self.elf, self.core = self.m.load_elf(elf), self.m.cores[0]
        self.core.sp = RAM + 0x400
        self.heap = self.elf.symbol('heap')
        self.m.trace = self.hook
        self.at = self.clocks = self.masked = 0
        self.last = HEAP

    def hook(self, *_):
        if self.core.primask != self.masked:
            self.masked = self.core.primask
            if self.masked:
                self.at = self.m.steps
            else:
                self.clocks = self.m.steps - self.at

    def call(self, name, *args):
        self.clocks = 0
        r = self.core.call(self.elf.symbol(name), self.heap, *args, max_steps=2000000)
        assert self.clocks or name == 'kw_heap_init'            # which has no other core to fear
                                                                # 다른 코어를 신경 쓸 필요가 없다.
        return r, self.clocks

    def fresh(self, regions):
        assert self.call('kw_heap_init', 0, 0)[0] == 0
        at = HEAP
        for gap, size in regions:
            at += gap
            r, self.added = self.call('kw_heap_add', at, size)
            assert r == 0
            self.last = at
            at += size

    def alloc(self, size):
        return self.call('kw_heap_alloc', size, 0)

    def free(self, p):
        clocks = self.call('kw_heap_free', p)[1]
        assert self.m.read32(self.elf.symbol('fatal')) == 0
        return clocks


def at_random(code):
    """[clocks of the allocations], [clocks of the frees]"""
    rand, slots, a, f = random.Random(4711), {}, [], []
    code.fresh(REGIONS)
    for _ in range(1400):
        s = rand.randrange(256)
        if s in slots:
            f.append(code.free(slots.pop(s)))
        else:
            p, clocks = code.alloc(rand.choice((rand.randint(1, 64), rand.randint(1, 400), rand.randint(1, 64), rand.randint(1, 3000))))
            a.append(clocks)
            if p:
                slots[s] = p
    return a, f


def fragmented(code, n):
    """Clocks of an allocation behind n free blocks that are too small, and of the free of that block."""
    code.fresh(((0, 56 * 1024),))
    small = []
    for _ in range(n):
        small.append(code.alloc(8)[0])
        assert code.alloc(8)[0]
    for p in small:
        code.free(p)
    p, clocks = code.alloc(100)
    assert p
    return clocks, code.free(p)


def between(code):
    """Clocks of the free of a block between two free ones, in the last of 8 regions."""
    code.fresh(REGIONS)
    while (p := code.alloc(64)[0]) < code.last:
        assert p
    row = [code.alloc(n)[0] for n in (200, 200, 1000, 200)]
    assert all(row) and sorted(row) == row
    code.free(row[0])
    code.free(row[2])
    return code.free(row[1])


def rare(code):
    """{call: clocks}: the most work that each of the other calls can have in TLSF."""
    result = {}
    # A request of 1,100 bytes: nothing in a higher class, and of its own class only the fourth block is large enough.
    # 1,100바이트를 요청한다. 상위 클래스에 블록이 없고 해당 클래스에서도 네 번째 블록만 충분히 크다.
    code.fresh(((0, 8192),))
    row = []
    for n in (1140, 1028, 1028, 1028):
        row.append(code.alloc(n)[0])
        assert code.alloc(8)[0]
    for n in (1000, 100, 8):
        while code.alloc(n)[0]:
            pass
    for p in row:
        code.free(p)
    p, result['alloc, fourth block'] = code.alloc(1100)
    assert p == row[0]
    assert code.alloc(1141)[0] == 0
    # The others in the last of 8 regions.
    # 나머지는 8개 영역 중 마지막 영역에 있다.
    code.fresh(REGIONS)
    while (p := code.alloc(64)[0]) < code.last:
        assert p
    row = [code.alloc(n)[0] for n in (200, 300, 200)]
    assert row[0] > code.last and sorted(row) == row
    code.free(row[1])
    r, result['resize, grow'] = code.call('kw_heap_resize', row[0], 300, SCRATCH)
    assert r == 0
    r, result['resize, shrink'] = code.call('kw_heap_resize', row[0], 40, SCRATCH)
    assert r == 0
    p, result['aligned'] = code.call('kw_heap_alloc_aligned', 512, 100)
    assert p and p % 512 == 0
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--out')
    args = parser.parse_args()
    if not shutil.which(ARM_CC):
        print('no ' + ARM_CC)
        return 77
    out = args.out or tempfile.mkdtemp(prefix='kwheap-')
    os.makedirs(out, exist_ok=True)
    wrong = []
    steps = (0, 50, 200, 800)
    for cpu in ('cortex-m3', 'cortex-m0'):
        print(f'{cpu}: clocks with interrupts masked, best / mean / worst; code of init, alloc, free')
        for engine, optimize in (('list', '-Os'), ('TLSF', '-Os'), ('TLSF', '-O2')):
            elf, size = build(out, cpu, engine, optimize)
            code = Code(elf, cpu)
            a, f = at_random(code)
            rows = [fragmented(code, n) for n in steps]
            most = between(code)
            print(f'  {engine} {optimize}: {size} bytes')
            for what, v in (('alloc', a), ('free', f)):
                print(f'    random {what:5}  {min(v):5} / {sum(v) / len(v):6.0f} / {max(v):5}   ({len(v)} calls)')
            for i, what in enumerate(('alloc', 'free')):
                print(f'    {what} with {", ".join(map(str, steps))} free blocks in front: {", ".join(str(r[i]) for r in rows)}')
            print(f'    free between two free blocks, last of 8 regions: {most}')
            if engine == 'TLSF':
                others = rare(code)
                print('    ' + '; '.join(f'{what}: {clocks}' for what, clocks in others.items()))
                wrong += [f'{cpu} TLSF {optimize} {what}: {clocks} clocks, at most {RARE[cpu]}'
                          for what, clocks in others.items() if clocks > RARE[cpu]]
            code.fresh(REGIONS[:1])
            print(f'    kw_heap_add() of the first region: {code.added}')
            top_a, top_f, top_size = LIMITS[cpu, engine]
            if optimize == '-Os' and size > top_size:
                wrong.append(f'{cpu} {engine}: {size} bytes of code, at most {top_size}')
            for i, (what, v) in enumerate((('alloc', a), ('free', f + [most]))):
                far = [r[i] for r in rows]
                if engine == 'list':
                    if far[3] < 10 * far[0] or far[3] - far[2] < 2 * (far[2] - far[1]):
                        wrong.append(f'{cpu} list {what}: {far} does not grow with the free blocks: the load shows nothing')
                elif max(v + far) > (top_a, top_f)[i]:
                    wrong.append(f'{cpu} TLSF {optimize} {what}: {max(v + far)} clocks, at most {(top_a, top_f)[i]}')
                elif len(set(far[1:])) != 1:
                    wrong.append(f'{cpu} TLSF {optimize} {what}: {far} depends on the number of free blocks')
    if not args.out:
        shutil.rmtree(out)
    for line in wrong:
        print('FAILED ' + line)
    print('ok' if not wrong else f'{len(wrong)} failed')
    return 1 if wrong else 0


if __name__ == '__main__':
    sys.exit(main())
