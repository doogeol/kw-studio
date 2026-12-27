#!/usr/bin/env python3
"""tracer.py on small pieces of code whose cycles, jumps, locks, masked stretches and reads can be counted by hand with the
instruction timing of the Cortex-M0 (Arm DDI 0432C, table 3-1). For the instructions that only a Cortex-M3 has the cycles
are left out: the manual gives ranges.

Exit status: 0 good, 1 bad, 77 the compiler is missing."""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', '..', '..', 'scripts')]
from kwemu import Machine                                                       # noqa: E402
from tracer import Tracer                                                       # noqa: E402

CC, LINE = 'arm-none-eabi-gcc', 3
# name: (code between .thumb_func labels, cycles, masked, jumps, locks, reads); the first instruction is a PUSH or not
CASES = {
    'direct': ('push {r4, lr}\n bl leaf\n pop {r4, pc}', 4 + 3, 0, 0, 0, 0),                # BL 4, BX 3
        # BL은 4, BX는 3이다.
    'by_pointer': ('push {r4, lr}\n ldr r3, =leaf\n blx r3\n pop {r4, pc}', 2 + 3 + 3, 0, 1, 0, 0),
    'no_frame': ('nop\n nop\n bx lr', 2, 0, 0, 0, 0),
    # a veneer that comes back through the stack: the BLX, and the POP that ends in the function instead of the caller
    # 스택을 통해 돌아오는 veneer다. BLX와 호출자 대신 함수로 향하는 POP을 센다.
    'veneer': ('push {r4, lr}\n bl stub\n pop {r4, pc}', 4 + 3 + 2 + 2 + 6 + 3, 0, 1, 0, 0),
    'tail_call': ('push {r4, lr}\n bl jumps_on\n pop {r4, pc}', 4 + 3 + 3, 0, 0, 0, 0),     # B: direct, and its BX returns to us
        # B는 직접 분기하며 그곳의 BX가 우리 쪽으로 돌아온다.
    'tail_pointer': ('push {r4, lr}\n bl jumps_by\n pop {r4, pc}', 4 + 2 + 3 + 3, 0, 1, 0, 0),
    'nested': ('push {r4, lr}\n bl outer\n pop {r4, pc}', 4 + 3 + (4 + 3) + 6, 0, 0, 0, 0),
    # two sections; the second one saves the mask inside the first one again, which is no section of its own
    # 구간이 두 개다. 두 번째는 첫 번째 안에서 마스크를 한 번 더 저장하는데, 이 저장은 별도 구간으로 세지 않는다.
    'locks': ('mrs r3, primask\n cpsid i\n nop\n msr primask, r3\n cpsid i\n mrs r2, primask\n cpsid i\n nop\n msr primask, r2\n'
              ' nop\n cpsie i\n bx lr', 4 + 1 + 1 + 4 + 1 + 4 + 1 + 1 + 4 + 1 + 1, 4 + 1 + 1 + 4 + 1 + 1, 0, 2, 0),
    'reads': ('ldr r1, =watched\n ldr r2, [r1, #0]\n ldrb r2, [r1, #5]\n ldr r2, [r1, #8]\n str r2, [r1, #4]\n ldmia r1!, {r2, r3}\n'
              ' bx lr', 2 + 2 + 2 + 2 + 2 + 3, 0, 0, 0, 4),
    # What the compiler makes of a jump farther than 2 KB, and of a switch, for a Cortex-M0.
    # Cortex-M0용 컴파일러가 2 KB보다 먼 점프와 switch에 생성하는 코드다.
    'far_jump': ('push {r4, lr}\n bl 1f\n nop\n1: nop\n pop {r4, pc}', 4 + 1, 0, 0, 0, 0),
    'switch': ('push {r4, lr}\n movs r0, #1\n bl __gnu_thumb1_case_uqi\n .byte 1, 2\n nop\n pop {r4, pc}',
               1 + 4 + 2 + 1 + 1 + 1 + 2 + 1 + 1 + 2 + 3, 0, 1, 0, 0),
    # A handler in the middle: 16 cycles of entry, its call and return, and one more jump than the interrupted code has.
    # 중간에 핸들러가 실행된다. 진입에 16사이클이 걸리고 호출과 반환이 있으며 중단된 코드보다 점프가 하나 더 많다.
    'interrupted': ('push {r4, lr}\n nop\n bl leaf\n pop {r4, pc}', 1 + 16 + (3 + 2 + 3 + 3 + 6) + 4 + 3, 0, 1, 0, 0),
}
# name: (code, None, None, jumps, locks, reads) for a Cortex-M3: other ways to return, to jump and to mask
CASES_V7M = {
    'wide_pop': ('push.w {r4, r8, lr}\n bl saves_many\n pop.w {r4, r8, pc}', None, None, 0, 0, 0),
    'load_return': ('push {r4, lr}\n bl loads_back\n pop {r4, pc}', None, None, 0, 0, 0),
    'table': ('push {r4, lr}\n movs r0, #1\n tbb [pc, r0]\n .byte 1, 1\n nop\n nop\n pop {r4, pc}', None, None, 1, 0, 0),
    'load_jump': ('push {r4, lr}\n bl jumps_far\n pop {r4, pc}', None, None, 1, 0, 0),
    'basepri': ('mrs r3, basepri\n movs r1, #0x20\n msr basepri_max, r1\n nop\n msr basepri, r3\n bx lr', None, None, 0, 1, 0),
    'wide_read': ('ldr r1, =watched\n ldrd r2, r3, [r1]\n ldr.w r2, [r1, #4]\n bx lr', None, None, 0, 0, 3),
}
HELPERS_V7M = '''
    .thumb_func
saves_many: push.w {r4-r6, r9-r11, lr}
    pop.w {r4-r6, r9-r11, pc}
    .thumb_func
loads_back: str lr, [sp, #-4]!
    ldr pc, [sp], #4
    .thumb_func
jumps_far: ldr.w pc, =leaf + 1
'''
HELPERS = '''
    .thumb_func
leaf: bx lr
    .thumb_func
stub: push {r0, r1}
    ldr r0, =leaf
    str r0, [sp, #4]
    pop {r0, pc}
    .thumb_func
jumps_on: b leaf
    .thumb_func
jumps_by: ldr r3, =leaf
    bx r3
    .thumb_func
outer: push {r4, lr}
    bl leaf
    pop {r4, pc}
    .thumb_func
    .global __gnu_thumb1_case_uqi
__gnu_thumb1_case_uqi: push {r1}
    mov r1, lr
    lsrs r1, r1, #1
    lsls r1, r1, #1
    ldrb r1, [r1, r0]
    lsls r1, r1, #1
    add lr, r1
    pop {r1}
    bx lr
    .size __gnu_thumb1_case_uqi, . - __gnu_thumb1_case_uqi
    .thumb_func
handler: push {r4, lr}
    ldr r3, =leaf
    blx r3
    pop {r4, pc}
'''


def run(cpu, cases, helpers):
    """The number of pieces with a wrong answer."""
    text = ['.syntax unified', f'.cpu {cpu}', '.thumb', '.text', '.word 0x20001000', '.word start + 1',
            *['.word 0'] * 14, *['.word handler + 1'] * 32, '.thumb_func', 'start: ldr r0, =0xE000E100', 'ldr r1, =0xFFFFFFFF', 'str r1, [r0]']
    for name in cases:
        text += [f'bl {name}']
    text += ['bkpt 0', helpers]
    for name, (code, *_) in cases.items():
        text += ['.thumb_func', f'{name}: {code}', f'.size {name}, . - {name}']
    text += ['.ltorg', '.data', '.balign 256', 'watched: .space 16', '']
    with tempfile.TemporaryDirectory(prefix='kwtrace-') as out:
        source, elf = os.path.join(out, 'a.S'), os.path.join(out, 'a.elf')
        with open(source, 'w', encoding='utf-8') as f:
            f.write('\n'.join(text))
        subprocess.run([CC, '-mcpu=' + cpu, '-mthumb', '-nostdlib', '-Wl,-Ttext=0', '-Wl,-Tdata=0x20000000', '-Wl,-e,0',
                        source, '-o', elf], check=True, timeout=60)
        m = Machine(cpu=cpu, schedule='cycles')
        m.map_rom(0, 0x1000)
        m.map_ram(0x20000000, 0x2000)
        image = m.load_elf(elf)
    m.reset()
    t = Tracer(m, lambda: 0)
    t.calls = {image.symbol(name) & ~1: name for name in cases}
    t.functions([(v & ~1, image.sizes[n], n) for n, v in image.symbols.items() if v & 1 and image.sizes[n]])
    t.watch(image.symbol('watched'), 8)
    t.on_start['interrupted'] = lambda: m.cores[0].set_pending(LINE) or 0
    m.on_bkpt = lambda cpu, n: m.stop('done') or True
    if m.run(10000) != 'done':
        print(f'{cpu}: the code has not come to its end')
        return 1
    bad = 0
    for name, (_, *want) in cases.items():
        r = t.results.get(name, {})
        have = [r.get(k) if w is not None else None for k, w in zip(('cycles', 'masked', 'jumps', 'locks', 'reads'), want)]
        if have != want:
            bad += 1
            print(f'FAILED {cpu} {name}: cycles, masked, jumps, locks, reads are {have}, expected {want}')
    print(f'{cpu}: {len(cases)} pieces of code, {bad} bad')
    return bad


def main():
    if not shutil.which(CC):
        print('no ' + CC)
        return 77
    bad = run('cortex-m0', CASES, HELPERS)
    exact = ('direct', 'far_jump', 'switch', 'veneer', 'tail_pointer', 'locks', 'reads', 'interrupted')
    bad += run('cortex-m3', {**{n: (CASES[n][0], None, None, *CASES[n][3:]) for n in exact}, **CASES_V7M}, HELPERS + HELPERS_V7M)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
