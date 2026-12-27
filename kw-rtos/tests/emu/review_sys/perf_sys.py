"""Speed of the simulator on different kinds of code and in every configuration.  300 000 instructions per second are
required, all cores together."""
import time

from . import common
from .common import RAM, Group

WORKLOADS = ('straight', 'crc32', 'memcpy_bytes', 'memcpy_words', 'poll')


def rate(elf_path, workload, ncores=1, steps=200000, repeat=3, **options):
    """Instructions per second of all cores together, the best of 'repeat' runs."""
    best, mode = 0, options.pop('mode', '')
    for _ in range(repeat):
        machine = common.Machine(ncores, **options)
        machine.map_rom(0, 0x8000)
        machine.map_ram(RAM, 0x1000)
        machine.map_mmio(0x40002000, 4, lambda addr, size, core: 0)
        elf = machine.load_elf(elf_path)
        machine.write32(4, elf.symbol("bench_" + workload))
        machine.reset()
        for cpu in machine.cores:
            cpu.regs[0], cpu.sp = cpu.index, RAM + 0x1000 - 0x100 * cpu.index
            cpu.halted = mode == 'halted' and cpu.index > 0
            if mode == 'mpu':                     # everything is allowed, but every access is checked
                                                  # 모두 허용하되 모든 접근을 검사한다.
                for address, value in ((0xE000ED9C, 0x10), (0xE000EDA0, 0x06000023), (0xE000ED9C, RAM | 0x11),
                                       (0xE000EDA0, 0x0300001F), (0xE000ED9C, 0x40000012), (0xE000EDA0, 0x0300001F), (0xE000ED94, 1)):
                    cpu._scs_write(address, 4, value)
                cpu.control = 1
        if mode == 'trace':
            machine.trace = lambda core, pc, text: None
        until = (lambda m: False) if mode == 'until' else None
        machine.run(3000)                         # decode everything first
                                                  # 먼저 전부 디코딩한다.
        before, started = sum(cpu.steps for cpu in machine.cores), time.perf_counter()
        machine.run(steps, until=until)
        best = max(best, (sum(cpu.steps for cpu in machine.cores) - before) / (time.perf_counter() - started))
    return best


CONFIGURATIONS = (("1 core", {}), ("2 cores, lockstep", {'ncores': 2}), ("4 cores, lockstep", {'ncores': 4}),
                  ("4 cores, three halted", {'ncores': 4, 'mode': 'halted'}),
                  ("1 core, cycles", {'schedule': 'cycles'}), ("4 cores, cycles", {'ncores': 4, 'schedule': 'cycles'}),
                  ("4 cores, random", {'ncores': 4, 'schedule': 'random'}), ("1 core, callable until", {'mode': 'until'}),
                  ("1 core, trace hook", {'mode': 'trace'}),
                  ("1 core, MPU, unprivileged", {'mode': 'mpu', 'mpu': True, 'unprivileged': True}))


def run(out, quick):
    group, elf = Group("speed"), common.compile_c(out, "perf", ["perf.c"], "bare.ld", '-O2')
    group.note(f"{'M instructions/s':<27}" + "".join(f"{workload:>14}" for workload in WORKLOADS))
    for name, options in CONFIGURATIONS:
        steps = (60000 if quick else 400000) // options.get('ncores', 1)
        rates = [rate(elf, workload, steps=steps, **options) for workload in WORKLOADS]
        group.note(f"{name:<27}" + "".join(f"{value / 1e6:14.2f}" for value in rates))
        group.check(min(rates) >= 300_000, f"{name}: {min(rates):.0f} instructions/s, 300000 are required")
    return [group]
