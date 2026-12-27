"""Shared helpers of the kwemu self-validation suite: check counting, tool invocation, test machines."""
import os
import subprocess
import sys
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
DEFAULT_OUT = os.path.join(ROOT, 'build', 'emu')
sys.path.insert(0, os.path.join(ROOT, 'scripts'))

from kwemu import EmuError, Machine, devices  # noqa: E402

ARM_CC, ARM_AS, ARM_LD, HOST_CC = 'arm-none-eabi-gcc', 'arm-none-eabi-as', 'arm-none-eabi-ld', 'cc'
CPU_FLAGS = ['-mcpu=cortex-m0', '-mthumb']
ROM_BASE, ROM_SIZE, RAM_BASE, RAM_SIZE, CONSOLE = 0x00000000, 0x40000, 0x20000000, 0x40000, 0x40000000

# Machine steps after which run_arm() gives up on a program.  The longest one of the full suite, t_int at -O0, takes
# 76 million; the limit ends a program that loops for ever after a minute or two.
# run_arm()이 프로그램 실행을 포기할 때까지 허용할 머신 단계 수다. 전체 테스트에서 가장 긴 -O0의 t_int는 7,600만 단계가 걸린다. 이
# 한도면 무한 루프에 빠진 프로그램도 1~2분 뒤 끝난다.
MAX_STEPS = 500_000_000
threads = 1                                         # compilers and host programs at the same time; set by run_all.py
                                                    # 동시에 실행할 컴파일러와 호스트 프로그램 수다. run_all.py에서 정한다.

# Layout of the assembly tests: vectors and code in ROM; .data is loaded straight into RAM (no start code).
# 어셈블리 테스트 배치다. 벡터와 코드는 ROM에 두며 시작 코드 없이 .data를 RAM으로 직접 로드한다.
ASM_LD = """
MEMORY { ROM (rx) : ORIGIN = 0x00000000, LENGTH = 0x40000  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 0x40000 }
SECTIONS {
  .text : { KEEP(*(.vectors)) *(.text*) *(.rodata*) } > ROM
  .data : { *(.data*) } > RAM
  .bss  : { *(.bss*) } > RAM
}
"""


class Group:
    """One line of the final report: counts the checks and failures of a test group."""

    def __init__(self, name):
        self.name, self.checks, self.failures, self.notes, self.messages = name, 0, 0, [], []
        self.skipped = None                                 # see skip()
                                                            # skip()을 본다.

    def check(self, ok, what):
        self.checks += 1
        if not ok:
            self.failures += 1
            self.messages.append(what)
        return bool(ok)

    def failed(self):
        """Descriptions of the failures."""
        return self.messages

    def equal(self, got, want, what):
        show = (lambda v: f"{v:#x}") if isinstance(want, int) and not isinstance(want, bool) else repr
        return self.check(got == want, f"{what}: got {show(got) if got is not None else None}, expected {show(want)}")

    def raises(self, action, expected, what):
        """action() has to raise an EmuError with 'expected' in its reason.  Returns the error, or None."""
        try:
            result = action()
        except EmuError as error:
            self.check(expected in error.reason, f"{what}: {error.reason}")
            return error
        self.check(False, f"{what}: no error, but {result!r}")
        return None

    def skip(self, reason):
        """This computer cannot run the group.  That is no failure, but the summary of the run says it."""
        self.skipped = reason

    def note(self, text):
        self.notes.append(text)


def run_tests(name, out, *tests):
    """A group with the checks of some test functions test(group, out).  An exception fails only its own test."""
    group = Group(name)
    for test in tests:
        try:
            test(group, out)
        except Exception:
            group.check(False, f"{test.__name__}: {traceback.format_exc()}")
    return [group]


def tool(*cmd, **kwargs):
    """Run a build tool; on failure show its output and raise."""
    result = subprocess.run(cmd, capture_output=True, **kwargs)
    if result.returncode:
        sys.stderr.write(result.stdout.decode(errors='replace') + result.stderr.decode(errors='replace'))
        raise RuntimeError(f"command failed: {' '.join(cmd)}")
    return result


def write_if_changed(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if not os.path.exists(path) or open(path).read() != text:
        with open(path, 'w') as file:
            file.write(text)
    return path


def assemble(out, name, source, script=ASM_LD):
    """Assemble one source text with arm-none-eabi-as, link it, and return the path of the ELF."""
    base = os.path.join(out, name)
    write_if_changed(base + '.S', source)
    write_if_changed(base + '.ld', script)
    tool(ARM_AS, *CPU_FLAGS, '-o', base + '.o', base + '.S')
    tool(ARM_LD, '-T', base + '.ld', '-o', base + '.elf', base + '.o')
    return base + '.elf'


def machine_for(elf_path, ncores=1, fill=0, **options):
    """A machine with the standard test memory map and a console, loaded and reset; 'fill' is the initial RAM byte."""
    machine = Machine(ncores, **options)
    machine.map_rom(ROM_BASE, ROM_SIZE)
    machine.map_ram(RAM_BASE, RAM_SIZE, fill)
    console = devices.Console(CONSOLE).attach(machine)
    elf = machine.load_elf(elf_path)
    machine.reset()
    return machine, elf, console


# ---- differential C tests: the same source for Cortex-M0 (run in the simulator) and for the host ---------
# ---- C 차등 테스트다. Cortex-M0용(시뮬레이터에서 실행)과 호스트용으로 같은 소스를 쓴다.

CRT = os.path.join(HERE, 'crt')
C_FLAGS = ['-std=c11', '-fwrapv', '-fno-strict-aliasing', '-funsigned-char', '-Wall', '-I', CRT, '-I', os.path.join(ROOT, 'include')]       # kw/kw_export.h, for lib/libc/string.c
    # lib/libc/string.c에 필요한 kw/kw_export.h


def build_arm(out, name, source, level, defines=()):
    """Build a freestanding Cortex-M0 program from one C file plus the start code; returns the ELF path."""
    elf = os.path.join(out, f"{name}{level}.elf")
    tool(ARM_CC, *CPU_FLAGS, *C_FLAGS, level, '-ffreestanding', '-nostdlib', *defines,
         f"-Wl,-T,{os.path.join(CRT, 'link.ld')}", '-o', elf,
         os.path.join(CRT, 'start.S'), os.path.join(CRT, 'out.c'), source, '-lgcc')
    return elf


def build_host(out, name, source, level='-O1', defines=()):
    exe = os.path.join(out, f"{name}{level}.host")
    tool(HOST_CC, *C_FLAGS, level, *defines, '-o', exe, os.path.join(CRT, 'out.c'), source)
    return exe


def run_host(exe):
    """(output bytes, exit status) of a host program."""
    result = subprocess.run([exe], capture_output=True, timeout=600)     # a safety net only: the machine may be busy
        # 머신이 바쁠 수 있으므로 최후의 안전장치로만 쓴다.
    return result.stdout, result.returncode


def run_arm(elf_path, control=0, **options):
    """Run a program in the simulator, in RAM full of junk: (console output, exit code, reason the run ended,
    number of instructions).  Core 0 runs it, with the given CONTROL value; other cores are halted."""
    machine, _, console = machine_for(elf_path, fill=0xA5, **options)
    machine.cores[0].control = control
    for cpu in machine.cores[1:]:
        cpu.halted = True
    try:
        reason = machine.run(MAX_STEPS)
    except EmuError as error:
        reason = error.report
    return bytes(console.data), machine.exit_code, reason, machine.cores[0].steps


def first_difference(got, want):
    """Describe where two outputs differ, for a failure message."""
    got_lines, want_lines = got.split(b'\n'), want.split(b'\n')
    for number, (g, w) in enumerate(zip(got_lines, want_lines), 1):
        if g != w:
            return f"line {number}: simulator {g[:80]!r}, host {w[:80]!r}"
    return f"simulator printed {len(got_lines)} lines, host {len(want_lines)}"
