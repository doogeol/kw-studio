"""Results, NZCV and condition codes against the CPU of this computer (needs a 64-bit Arm host).

This reference does not depend on anybody's reading of the manual: hostflags.c executes the A64 instructions with the
same definition.  Instructions that keep C and V (logical operations, MULS) are checked for that, too.
"""
import os
import platform
import random
import struct
import subprocess

from .world import BOUNDARY, Machine, Report, harness

HERE = os.path.dirname(os.path.abspath(__file__))
#        name     encoding    flags: 'NZCV' all from the host, 'NZ' keep C and V, 'shift' count < 32 and N, Z only, '' none
# 이름, 인코딩, 플래그 순이다. 'NZCV'는 모두 호스트 값을 쓰고 'NZ'는 C와 V를 유지한다. 'shift'는 이동량이 32 미만이며 N, Z만
# 확인하고 빈 문자열이면 플래그를 확인하지 않는다.
OPS = (("adds", 0x1888, 'NZCV'), ("subs", 0x1A88, 'NZCV'), ("adcs", 0x4151, 'NZCV'), ("sbcs", 0x4191, 'NZCV'),
       ("rsbs", 0x4250, 'NZCV'), ("muls", 0x4351, 'NZ'), ("ands", 0x4011, 'NZ'), ("orrs", 0x4311, 'NZ'),
       ("eors", 0x4051, 'NZ'), ("bics", 0x4391, 'NZ'), ("mvns", 0x43D0, 'NZ'), ("lsls", 0x4091, 'shift'),
       ("lsrs", 0x40D1, 'shift'), ("asrs", 0x4111, 'shift'), ("rors", 0x41D1, 'shift'), ("sxth", 0xB210, ''),
       ("sxtb", 0xB250, ''), ("uxth", 0xB290, ''), ("uxtb", 0xB2D0, ''), ("rev", 0xBA10, ''), ("rev16", 0xBA50, ''),
       ("revsh", 0xBAD0, ''))
COMPARES = {"adds": ("cmn", 0x42D1), "subs": ("cmp", 0x4291), "ands": ("tst", 0x4211)}      # same flags, no result
    # 플래그는 같고 결과는 없다.
CONDITIONS = "eq ne cs cc mi pl vs vc hi ls ge lt gt le".split()


def run(out, quick, seed=1):
    report = Report("results, NZCV and conditions against the host CPU")
    if platform.machine() not in ('arm64', 'aarch64'):
        report.skip("needs a 64-bit Arm host")
        return [report]
    exe = os.path.join(out, 'hostflags')
    harness.tool(harness.HOST_CC, '-O1', '-o', exe, os.path.join(HERE, 'hostflags.c'))
    rng = random.Random(seed)
    records = [(a, b, c) for a in BOUNDARY for b in BOUNDARY for c in (0, 1)]
    for _ in range(4000 if quick else 40000):
        a = rng.getrandbits(32)
        records.append((a, rng.choice((rng.getrandbits(32), rng.randrange(32), a, a ^ 0xFFFFFFFF, -a % 2 ** 32)), rng.getrandbits(1)))
    data = subprocess.run([exe], input=b''.join(struct.pack('<3I', *r) for r in records), capture_output=True, check=True).stdout
    words = struct.unpack(f'<{len(data) // 4}I', data)
    code = [op[1] for op in OPS] + [encoding for _, encoding in COMPARES.values()] + \
           [0xD000 | cond << 8 | 0x10 for cond in range(14)]
    machine = Machine()
    machine.map_rom(0, struct.pack(f'<{len(code)}H', *code).ljust(256, b'\0'))
    cpu = machine.cores[0]

    def execute(index, a, b, nzcv):
        """r0 (the result register when it is not r1), r1 = a, r2 = b."""
        cpu.regs[:3], cpu.xpsr, cpu.pc = (0x5EED, a, b), nzcv << 28 | 1 << 24, 2 * index
        machine.step()
        return cpu.regs[:3], cpu.xpsr >> 28

    for number, (a, b, carry) in enumerate(records):
        nzcv = carry << 1 | number & 0b1101                               # the other flags must not matter
            # 나머지 플래그는 영향을 주면 안 된다.
        for i, (name, encoding, kind) in enumerate(OPS):
            at = 2 * (number * len(OPS) + i)
            result, flags = words[at], words[at + 1]
            if kind == 'shift' and b % 256 >= 32:
                continue
            expected = [0x5EED, a, b]
            expected[encoding & 7] = result                               # r0 or, for two-operand forms, r1
                # r0을 쓰며 피연산자가 두 개인 형식은 r1을 쓴다.
            if kind != 'NZCV':
                flags = nzcv if not kind else (result >> 31) << 3 | (result == 0) << 2 | nzcv & 3
            got, got_flags = execute(i, a, b, nzcv)
            report.checks += 1
            if kind == 'shift':
                got_flags, flags = got_flags & 0b1101, flags & 0b1101     # the host does not tell the carry
                    # 호스트가 캐리를 알려 주지 않는다.
            if got != expected or got_flags != flags:
                report.mismatch(name, f"a = {a:#x}, b = {b:#x}, NZCV = {nzcv:04b}: {got} {got_flags:04b}, host {expected} {flags:04b}")
            if name in COMPARES:
                compare, _ = COMPARES[name]
                got, got_flags = execute(len(OPS) + list(COMPARES).index(name), a, b, nzcv)
                report.checks += 1
                if got != [0x5EED, a, b] or got_flags != flags:
                    report.mismatch(compare, f"a = {a:#x}, b = {b:#x}: {got_flags:04b}, host {flags:04b}")
    table = words[2 * len(records) * len(OPS):]
    for nzcv in range(16):
        for cond in range(14):
            index = len(OPS) + len(COMPARES) + cond
            execute(index, 0, 0, nzcv)
            report.checks += 1
            if (cpu.pc != 2 * index + 2) != table[nzcv * 14 + cond]:
                report.mismatch(f"b{CONDITIONS[cond]}", f"NZCV = {nzcv:04b}: host says {table[nzcv * 14 + cond]}")
    return [report]
