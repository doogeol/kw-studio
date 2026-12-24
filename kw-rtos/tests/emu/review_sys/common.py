"""Shared parts of the system tests: build steps and state snapshots."""
import os

import harness
from harness import Group  # noqa: F401
from kwemu import EmuError, Machine, devices  # noqa: F401

HERE = os.path.dirname(os.path.abspath(__file__))
RAM = 0x20000000


def compile_c(out, name, sources, script, level='-Os', flags=(), defines=()):
    """Build a freestanding Cortex-M0 program from files of this directory; returns the ELF path."""
    elf = os.path.join(out, f"{name}{level}.elf")
    harness.tool(harness.ARM_CC, *harness.CPU_FLAGS, level, '-std=c11', '-Wall', '-Wextra', '-ffreestanding', '-nostdlib', '-masm-syntax-unified',
                 *flags, *defines, f"-Wl,-T,{os.path.join(HERE, script)}", '-o', elf,
                 *(os.path.join(HERE, source) for source in sources), '-lgcc')
    return elf


def core_state(cpu):
    """Everything that decides what a core does next, clocks excluded."""
    return (tuple(cpu.regs), tuple(map(int, cpu.flags)), cpu.thumb, cpu.ipsr, cpu.primask, cpu.control, cpu.msp, cpu.psp,
            cpu.pending, cpu.active, cpu.enabled, cpu.sleeping, cpu.halted, bool(cpu.event), cpu._busy)


def attempt(action):
    """Result of action(), or a one-line description of the exception it raised."""
    try:
        return action()
    except EmuError as error:
        return f"EmuError: {error.reason}"
    except Exception as error:
        return f"{type(error).__name__}: {error}"
