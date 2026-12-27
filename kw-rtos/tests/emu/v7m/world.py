"""Machines and programs for the tests of the ARMv7-M core.

This is the only file that knows how kwemu.Machine is told what kind of core to build.  The tests use the names below.
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

import harness  # noqa: E402
from harness import EmuError, Machine, devices  # noqa: E402,F401

CPU = 'cortex-m3'
FLAGS = [f'-mcpu={CPU}', '-mthumb']
ROM, RAM, RAM_SIZE = 0x00000000, 0x20000000, 0x20000

# Our name of an option: the keyword of Machine().
# 여기서 쓰는 옵션 이름은 Machine()의 키워드다.
OPTIONS = {'priority_bits': 'prio_bits', 'interrupts': 'irqs', 'undefined': 'undefined', 'mpu': 'mpu', 'global_monitor': 'global_monitor', 'schedule': 'schedule', 'seed': 'seed'}


def machine(ncores=1, **options):
    """Undefined instructions fault as on the chip; without this the simulator stops with an error."""
    options.setdefault('undefined', 'fault')
    return Machine(ncores, cpu=CPU, **{OPTIONS[name]: value for name, value in options.items()})


def tool(*command, **options):
    """Run a tool of the compiler in a process group of its own; the output of a failed one goes into the exception."""
    result = subprocess.run(command, capture_output=True, timeout=300, start_new_session=True, **options)
    if result.returncode:
        raise RuntimeError(f"{' '.join(map(str, command[:6]))} ...\n{result.stderr.decode(errors='replace')[:3000]}")
    return result.stdout


def assemble(out, name, source, script=harness.ASM_LD, arch=CPU):
    """An assembly text as an ELF file; `arch`: the CPU whose instructions the assembler accepts."""
    base = os.path.join(out, name)
    os.makedirs(out, exist_ok=True)
    for suffix, text in ('.S', source), ('.ld', script):
        with open(base + suffix, 'w') as file:
            file.write(text)
    tool(harness.ARM_AS, f'-mcpu={arch}', '-mthumb', '-o', base + '.o', base + '.S')
    tool(harness.ARM_LD, '-T', base + '.ld', '-o', base + '.elf', base + '.o')
    return base + '.elf'


def image(elf, section, path):
    """The bytes of one section."""
    tool('arm-none-eabi-objcopy', '-O', 'binary', '-j', section, '--set-section-flags', f'{section}=alloc,load,contents', elf, path)
    with open(path, 'rb') as file:
        return file.read()
