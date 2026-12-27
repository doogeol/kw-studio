"""Runs an image for one of the emu_ boards: python3 scripts/kwemu ELF --dt devicetree_generated.json

The console of the chip is the standard input and output; messages of the simulator go to the error output. While the firmware
waits for input its clock does not run ahead of the one on the wall, so that its time-outs mean something to whoever types or
answers. When the input has ended nothing waits any more: a firmware that goes on for ever needs --steps.

Exit status: the code that the firmware wrote (its low byte; 1 if only that is 0); 124: the limit of --steps; 125: an error of
the program, all cores stopped, or a reset beyond --warm-resets."""
import argparse
import os
import select
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [os.path.dirname(HERE)] + [p for p in sys.path if os.path.abspath(p or '.') != HERE]   # the modules here have common names
    # 여기 있는 모듈은 흔히 쓰는 이름을 쓴다.

from kwemu import EmuError, bootstub                                            # noqa: E402
from kwemu.chip import FILL, Chip                                               # noqa: E402

LIMIT, FAILED = 124, 125
NO_LIMIT = 1 << 62
LOOK = 0.05                                             # longest wait for input before the machine goes on, in seconds
                                                        # 머신이 실행을 재개하기 전에 입력을 기다리는 최대 시간(초)


class Terminal:
    """Standard input and output as the other side of the console."""

    def __init__(self, machine):
        self.machine, self.hz = machine, machine.options['CPU_HZ']
        self.steps, self.time = 0, time.monotonic()     # both clocks at the last moment when they agreed
                                                        # 마지막으로 두 시계가 일치했을 때의 각 시각
        self.saved = None
        machine.console.on_output, machine.console.on_empty = self.output, self.input

    def output(self, byte):
        sys.stdout.buffer.write(bytes((byte,)))
        if byte == 10:
            sys.stdout.buffer.flush()

    def input(self):
        """The firmware looks for input and has none."""
        sys.stdout.buffer.flush()
        now, steps = time.monotonic(), self.machine.steps
        ahead = (steps - self.steps) / self.hz - (now - self.time)
        if ahead <= 0:                                  # behind: that time is lost, it is not caught up later
                                                        # 뒤처진 시간은 버리고 나중에 따라잡지 않는다.
            self.steps, self.time, ahead = steps, now, 0
        if select.select([0], [], [], min(ahead, LOOK))[0]:
            data = os.read(0, 4096)
            if data:
                self.machine.console.feed(data)
            else:
                self.machine.console.on_empty = None

    def __enter__(self):
        if os.isatty(0):                                # characters as they are typed; the firmware does the echo
                                                        # 문자를 입력하는 대로 보낸다. 에코는 펌웨어가 처리한다.
            import termios
            import tty
            self.saved = termios.tcgetattr(0)
            tty.setcbreak(0)
        return self

    def __exit__(self, *_):
        if self.saved:
            import termios
            termios.tcsetattr(0, termios.TCSADRAIN, self.saved)
        sys.stdout.buffer.flush()


def number(text):
    value = int(text, 0)
    if value < 0:
        raise argparse.ArgumentTypeError('not negative')
    return value


def run(m, steps, warm_resets):
    """(exit status, what to say about it)"""
    resets = 0
    while True:
        reason = m.run(max(steps - m.steps, 0))
        if reason == 'exit':
            return m.exit_code & 0xFF or int(m.exit_code != 0), None
        if reason == 'max_steps':
            return LIMIT, f'stopped after {m.steps} steps'
        if reason != 'sysresetreq':
            return FAILED, 'every core has stopped, and nothing can wake one'
        if resets == warm_resets:
            return FAILED, f'reset number {resets + 1} asked for: --warm-resets {resets + 1} allows it'
        resets += 1
        m.start(bootstub.SOFTWARE)


def main():
    p = argparse.ArgumentParser(prog='kwemu', description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('elf')
    p.add_argument('--dt', required=True, metavar='JSON', help='gen/devicetree_generated.json of the image; its neighbours are read, too')
    p.add_argument('--cores', type=number, metavar='N', help='of the chip; default: those of the devicetree')
    p.add_argument('--steps', type=number, metavar='N', help='clocks after which the run ends; default: no limit')
    p.add_argument('--warm-resets', type=number, default=0, metavar='N', help='so many resets of the firmware start it again, with its RAM')
    p.add_argument('--schedule', choices=('lockstep', 'cycles'), default='lockstep',
                   help='lockstep: an instruction takes one clock; cycles: as many as the manual of the CPU says, for what measures time')
    p.add_argument('--fill', type=number, default=FILL, metavar='BYTE', help='what RAM holds before the first start')
    p.add_argument('--chip-id', type=number, default=0x4B7F, metavar='N', help='chip id of the information block')
    p.add_argument('--no-bootinfo', action='store_true', help='no information block: nothing has run before the firmware')
    a = p.parse_args()
    if a.fill > 0xFF or a.chip_id > 0xFFFF:
        p.error('--fill is a byte, --chip-id has 16 bits')
    try:
        try:
            m = Chip(a.elf, a.dt, a.cores, a.fill, a.chip_id, not a.no_bootinfo)
        except (OSError, ValueError, KeyError) as e:
            raise EmuError(f'{a.elf}, {a.dt}: not the files of a build: {e}') from None
        m.set_schedule(a.schedule)
        with Terminal(m):
            status, text = run(m, NO_LIMIT if a.steps is None else a.steps, a.warm_resets)
    except EmuError as e:
        status, text = FAILED, getattr(e, 'report', None) or str(e)
    except BrokenPipeError:
        os.dup2(os.open(os.devnull, os.O_WRONLY), 1)    # for the flush at the end of Python
                                                        # Python 종료 시 버퍼를 비우기 위해 쓴다.
        status, text = FAILED, 'nobody reads the output any more'
    if text:
        print(f'kwemu: {text}', file=sys.stderr)
    return status


if __name__ == '__main__':
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
