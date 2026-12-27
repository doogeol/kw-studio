"""A device for the tests of host tools: the other end of a link (kwcli/link.py), in Python and in a time of its own, and
FaultyLink, which spoils what passes through any link.

    device = DeviceModel()
    link = FaultyLink(device, seed=1, to_host=Faults(flip=0.002), to_device=Faults(lose_unit=0.2))

A command is a generator function command(device, args) in DeviceModel.commands. It waits with `c = yield seconds`, which
gives the next byte of the console or None after so long, writes with device.put() or device.line(), and returns the result
that the shell of the device would print."""
import collections
import dataclasses
import random
import struct
import zlib

import tooltest  # noqa: F401  (puts scripts/ on the path)
from kwcli import mline
from kwcli.link import Link

ENOENT, EINVAL, ETIMEOUT, ENOTSUP = -11, -3, -1, -15    # kw/kw_err.h; test_link.py compares
                                                        # kw/kw_err.h의 값으로 test_link.py에서 비교한다.
PROMPT = b'kw> '


def frame(offset, data):
    """A block of a transfer as the host sends it: 02, length, offset, data, CRC-32 of the three."""
    head = struct.pack('<HI', len(data), offset)
    return b'\x02' + head + data + struct.pack('<I', zlib.crc32(head + data))


class DeviceModel(Link):
    """newline: how the shell ends lines; the machine lines of commands go out with a plain line feed unless raw_lines is
    False, which stands for a device whose stream has no write function of its own. build_id: 20 bytes."""
    name = 'device model'

    def __init__(self, newline=b'\r\n', raw_lines=True, build_id=bytes(range(1, 21)), block=128):
        self.newline, self.raw_lines, self.build_id, self.block = newline, raw_lines, build_id, block
        self.clock, self.out, self.input = 0.0, bytearray(), collections.deque()
        self.samples = 0
        self.record = b''                              # the crash record as kw_crash_get() finds it; None: there is none
                                                       # kw_crash_get()이 보는 크래시 기록이다. None이면 기록이 없다.
        self.requests, self.received, self.expected, self.closed = 0, bytearray(), None, False
        self.sink = None                    # generator function sink(device), called after each block; its result ends up in $KX
                                            # 블록마다 호출하는 제너레이터 함수 sink(device)다. 결과는 $KX에 들어간다.
        self.commands = {'version': version, 'status': status, 'echo': echo, 'xfer': xfer, 'take': take, 'crash': crash}
        self.thread = self.shell()
        self.deadline = self.clock + next(self.thread)

    # ---- the link
    # ---- 통신 링크

    def write(self, data):
        self.input.extend(data)

    def read(self, limit):
        """Runs the device until it has said something, or for `limit` seconds of its time."""
        end = self.clock + limit
        while not self.out:
            if self.input:
                wait = self.thread.send(self.input.popleft())
            elif self.deadline <= end:
                self.clock = max(self.clock, self.deadline)
                wait = self.thread.send(None)
            else:
                self.clock = end
                return b''
            self.deadline = self.clock + wait
        data = bytes(self.out)
        self.out.clear()
        return data

    def now(self):
        return self.clock

    def close(self):
        self.closed = True

    # ---- the firmware
    # ---- 펌웨어

    def put(self, text):
        """Output of the shell: every line feed becomes the line end of the device."""
        self.out += (text if isinstance(text, bytes) else text.encode()).replace(b'\n', self.newline)

    def line(self, kind, *fields):
        """A machine line."""
        line = mline.build(kind, *fields)
        if self.raw_lines:
            self.out += line
        else:
            self.put(line)

    def shell(self):
        self.put(PROMPT)
        text = bytearray()
        while True:
            c = yield 1e9
            if c in (10, 13):
                self.put(b'\n')
                result = yield from self.execute(text.decode('latin-1').split())
                if result:
                    self.put(f'error {result}\n')
                self.put(PROMPT)
                text.clear()
            elif c == 3:
                text.clear()
                self.put(b'^C\n' + PROMPT)
            elif c is not None and 0x20 <= c < 0x7F:
                text.append(c)
                self.put(bytes((c,)))

    def execute(self, words):
        if not words:
            return 0
        if words[0] not in self.commands:
            self.put(f"{words[0]}: command not found (try 'help')\n")
            return EINVAL
        return (yield from self.commands[words[0]](self, words[1:]))


def version(device, args):
    """version: the $KV line of an image for board 2 of chip 0x4B01, tick 1000 Hz."""
    word = [int.from_bytes(device.build_id[i:i + 4], 'big') for i in (0, 4)]
    device.line('V', 0x000100, 1, *word, 0, 2, 0x4B01 << 16 | 2, 1, 1000)
    return 0
    yield


def status(device, args):
    """status: one core, two threads, a failed device. Between two calls 100 ticks pass; the core idles in 75 of them, one thread
    runs in 25."""
    yield from version(device, args)
    n = device.samples = device.samples + 1
    lines = [('S', 'up', 100 * n, 1, 0, 3, 1 if device.record is not None else 0, 1, 1), ('S', 'boot', 0x4B010007, 0x03030100, 0x00000301, 0x00000111, 0, 2),
             ('S', 'core', 0, 1, 12 * n, 0, 75 * n - 5),
             ('S', 'thr', 0x20000100, 2 << 16 | 3 << 8, 1024, 600, 5, 25 * n, mline.Text('shell')),
             ('S', 'thr', 0x20000200, 3 << 16 | 9 << 8 | 0xFF, 512, 8, 0, 0, mline.Text('')),
             ('S', 'dev', 0, 0x10001000, 2, 0), ('S', 'dev', 1, 0x10001014, 5, -5), ('S', 'sup', 1, 10, 9, mline.Text('pump')),
             ('S', 'mem', 1, 0x20000300, 4096, 4000, 100), ('N', 0, 0, 7), ('N', 16, 1)]
    for at, line in enumerate(lines):
        device.line(*line)
        if at == 4:
            device.line('L', n, 1, mline.Text('a line of the log'))
    device.line('S', 'end', len(lines) - 1)
    return 0


def crash(device, args):
    """crash [clear]: the record in lines of eight words; error KW_ENOENT without one."""
    if args == ['clear']:
        device.record = None
        return 0
    if args:
        return EINVAL
    if not device.record:
        return ENOENT
    words = struct.unpack(f'<{len(device.record) // 4}I', device.record)
    for i in range(0, len(words), 8):
        device.line('C', len(device.record), 4 * i, *words[i:i + 8])
    return 0
    yield


def echo(device, args):
    device.put(' '.join(args) + '\n')
    return 0
    yield


def take(device, args):
    """take N: a command that receives a file of N bytes, like insmod. It leaves the receiving to whoever called it."""
    device.sink = None
    device.expected = int(args[0]) if args and args[0].isdigit() else None
    if device.expected is None:
        return EINVAL
    device.received.clear()
    device.put(f'send {device.expected} bytes\n')
    return 0
    yield


def get_block(device, offset, size):
    """kw_xfer_get(): the block, or None after 8 attempts."""
    for _ in range(8):
        device.requests += 1
        device.line('X', offset, size)
        data = yield from read_frame(offset, size)
        if data is not None:
            return data
        yield from drain()
    return None


def drain():
    """Until the line is quiet."""
    for _ in range(4096):
        if (yield 0.05) is None:
            break


def read_frame(offset, size):
    for _ in range(size + 18):                          # skip what is no start of a frame
                                                        # 프레임 시작이 아닌 부분을 건너뛴다.
        c = yield 0.5
        if c is None:
            return None
        if c == 2:
            break
    else:
        return None
    got = bytearray()
    while len(got) < size + 10:
        c = yield 0.1
        if c is None:
            return None
        got.append(c)
        if len(got) == 6 and struct.unpack('<HI', got) != (size, offset):
            return None                                 # not the block that was asked for
                                                        # 요청한 블록과 다르다.
    return bytes(got[6:-4]) if zlib.crc32(got[:-4]) == int.from_bytes(got[-4:], 'little') else None


def xfer(device, args):
    """xfer COMMAND: runs it and gets the bytes it waits for in checked blocks."""
    device.expected, offset, block = None, 0, device.block
    result, first = (yield from device.execute(args)), 0
    while result == 0 and device.expected is not None and offset < device.expected:
        data = yield from get_block(device, offset, min(device.expected - offset, block))
        if data is not None:
            device.received += data
            offset += len(data)
            if device.sink:
                error = yield from device.sink(device)
                first = first or error
        elif block > 16:
            block >>= 1
        else:
            result = ETIMEOUT
    result = result or first
    if offset:
        yield from drain()
    device.line('X', offset, 0, result)
    return result


@dataclasses.dataclass
class Faults:
    """What happens in one direction. The first group: probability for every byte; the second: for every unit, which is a line
    towards the host and one write() towards the device. at: {n: name of a fault} hits exactly the n-th byte or unit, from 0."""
    lose: float = 0.0
    flip: float = 0.0
    double: float = 0.0
    lose_unit: float = 0.0
    double_unit: float = 0.0
    late: float = 0.0                                   # the unit comes behind the next one, or once the line is quiet
                                                        # 해당 단위는 다음 단위 뒤에 오거나 라인이 조용해진 뒤 도착한다.
    garbage: float = 0.0                                # up to 8 random bytes in front, a 02 among them
                                                        # 앞에 무작위 바이트를 최대 8개 두며 그중 하나는 02다.
    inside: float = 0.0                                 # a complete log line in the middle of the unit
                                                        # 단위 중간에 온전한 로그 한 줄을 넣는다.
    at: dict = dataclasses.field(default_factory=dict)


BYTE_FAULTS, UNIT_FAULTS = ('lose', 'flip', 'double'), ('lose_unit', 'double_unit', 'late', 'garbage', 'inside')


class _Direction:
    def __init__(self, faults, rng):
        self.faults, self.rng, self.bytes, self.units, self.held = faults or Faults(), rng, 0, 0, b''
        self.count = collections.Counter()

    def hit(self, name, n):
        chance = getattr(self.faults, name)
        if self.faults.at.get(n) == name or chance and self.rng.random() < chance:
            self.count[name] += 1
            return True
        return False

    def spoil(self, unit):
        n, late, self.held, out = self.units, self.held, b'', bytearray()
        self.units += 1
        for c in unit:
            i = self.bytes
            self.bytes += 1
            if self.hit('lose', i):
                continue
            if self.hit('flip', i):
                c ^= 1 << self.rng.randrange(8)
            out += bytes((c,)) * (2 if self.hit('double', i) else 1)
        if self.hit('inside', n):
            middle = self.rng.randrange(1, len(out)) if len(out) > 1 else 0
            out[middle:middle] = mline.build('L', 0x1234, 0x12, mline.Text('from another thread'))
        if self.hit('garbage', n):
            out[:0] = b'\x02' + self.rng.randbytes(self.rng.randrange(8))
        if self.hit('lose_unit', n):
            return late
        if self.hit('late', n):
            self.held = bytes(out)
            return late
        return bytes(out) * (2 if self.hit('double_unit', n) else 1) + late


class FaultyLink(Link):
    """Any link, with faults on the way; the same seed gives the same faults for the same traffic. up, down: the two
    directions, to the host and to the device; `count` of each says what has happened."""

    def __init__(self, link, seed=0, to_host=None, to_device=None):
        rng = random.Random(seed)
        self.link, self.name = link, f'faulty {link.name}'
        self.up, self.down, self.rest = _Direction(to_host, rng), _Direction(to_device, rng), b''

    def read(self, limit):
        end = self.now() + limit
        while True:
            data = self.link.read(max(end - self.now(), 0))
            if data is None:
                left, self.rest, self.up.held = self.rest + self.up.held, b'', b''
                return left or None
            if not data:                                # quiet: what was late, and the piece of a line, arrive now
                                                        # 라인이 조용해지면 늦은 내용과 줄의 일부가 이제 도착한다.
                left, self.rest, self.up.held = self.rest + self.up.held, b'', b''
                if self.down.held:
                    self.link.write(self.down.held)
                    self.down.held = b''
                return left
            *lines, self.rest = (self.rest + data).split(b'\n')
            out = b''.join(self.up.spoil(x + b'\n') for x in lines)
            if out:
                return out

    def write(self, data):
        self.link.write(self.down.spoil(data))

    def now(self):
        return self.link.now()

    def close(self):
        self.link.close()
