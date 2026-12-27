"""kw status: what the command status of a device says (subsys/diag/kw_status.c), as tables. Numbers become names here: threads
and cores get their load from two samples, devices, queues and counters their names from the ELF file of the image."""
import json
import os
import re

import kwelf

from . import ident, runner, tables
from .link import open_link
from .mline import Text
from .run import Stop

STT_FILE = 4
TRIES = 3
MEMORY = {1: 'heap', 2: 'queue', 3: 'modules'}      # KW_DIAG_MEM_* of include/kw/diag.h
                                                    # include/kw/diag.h의 KW_DIAG_MEM_*
RECORD = ('none', 'new', 'saved')
LEVELS = ('normal', 'safe', 'last')                 # KW_RECOVERY_*
                                                    # KW_RECOVERY_* 복구 수준
# Word of a $KS line: names of its numbers. A device that is newer may send more, which are ignored.
# $KS 행의 단어별 숫자 이름이다. 최신 장치가 더 보내는 값은 무시한다.
FIELDS = {
    'up': 'tick cores faults abnormal_starts crash_record crash_age recovery_level',
    'boot': 'rom start slots reject bl1_version',
    'core': 'core online switches ready idle_ticks',
    'thr': 'object place stack_size stack_unused switches run_ticks',
    'dev': 'index object state error',
    'sup': 'id period left',
    'mem': 'kind object size now mark',
}
NAMED = ('thr', 'sup')                              # those with a string at the end
                                                    # 끝에 문자열이 있는 항목


class Incomplete(Exception):
    """A sample with lines that got lost."""


def parse(lines):
    """{'V': Identity or None, 'up': {...}, 'boot': {...} or None, 'core': [...], .., 'N': {index: count}} of the lines of one
    answer; Incomplete if the end is missing or does not count what came. Lines of other types and of unknown words count,
    too, as the device counts them."""
    s = {'V': None, 'up': None, 'boot': None, 'N': {}, **{w: [] for w in FIELDS if w not in ('up', 'boot')}}
    count = 0
    for line in lines:
        word = line.fields[0] if line.type == 'S' and line.fields else None
        try:
            if line.type == 'V':
                s['V'] = ident.from_line(line)
            elif word == 'up':
                s['up'], count = _numbers(line, 'up'), 0        # what came before belongs to an answer that was cut off
                                                                # 앞서 온 내용은 중간에 잘린 응답에 속한다.
                s.update({'boot': None, 'N': {}, **{w: [] for w in FIELDS if w not in ('up', 'boot')}})
            elif s['up'] is None:
                continue
            elif word == 'end':
                if line.number(1) != count:
                    raise Incomplete(f'{count} of {line.number(1)} lines arrived')
                return s
            elif line.type in 'SN':
                count += 1
                if line.type == 'N':
                    first, *values = line.numbers()
                    s['N'].update({first + i: v for i, v in enumerate(values)})
                elif word == 'boot':
                    s['boot'] = _numbers(line, word)
                    s['boot']['board'] = line.number(6)
                elif word in FIELDS:
                    s[word].append(_numbers(line, word))
        except (ValueError, TypeError) as e:
            raise Incomplete(f'a line that does not fit: {e}') from None
    raise Incomplete('the end is missing' if s['up'] else 'no $KS line')


def _numbers(line, word):
    names = FIELDS[word].split()
    row = {name: line.number(1 + i) for i, name in enumerate(names)}
    if None in row.values():
        raise ValueError(f'{line} has fewer than {len(names)} numbers')
    if word in NAMED:
        if not isinstance(line.fields[-1], Text):
            raise ValueError(f'{line} has no name')
        row['name'] = str(line.fields[-1])
    return row


def sample(device):
    """The parsed answer of the device, asked for three times at most; Stop with status 1 if none is complete."""
    why = ''
    for _ in range(TRIES):
        lines = ident.ask(device, 'status', lambda line: line.type == 'S' and line.fields[:1] == ['end'])
        try:
            return parse(lines)
        except Incomplete as e:
            why = str(e)
    raise Stop(f'{device.name}: no complete answer to the command "status" ({why}). It needs KW_CFG_DIAG_SHELL=1; if lines get '
               'lost, check the connection', 1)


# ---- names
# 이름

class Names:
    """Symbols of an ELF file by address. Without one everything has its number."""

    def __init__(self, elf=None):
        self.objects, self.counters = {}, {}
        if not elf:
            return
        low, high = elf.symbol('__kw_cnt_start'), elf.symbol('__kw_cnt_end')
        source = ''
        for y in elf.symbols:                               # the local symbols of a file follow its STT_FILE entry
                                                            # 파일의 지역 심볼은 STT_FILE 항목 뒤에 온다.
            if y.type == STT_FILE:
                source = y.name
            elif y.type == 1 and y.shndx and y.shndx < 0xFF00:             # STT_OBJECT, in a section
                # 섹션 안의 STT_OBJECT
                if low is not None and low <= y.value < high:
                    self.counters[(y.value - low) // 4] = f'{y.name} ({source})'
                self.objects.setdefault(y.value, y.name)

    def object(self, address):
        return self.objects.get(address)

    def device(self, row):
        name = self.object(row['object'])
        return name.removeprefix('kw_dev_') if name else f'device {row["index"]}'

    def counter(self, i):
        return self.counters.get(i, f'counter {i}')


def names_of(ctx, a, who):
    """Names from the file of --elf that has the build id of the device; with --emu the image that runs is one, too."""
    files = list(a.elf or ())
    if getattr(a, 'emu', None):
        board, _, image = a.emu.partition(':')
        name, folder = runner.image_folder(ctx, board, image or None)
        files.append(os.path.join(folder, name + '.elf'))
    found = ident.find_elf(who.build_id if who else b'', files)
    if a.elf and not found:
        ctx.say(f'no file of --elf has the build id {who.build_id.hex() if who else "of the device"}: no names')
    return Names(found[1] if found else None)


# ---- what the numbers mean
# 숫자의 의미

def difference(new, old):
    return (new - old) & 0xFFFFFFFF


def loads(new, old):
    """({core: load}, {thread object: load}) between two samples of the same run, 0..1; ({}, {}) if the device has started
    again or no time has passed. A thread that is new since the first sample has none."""
    ticks = difference(new['up']['tick'], old['up']['tick'])
    if not 0 < ticks < 1 << 31:
        return {}, {}
    idle = {r['core']: r['idle_ticks'] for r in old['core']}
    run = {(r['object'], r['name']): r['run_ticks'] for r in old['thr']}
    limit = lambda x: min(max(x, 0.0), 1.0)                 # noqa: E731   the lines of a sample are not read in one moment
    return ({r['core']: limit(1 - difference(r['idle_ticks'], idle[r['core']]) / ticks) for r in new['core'] if r['core'] in idle},
            {r['object']: limit(difference(r['run_ticks'], run[r['object'], r['name']]) / ticks)
             for r in new['thr'] if (r['object'], r['name']) in run})


class Report:
    """A sample in words. result(): for --json; text(): the tables."""

    def __init__(self, ctx, s, names, before=None):
        self.root, self.s, self.names = ctx.root, s, names
        self.cores, self.threads = loads(s, before) if before else ({}, {})
        self.errors = tables.read(ctx.root, 'result')
        self.states = tables.read(ctx.root, 'device')

    def table(self, name, number):
        row = tables.read(self.root, name).get(number)
        return row[0].lower().replace('_', ' ') if row else f'{number:#x}'

    def error(self, number):
        number = number - (1 << 32) if number >> 31 else number
        return 'KW_' + self.errors[number][0] if number in self.errors else str(number)

    def boot(self):
        b = self.s['boot']
        if not b:
            return None
        part = lambda word, i: b[word] >> (24 - 8 * i) & 0xFF                   # noqa: E731
        reject = tables.read(self.root, 'reject')
        return {'chip': b['rom'] >> 16, 'rom_version': b['rom'] & 0xFFFF, 'board': b['board'],
                'medium': self.table('medium', part('start', 0)), 'reset': self.table('reset', part('start', 1)),
                'cores': part('start', 2), 'flags': part('start', 3),
                'bl1': {'slot': part('slots', 0), 'how': self.table('how', part('slots', 1)), 'version': b['bl1_version']},
                'firmware': {'slot': part('slots', 2), 'how': self.table('how', part('slots', 3))},
                'slots': {i + 1: reject.get(part('reject', i), (0, f'code {part("reject", i):#04x}'))[1] for i in range(4)}}

    def result(self):
        s, up, who = self.s, self.s['up'], self.s['V']
        threads = [{'name': t['name'], 'object': t['object'], 'state': self.table('thread', t['place'] >> 16), 'prio': t['place'] >> 8 & 0xFF,
                    'core': t['place'] & 0xFF, 'stack_size': t['stack_size'], 'stack_used': t['stack_size'] - t['stack_unused'],
                    'switches': t['switches'], 'run_ticks': t['run_ticks'], 'load': self.threads.get(t['object'])} for t in s['thr']]
        return {'format': 1,
                'image': {**who._asdict(), 'build_id': who.build_id.hex()} if who else None,
                'up': {**up, 'crash_record': RECORD[min(up['crash_record'], 2)],
                       'recovery_level': LEVELS[min(up['recovery_level'], 2)]},
                'boot': self.boot(),
                'cores': [{**c, 'load': self.cores.get(c['core'])} for c in s['core']],
                'threads': threads,
                'devices': [{'name': self.names.device(d), 'index': d['index'], 'state': self.state(d['state']),
                             'error': self.error(d['error']) if d['error'] else None} for d in s['dev']],
                'clients': s['sup'],
                'memory': [{'kind': MEMORY.get(m['kind'], str(m['kind'])), 'name': self.names.object(m['object']) or f'{m["object"]:#x}',
                            'size': m['size'], 'now': m['now'], 'mark': m['mark']} for m in s['mem']],
                'counters': {self.names.counter(i): n for i, n in sorted(s['N'].items()) if n}}

    def state(self, number):
        return self.states[number][0].lower() if number in self.states else str(number)

    def text(self):
        r, out = self.result(), []
        up, boot, who = r['up'], r['boot'], self.s['V']
        percent = lambda x: '-' if x is None else f'{100 * x:.1f}%'             # noqa: E731
        if who:
            built = f'chip 0x{who.chip:04X}, board 0x{who.board:04X}' if who.chip else 'a board without boot ids'
            out.append(f'image     version {who.image_version}, build id {who.build_id.hex()}..., commit {ident.commit(who)}, '
                       f'kw-rtos {ident.dotted(who.kw_version)}, for {built}')
        seconds = f' ({up["tick"] / who.tick_hz:.1f} s)' if who and who.tick_hz else ''
        out.append(f'running   {up["tick"]} ticks{seconds}, {up["cores"]} core{"s" * (up["cores"] != 1)}, faults: {up["faults"]}')
        crash = up['crash_record']
        if crash != 'none':
            age = up['crash_age']
            crash += ', of ' + ('this run' if age == 0 else 'the run before' if age == 1 else f'{age} runs ago' if age < 127
                                else 'a run long ago')
        out.append(f'crashes   record: {crash}; abnormal starts in a row: {up["abnormal_starts"]}; recovery level: {up["recovery_level"]}')
        if boot:
            board = '' if boot['board'] is None else f', board 0x{boot["board"]:04X}'
            out.append(f'device    chip 0x{boot["chip"]:04X}{board}, ROM version {boot["rom_version"]}, {boot["cores"]} core{"s" * (boot["cores"] != 1)}')
            loader = f'{boot["bl1"]["how"]}, slot {boot["bl1"]["slot"]}, version {boot["bl1"]["version"]}' if boot['bl1']['slot'] else 'none'
            out.append(f'start     reset: {boot["reset"]}; medium: {boot["medium"]}; loader: {loader}; firmware: {boot["firmware"]["how"]}, '
                       f'slot {boot["firmware"]["slot"]}')
            out += [f'  slot {i}  {text}' for i, text in boot['slots'].items() if text not in ('slot not examined', 'slot started')]
        out += table(('core', 'load', 'ready', 'switches', 'idle ticks'),
                     [(str(c['core']) + ('' if c['online'] else ' (off)'), percent(c['load']), c['ready'], c['switches'], c['idle_ticks'])
                      for c in r['cores']])
        out += table(('thread', 'state', 'prio', 'core', 'load', 'stack used', 'of', 'switches', 'run ticks'),
                     [(t['name'] or f'{t["object"]:#x}', t['state'], t['prio'], '-' if t['core'] == 0xFF else t['core'], percent(t['load']),
                       t['stack_used'], t['stack_size'], t['switches'], t['run_ticks']) for t in r['threads']])
        out += table(('device', 'state', 'error'), [(d['name'], d['state'], d['error'] or '') for d in r['devices']])
        out += table(('supervised', 'id', 'period', 'left'), [(c['name'], c['id'], c['period'], c['left']) for c in r['clients']])
        out += table(('memory', 'kind', 'size', 'free/used now', 'least free/most used'),
                     [(m['name'], m['kind'], m['size'], m['now'], m['mark']) for m in r['memory']])
        out += table(('counter', 'value'), list(r['counters'].items()))
        return '\n'.join(out)


def table(head, rows):
    """Lines of a table, the first column to the left; nothing for no rows."""
    if not rows:
        return []
    cells = [[str(c) for c in row] for row in (head, *rows)]
    width = [max(len(row[i]) for row in cells) for i in range(len(head))]
    left = [i == 0 or any(not re.match(r'^[-\d(]', row[i]) for row in cells[1:] if row[i]) for i in range(len(head))]
    return [''] + ['  '.join(c.ljust(w) if at_left else c.rjust(w) for c, w, at_left in zip(row, width, left)).rstrip() for row in cells]


# ---- the command
# 명령

def again(ctx, device, a, first):
    """Sample after sample, with the loads in between, until the stream ends or Ctrl-C."""
    names, before = names_of(ctx, a, first['V']), first
    while True:
        end = device.now() + a.watch
        while (left := end - device.now()) > 0:
            if device.read(min(left, 0.2)) is None:             # keeps the pipe of a program empty, too
                                                                # 프로그램의 파이프도 비워 둔다.
                return 0
        s = sample(device)
        if s['V'] and before['V'] and s['V'].build_id != before['V'].build_id:
            names = names_of(ctx, a, s['V'])
        show(Report(ctx, s, names, before), a)
        before = s


def show(report, a):
    print(json.dumps(report.result(), indent=None if a.watch else 1) if a.json else report.text() + '\n' * bool(a.watch), flush=True)


def status(ctx, a):
    if ctx.dry:
        return 0
    with open_link(ctx, a) as device:
        s = sample(device)
        if a.watch:
            return again(ctx, device, a, s)
        show(Report(ctx, s, names_of(ctx, a, s['V'])), a)
    return 0
