#!/usr/bin/env python3
"""The image modhost and the modules of samples/modules in the Cortex-M3 of the CPU emulator Unicorn.

  emu_modules.py MODHOST.elf MODULE_DIR

A second opinion beside scripts/kwemu, the simulator of this tree: another implementation of the CPU runs the machine code of
the loader, of the firmware and of the modules. The cases are those of modules/samples.py, single_calls(): loads at several
addresses, calls from a module into the kernel and back, damaged files, the commands of the shell, modules in files.
Not covered: interrupts and context switches. The firmware creates the thread of a program, and this script runs it.

Exit status: 0 good, 1 bad, 77 the Python package `unicorn` is missing."""
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(os.path.dirname(os.path.dirname(HERE)), 'scripts'), os.path.join(HERE, 'modules')]
import kwelf                                                                    # noqa: E402
import samples                                                                  # noqa: E402

PAGE = 0x1000
SCS = 0xE000E000                            # system control space; plain memory here
                                            # 시스템 제어 공간이다. 여기서는 일반 메모리다.
DATA, DATA_SIZE = 0x60000000, 0x40000       # memory of the test: 128 KB for samples.py, then the stack of the calls
                                            # 테스트 메모리는 samples.py용 128 KB 뒤에 호출용 스택을 둔다.
RETURN = 0x70000000                         # calls return to this address, and the emulator stops there
                                            # 호출에서 이 주소로 돌아오면 에뮬레이터가 멈춘다.
LIMIT = 400_000_000                         # instructions of one call
                                            # 호출 한 번의 명령 수


class Unicorn:
    """What samples.py needs of a simulator, with Unicorn. There is no start code: the sections are written to the addresses
    that the image runs at, and what the start code clears is cleared."""
    data = DATA

    def __init__(self, path):
        import unicorn
        from unicorn import arm_const
        self.api, self.reg = unicorn, arm_const
        self.elf = kwelf.Elf(path)
        self.uc = unicorn.Uc(unicorn.UC_ARCH_ARM, unicorn.UC_MODE_THUMB | unicorn.UC_MODE_MCLASS)
        self.uc.ctl_set_cpu_model(arm_const.UC_CPU_ARM_CORTEX_M3)
        sections = [s for s in self.elf.sections if s.flags & kwelf.SHF_ALLOC and s.size]
        areas = [(s.addr, s.addr + s.size) for s in sections]
        areas += [(self.symbol(f'__kw_{ram}_free_start'), self.symbol(f'__kw_{ram}_free_end')) for ram in ('code', 'data')]
        for start, end in self.pages(areas):
            self.uc.mem_map(start, end - start)
        for start, size in ((DATA, DATA_SIZE), (RETURN, PAGE), (SCS, PAGE)):
            self.uc.mem_map(start, size)
        for s in sections:
            self.uc.mem_write(s.addr, self.elf.contents(s) or bytes(s.size))
        self.uc.mem_write(RETURN, b'\xfe\xe7\x72\xb6\x70\x47')  # b . ; cpsid i ; bx lr
                                                                # 명령 순서는 b . 다음 cpsid i, bx lr이다.
        self.run(RETURN + 2, RETURN, DATA + DATA_SIZE, RETURN | 1, ())      # as at main(): interrupts are masked
            # main()에서처럼 인터럽트가 마스킹돼 있다.

    @staticmethod
    def pages(areas):
        """The areas as whole pages, in order, those that touch each other joined."""
        out = []
        for start, end in sorted((a // PAGE * PAGE, (b + PAGE - 1) // PAGE * PAGE) for a, b in areas):
            if out and start <= out[-1][1]:
                out[-1][1] = max(out[-1][1], end)
            else:
                out.append([start, end])
        return out

    def symbol(self, name):
        value = self.elf.symbol(name)
        if value is None:
            sys.exit(f'{self.elf.path}: no symbol {name}')
        return value

    def read(self, address, size):
        return bytes(self.uc.mem_read(address, size))

    def write(self, address, data):
        self.uc.mem_write(address, bytes(data))

    def run(self, address, until, sp, lr, args):
        """Runs from `address` to `until` -> r0"""
        r = self.reg
        for register, value in zip((r.UC_ARM_REG_R0, r.UC_ARM_REG_R1, r.UC_ARM_REG_R2, r.UC_ARM_REG_R3), args):
            self.uc.reg_write(register, value & 0xFFFFFFFF)
        self.uc.reg_write(r.UC_ARM_REG_SP, sp)
        self.uc.reg_write(r.UC_ARM_REG_LR, lr)
        try:
            self.uc.emu_start(address | 1, until & ~1, count=LIMIT)
        except self.api.UcError as e:
            sys.exit(f'CPU fault at {self.uc.reg_read(r.UC_ARM_REG_PC):#010x}: {e}')
        if self.uc.reg_read(r.UC_ARM_REG_PC) & ~1 != until & ~1:
            sys.exit(f'the call of {address:#010x} did not end within {LIMIT} instructions')
        return self.uc.reg_read(r.UC_ARM_REG_R0) & 0xFFFFFFFF

    def call(self, name, *args):
        value = self.run(self.symbol(name), RETURN, DATA + DATA_SIZE, RETURN | 1, args)
        return value - (1 << 32) if value >> 31 else value

    def run_thread(self, sp):
        """Runs a new thread to its end, from the context that the kernel has made for its first switch: r4 to r11, then what
        an exception stacks (r0 to r3, r12, lr, pc, xPSR)."""
        frame = struct.unpack('<16I', self.read(sp, 64))
        self.run(frame[14], self.symbol('kw_thread_exit'), sp + 64, frame[13], frame[8:12])


class Checks:
    """The `check` of samples.py."""

    def __init__(self):
        self.count, self.bad, self.where = 0, 0, ''

    def __call__(self, what, have, want=True):
        self.count += 1
        if have != want:
            self.bad += 1
            print(f'FAILED: {self.where}{what}: {have!r}, expected {want!r}')


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    try:
        host = Unicorn(sys.argv[1])
    except ImportError:
        print('not run: the Python package `unicorn` is missing')
        return 77
    check = Checks()
    samples.single_calls(check, host, samples.read_modules(sys.argv[2]))
    print(f'{check.count} checks, {check.bad} bad')
    return 1 if check.bad else 0


if __name__ == '__main__':
    sys.exit(main())
