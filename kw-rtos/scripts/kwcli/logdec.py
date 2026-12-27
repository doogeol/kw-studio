"""kw log: the records of the log of a device (subsys/diag/kw_log.c) as text. The chip sends the numbers only; the texts stand
in the section .kw_logstr of the ELF file with the build id of the image, which is not loaded, or in quotes in the line
(KW_CFG_LOG_TEXT=1, and modules)."""
import json
import os
import re

import kwelf

from . import ident, runner, tables
from .link import FileLink, open_link
from .mline import Line, Reader, Text
from .run import Stop

LEVELS = ('err', 'wrn', 'inf', 'dbg')               # KW_LOG_*_LEVEL - 1
                                                    # KW_LOG_*_LEVEL에서 1을 뺀 값
GONE, BOOT = 1, 2                                   # KW_LOG_FMT_*
                                                    # KW_LOG_FMT_* 서식
SECTION = '.kw_logstr'
TICK_BITS = 23                                      # of the tick in a record, and in a line $KH
                                                    # 기록과 $KH 행에 있는 tick의 값
DISORDER = 1024                                     # a record may be older than the one before it by less ticks than that
                                                    # 기록이 앞 기록보다 오래됐어도 두 기록의 tick 차이는 이 값보다 작을 수 있다.
CONVERSION = re.compile(r'%(?:(%)|([-+ #0]*)(\d*)(?:\.(\d*))?([diuxXcps]))')
ANSWER = 3.0                                        # seconds in which a device names its image
                                                    # 장치가 이미지 이름을 알리는 시간(초)
SHF_ALLOC = 2


# ---- texts
# 텍스트

class Texts:
    """The texts of one image: a kwelf.Elf, or None."""

    def __init__(self, elf):
        self.elf = elf
        self.sections = [s for s in elf.sections if s.name == SECTION] if elf else []
        self.memory = [s for s in elf.sections if s.flags & SHF_ALLOC and s.type != kwelf.SHT_NOBITS and s.name != SECTION] if elf else []

    def _string(self, sections, address):
        for s in sections:
            if s.addr <= address < s.addr + s.size:
                data = self.elf.contents(s)
                start = address - s.addr
                end = data.find(b'\0', start)
                return data[start:end if end >= 0 else None].decode('utf-8', 'replace')
        return None

    def format(self, number):
        """The text of a number of the dictionary, or None."""
        return self._string(self.sections, number)

    def string(self, address):
        """What stands for the argument of %s."""
        found = self._string(self.memory, address)
        return f'<{address:#x}>' if found is None else found


def fill(form, values, texts):
    """The message: `form` in the form of printf with the arguments, 32-bit numbers. What does not fit stays visible: a
    conversion without an argument as it is, arguments without a conversion behind the text."""
    left = list(values)

    def one(m):
        percent, flags, width, precision, kind = m.groups()
        if percent:
            return '%'
        if not left:
            return m.group()
        value = left.pop(0)
        if kind == 'p':
            return f'{f"{value:#x}":{"<" if "-" in flags else ">"}{width or 0}}'
        if kind in 'di':
            value -= (value & 0x80000000) << 1
        if kind == 'c':
            value, precision = chr(value & 0xFF), None
        if kind == 's':
            value = texts.string(value)
        if kind in 'cs':
            flags = '-' * ('-' in flags)
        return f'%{flags}{width}{"" if precision is None else "." + precision}{kind}' % value
    text = CONVERSION.sub(one, form)
    return text + (' <more arguments: ' + ' '.join(f'{v:#x}' for v in left) + '>' if left else '')


# ---- records
# 기록

class Clock:
    """The time of the history: 23 bits of ticks per record, whose clock may be that of a run before. It counts from the start
    marker of its run; `known` is False while none has come."""

    def __init__(self):
        self.last, self.ticks, self.known = None, 0, False

    def at(self, tick):
        if self.last is not None:
            step = (tick - self.last) % (1 << TICK_BITS)
            if step >= (1 << TICK_BITS) - DISORDER:
                step -= 1 << TICK_BITS
            self.ticks += step
        self.last = tick
        return self.ticks

    def start(self, tick):
        self.last, self.ticks, self.known = tick, 0, True


class Decoder:
    """Lines in, entries out: a dict for each record, notice of lost records and start of the firmware. files: ELF files in
    which the images are looked for. resets: {number: name}. say(text): for the person at the terminal, once for each image."""

    def __init__(self, files, resets, say):
        self.files, self.resets, self.say = files, resets, say
        self.known = {}                                     # first bytes of a build id -> (Texts, tick_hz or None)
                                                            # 빌드 ID의 앞부분 바이트별 (Texts, tick_hz 또는 None)
        self.build, self.texts, self.tick_hz = b'', Texts(None), None
        self.history = Clock()
        self.told = set()

    def image(self, build, tick_hz=None):
        """From here on the lines come from the image whose build id begins with these bytes."""
        if self.build[:len(build)] != build or not self.build:
            if build not in self.known:
                found = ident.find_elf(build, self.files)
                block = ident.in_bytes(b''.join(found[1].contents(s) for name in ('.kw_info', '.note.gnu.build-id')
                                                for s in found[1].sections if s.name == name)) if found else None
                self.known[build] = Texts(found[1] if found else None), block.tick_hz if block else None
            self.build = build
            self.texts, self.tick_hz = self.known[build]
        self.tick_hz = tick_hz or self.tick_hz

    def text(self, form, values):
        """The message of a record: `form` is the last field of its line."""
        if isinstance(form, Text):
            return fill(form, values, self.texts) + (' ...' if form.cut else '')
        number = int(form, 16)
        if number == GONE:
            return fill('<string gone>', values, self.texts)
        found = self.texts.format(number)
        if found is None:
            if self.build not in self.told:
                self.told.add(self.build)
                self.say('nothing before these records says which image has written them' if not self.build else
                         f'{self.texts.elf.path}: no text {number:#x}' if self.texts.elf else
                         f'no ELF file with the build id {self.build.hex()}: name it with --elf or --release')
            return fill(f'<text {number:#x}>', values, self.texts)
        return fill(found, values, self.texts)

    def entry(self, line):
        """The dict of a line, or None: it is not of the log. ValueError: a line that no log writes."""
        if line.type == 'V':
            who = ident.from_line(line)
            self.image(who.build_id, who.tick_hz)
            return None
        if line.type == 'O':
            return {'lost': line.number(0)}
        if line.type not in 'LH':
            return None
        if not 3 <= len(line.fields) <= 10:
            raise ValueError(f'a record with {len(line.fields)} fields')
        tick, place, *values = [line.number(i) for i in range(len(line.fields) - 1)]
        form, old = line.fields[-1], line.type == 'H'
        if not 1 <= place & 15 <= len(LEVELS):
            raise ValueError(f'level {place & 15}')
        if not isinstance(form, Text) and line.number(len(line.fields) - 1) == BOOT:
            if len(values) != 2:
                raise ValueError('a start marker without its two arguments')
            if values[0]:
                self.image(values[0].to_bytes(4, 'big'))
            if old:
                self.history.start(tick)
            return {'start': f'{values[0]:08x}', 'reset': self.resets.get(values[1], f'reason {values[1]}'), 'history': old}
        ticks = self.history.at(tick) if old else tick
        return {'time': ticks / self.tick_hz if self.tick_hz else None, 'ticks': ticks, 'level': LEVELS[(place & 15) - 1],
                'core': place >> 4, 'text': self.text(form, values), 'history': old, 'sure': not old or self.history.known}


def shown(e):
    """An entry as a line of text."""
    if 'lost' in e:
        return f'--- {e["lost"]} records lost ---'
    if 'start' in e:
        return f'--- start of image {e["start"]}, reset: {e["reset"]} ---'
    if e['time'] is None:
        when = f'tick {e["ticks"]}'
    else:
        ms = round(e['time'] * 1000)
        when = f'{"-" * (ms < 0)}{abs(ms) // 1000}.{abs(ms) % 1000:03}'
    return f'[{"" if e["sure"] else "~"}{when}] {e["level"]} c{e["core"]} {e["text"]}'


# ---- the command
# 명령

def entries(device, decoder, history=False, damage=None):
    """The entries of a device or of a captured console, until the stream ends. A device is asked for its image first; what it
    says before its answer waits for that. history: then for the records that it still has. damage: a list that gets the
    reason for every line that was dropped."""
    reader, waiting, asked = Reader(), None, device.now()
    damage = [] if damage is None else damage
    dropped = 0
    if not isinstance(device, FileLink):
        device.write(b'\x03version\r')                      # Ctrl-C: what somebody has typed before is dropped
                                                            # Ctrl-C를 누르면 앞서 입력한 내용은 버린다.
        waiting = []
    while True:
        data = device.read(0.2)
        items = reader.feed(data or b'')
        damage += ['check'] * (reader.damaged - dropped)
        dropped = reader.damaged
        lines = [x for x in items if isinstance(x, Line)]
        if waiting is not None:
            waiting += lines
            at = next((i for i, x in enumerate(waiting) if x.type == 'V'), None)
            if at is None and data is not None and device.now() - asked < ANSWER:
                continue
            lines = waiting if at is None else [waiting[at], *waiting[:at], *waiting[at + 1:]]
            waiting = None
            if history and data is not None:
                device.write(b'log\r')
        for x in lines:
            try:
                e = decoder.entry(x)
            except ValueError as problem:
                damage.append(str(problem))
                continue
            if e:
                yield e
        if data is None:
            return


def log(ctx, a):
    if a.history and a.file:
        raise Stop('--history asks a device; a captured console has what it has')
    if ctx.dry:
        return 0
    files = ident.candidates(a.elf, a.release)
    if a.emu:
        board, _, image = a.emu.partition(':')
        name, folder = runner.image_folder(ctx, board, image or None)
        files.append(os.path.join(folder, name + '.elf'))
    damage = []
    with open_link(ctx, a) as device:
        try:
            for e in entries(device, Decoder(files, {n: name.lower() for n, (name, _) in tables.read(ctx.root, 'reset').items()}, ctx.say), a.history, damage):
                print(json.dumps(e, ensure_ascii=False) if a.json else shown(e), flush=True)
        finally:
            if damage:
                ctx.say(f'{len(damage)} damaged lines were left out')
    return 0
