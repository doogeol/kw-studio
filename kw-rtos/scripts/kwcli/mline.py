"""Machine lines on the host: `$K<type>,<field>,...*<check>` lines of a device, found in whatever else its console says (the
device side is include/kw/mline.h).

    reader = Reader()
    for item in reader.feed(data):          # a Line, or the bytes of a line of text that is not for a program
"""
import re
import zlib

END = re.compile(rb'\*([0-9a-f]{4})\r?\n$')
START = re.compile(rb'\$K[A-Z][,*]')
ESCAPE = re.compile(rb'\\([0-9a-f]{2})')
FIELD = re.compile(rb'"((?:[^"\\]|\\[0-9a-f]{2})*)"(~?)|([^",]*)')
LONGEST = 1 << 16                               # text without a line feed is handed on after so many bytes
                                                # 줄바꿈이 없는 텍스트는 이 바이트 수에 이르면 넘긴다.


def check(body):
    """The four hex digits behind the star. body: what stands between the $ and the star."""
    return b'%04x' % (zlib.crc32(body) & 0xFFFF)


class Text(str):
    """A field in quotes, escapes undone. cut: the device had no room for all of it."""
    cut = False


class Line:
    """type: one letter. fields: str for a word or a number in hex, Text for a string."""

    def __init__(self, kind, fields):
        self.type, self.fields = kind, fields

    def number(self, i, default=None):
        """Field i as a number; default if there is no such field. ValueError if it is a string or no hex number."""
        if i >= len(self.fields):
            return default
        if isinstance(self.fields[i], Text) or not re.fullmatch('[0-9a-f]{1,8}', self.fields[i]):
            raise ValueError(f'$K{self.type}: field {i + 1} is no number: {self.fields[i]!r}')
        return int(self.fields[i], 16)

    def numbers(self):
        return [self.number(i) for i in range(len(self.fields))]

    def __eq__(self, other):
        return isinstance(other, Line) and (self.type, self.fields) == (other.type, other.fields)

    def __repr__(self):
        return f'Line({self.type!r}, {self.fields!r})'


def split(body):
    """The Line of what stands between the $ and the star, or None: no fields that a device writes."""
    fields, at = [], 2
    while at < len(body):
        m = FIELD.match(body, at + 1)
        if body[at:at + 1] != b',' or not m:
            return None
        if m.group(1) is not None:
            text = Text(ESCAPE.sub(lambda e: bytes((int(e.group(1), 16),)), m.group(1)).decode('utf-8', 'replace'))
            text.cut = bool(m.group(2))
            fields.append(text)
        else:
            fields.append(m.group(3).decode('latin-1'))
        at = m.end()
    return Line(chr(body[1]), fields)


def build(kind, *fields):
    """The bytes of a line as a device writes it: int in hex, Text in quotes, any other str as a word."""
    out = '$K' + kind
    for f in fields:
        if isinstance(f, Text):
            out += ',"' + ''.join(chr(c) if 0x20 <= c <= 0x7E and c not in b'"\\' else f'\\{c:02x}' for c in f.encode()) \
                   + ('"~' if f.cut else '"')
        else:
            out += ',' + (f if isinstance(f, str) else f'{f & 0xFFFFFFFF:x}')
    return out.encode() + b'*' + check(out[1:].encode()) + b'\n'


class Reader:
    """damaged: starts of lines whose check never fitted. pending: the beginning of a line whose end has not come."""

    def __init__(self):
        self.pending, self.damaged = b'', 0

    def feed(self, data):
        """The items that `data` completes, in order: Line, or bytes of a line that is text."""
        *lines, self.pending = (self.pending + data).split(b'\n')
        items = []
        for line in lines:
            items += self._line(line + b'\n')
        if len(self.pending) > LONGEST:
            items.append(self.pending)
            self.pending = b''
        return items

    def _line(self, line):
        end = END.search(line)
        starts = [m.start() for m in START.finditer(line)]
        if not end:
            if not starts:
                return [line]
            self.damaged += len(starts)                         # the end was lost
                                                                # 끝부분이 유실됐다.
            return [line[:starts[0]]] if starts[0] else []
        for i in range(len(starts) - 1, -1, -1):                # the last one first: it may stand inside another line
                                                                # 다른 행 안에 있을 수 있으므로 마지막 것부터 본다.
            body = line[starts[i] + 1:end.start()]
            if check(body) == end.group(1):
                found = split(body)
                if found:
                    self.damaged += i
                    return ([line[:starts[0]]] if starts[0] else []) + [found]
        self.damaged += len(starts) or 1                        # no start: the rest of a line that another one cut
                                                                # 시작이 없으면 다른 행이 끊은 행의 나머지다.
        return [line[:starts[0]]] if starts and starts[0] else []


def lines(data):
    """Every Line in a captured console (bytes)."""
    reader = Reader()
    return [x for x in reader.feed(data + b'\n') if isinstance(x, Line)]
