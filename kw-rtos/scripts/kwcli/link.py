"""The byte stream to a device, for every command with a LINK: a serial port, a program whose standard input and output are the
console, or a captured console in a file.

    with link.open_link(ctx, a) as device:
        device.write(b'version\\r')
        data = device.read(0.5)         # b'': nothing came in this time. None: the stream has ended
"""
import os
import select
import shlex
import subprocess
import time

from . import boards, runner
from .run import Stop, end_group, start


class Link:
    """What every link can do. `name` is for messages."""
    name = ''

    def read(self, limit):
        """What has come, waiting for at most `limit` seconds for the first byte; b'' if nothing came, None at the end."""
        raise NotImplementedError

    def write(self, data):
        raise NotImplementedError

    def close(self):
        pass

    def now(self):
        """The clock of the time-outs, in seconds: a model of a device has its own."""
        return time.monotonic()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()


class Descriptors(Link):
    """A link over file descriptors."""

    def __init__(self, name, source, sink):
        self.name, self.source, self.sink = name, source, sink

    def read(self, limit):
        if not select.select([self.source], [], [], max(limit, 0))[0]:
            return b''
        try:
            return os.read(self.source, 65536) or None
        except BlockingIOError:
            return b''
        except OSError as e:                            # an adapter that was unplugged
                                                        # 분리된 어댑터
            raise Stop(f'{self.name}: {e.strerror}', 1) from None

    def write(self, data):
        view = memoryview(data)
        while view:
            try:
                if not select.select([], [self.sink], [], 10)[1]:
                    raise Stop(f'{self.name}: takes no data', 1)
                view = view[os.write(self.sink, view[:512]):]       # no more than a pipe takes at once when it is ready
                    # 파이프가 준비됐을 때 한 번에 받을 수 있는 양 이하
            except BlockingIOError:
                continue
            except OSError as e:
                raise Stop(f'{self.name}: {e.strerror}', 1) from None


class PortLink(Descriptors):
    """A serial port: 8 data bits, no parity, 1 stop bit, no flow control, no change to any byte."""

    def __init__(self, device, baud=115200):
        try:
            import termios
        except ImportError:
            raise Stop('--port needs a system with termios; use --cmd with a terminal program') from None
        speed = getattr(termios, f'B{baud}', None)
        if speed is None:
            raise Stop(f'--baud {baud}: not a speed of this system')
        try:
            fd = os.open(device, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        except OSError as e:
            raise Stop(f'{device}: {e.strerror}') from None
        try:
            self.saved = termios.tcgetattr(fd)
            mode = [0, 0, termios.CS8 | termios.CREAD | termios.CLOCAL, 0, speed, speed, list(self.saved[6])]
            mode[6][termios.VMIN], mode[6][termios.VTIME] = 0, 0
            termios.tcsetattr(fd, termios.TCSANOW, mode)
        except termios.error as e:
            os.close(fd)
            raise Stop(f'{device}: not a serial port ({e.args[-1]})') from None
        super().__init__(device, fd, fd)

    def read(self, limit):
        data = super().read(limit)
        return b'' if data is None else data            # VMIN 0: "nothing there" looks like the end of a file
                                                        # VMIN 0이면 데이터가 없는 상태가 파일 끝처럼 보인다.

    def close(self):
        import contextlib
        import termios
        with contextlib.suppress(termios.error):
            termios.tcsetattr(self.source, termios.TCSANOW, self.saved)
        os.close(self.source)


class CommandLink(Descriptors):
    """A program whose standard input and output are the console. It leads a process group, which ends with the link."""

    def __init__(self, words):
        self.child = start(words, stdin=subprocess.PIPE, stdout=subprocess.PIPE, start_new_session=True)
        super().__init__(words[0], self.child.stdout.fileno(), self.child.stdin.fileno())

    def close(self):
        end_group(self.child)
        self.child.stdout.close()
        self.child.stdin.close()


class FileLink(Link):
    """A captured console: read once, from the beginning to the end."""

    def __init__(self, path):
        self.name = path
        try:
            self.file = open(path, 'rb')
        except OSError as e:
            raise Stop(f'{path}: {e.strerror}') from None

    def read(self, limit):
        return self.file.read(65536) or None

    def write(self, data):
        raise Stop(f'{self.name}: a captured console takes no commands')

    def close(self):
        self.file.close()


def open_link(ctx, a):
    """The Link of --port, --cmd, --emu or --file. --emu BOARD runs the only image of that board, --emu BOARD:IMAGE one of
    several."""
    if getattr(a, 'file', None) and not (a.port or a.cmd or a.emu):
        return FileLink(a.file)
    if a.port:
        return PortLink(a.port, a.baud or 115200)
    if a.cmd:
        try:
            words = shlex.split(a.cmd)
        except ValueError as e:
            raise Stop(f'--cmd: {e}') from None
        if not words:
            raise Stop('--cmd: names no program')
        return CommandLink(words)
    if not a.emu:
        raise Stop('name the device: --port DEVICE, --cmd COMMAND or --emu BOARD')
    name, _, image = a.emu.partition(':')
    board = boards.find(ctx, name)
    if board.values.get('KW_RUNNER_RUN', ('',))[0] != runner.BUILT_IN:
        raise Stop(f'--emu {name}: this board does not run on the simulator scripts/kwemu')
    image, folder = runner.image_folder(ctx, name, image or None)
    return CommandLink(ctx.python('kwemu', os.path.join(folder, image + '.elf'), '--dt',
                                  os.path.join(folder, 'gen', 'devicetree_generated.json')))
