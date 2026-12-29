#!/usr/bin/env python3
"""What the ways cost that a program goes most often (tests/target/paths/), against budgets.tsv.

  test_paths.py BOARD STUB FIRMWARE MODULE [--cc COMPILER] [--table] [--measured] [--json FILE] [--cpu NAME]
  test_paths.py --doc FILE [--check] [JSON...]

MODULE: the files MODULE.kwm and MODULE.elf of the loadable program. One line of budgets.tsv is one path on one board:

  limits         cycles, masked (longest stretch with interrupts masked, in cycles), bytes (of all functions on the way): a
                 measurement above one fails, one more than 15 % below prints "tighten". They hold for the compiler of the
                 first line; with another one they are not compared.
  exact numbers  jumps through a pointer, locks, reads of the state object of the device: a value that differs fails, up
                 or down, with every compiler. A repeated test, a second lock or a wrapper costs few cycles, but shows here.

The window of a path is everything between the first instruction in front of the call, the set-up of its arguments, and the
instruction behind its return. "line to handler" starts when the line becomes pending, "byte to its reader and back" when a
byte has arrived at the UART. The devices of the classes are the C models of ../kernel/drv_hw.py; "reads" counts the state
objects of all devices.

--table     prints the measurements; --measured  prints lines for budgets.tsv: limits 2 % above the measurement, at least 4
--doc       writes the page of the documentation from the results of all boards (--json). With --check it only compares the
            rows, columns and exact numbers of FILE with budgets.tsv, not the cycles.
Exit status: 0 good, 1 a path is outside its budget or the firmware has failed, 2 usage, 77 no host compiler for the models."""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, '..', 'kernel')]
from drv_hw import DrvHw, library                                               # noqa: E402
from kwrun import Board, Elf, EmuError, Image                                   # noqa: E402
from tracer import Tracer                                                       # noqa: E402

LIMITS, EXACT = ('cycles', 'masked', 'bytes'), ('jumps', 'locks', 'reads')
COLUMNS = LIMITS + EXACT
MARGIN, LEAST, LOOSE = 0.02, 4, 0.15
NAMES = {'cycles': 'Cycles', 'masked': 'Masked', 'bytes': 'Bytes', 'jumps': 'Jumps', 'locks': 'Locks', 'reads': 'State reads'}
LOCKS = {'KW_ATOMIC_SWLOCK': 'software lock', 'KW_ATOMIC_SYNCLOCK': 'lock cell', 'KW_ATOMIC_NATIVE': 'exclusive accesses'}
LINE_ROW = 'line to handler'                                                    # ends at the first instruction of the handler
    # 핸들러의 첫 명령에서 끝난다.
BYTE_ROW = 'byte to its reader and back'
STATE = 4                                                                       # sizeof(struct kw_devstate)
    # sizeof(struct kw_devstate) 크기
SLICE = 32                                                                      # steps between two looks of the models at the time
    # 모델이 시간을 다시 확인할 때까지의 단계 수
IMPORT_ROW = 'import of a module, extra'                                        # what the call of a function costs more there
    # 그곳에서 함수 호출에 추가로 드는 비용


class Budgets:
    """budgets.tsv: {board: {path: {column: number}}} and the compiler of the measurements."""

    def __init__(self, path=os.path.join(HERE, 'budgets.tsv')):
        self.boards, self.compiler = {}, None
        with open(path, encoding='utf-8') as f:
            for number, line in enumerate(f, 1):
                line = line.rstrip('\n')
                if line.startswith('# compiler: '):
                    self.compiler = line[12:]
                if not line or line.startswith('#'):
                    continue
                cells = line.split('\t')
                if len(cells) != 3 + len(COLUMNS) or not cells[-1].strip():
                    raise SystemExit(f'{path}:{number}: expected {3 + len(COLUMNS)} columns, the last one the reason for the numbers')
                rows = self.boards.setdefault(cells[0], {})
                if cells[1] in rows:
                    raise SystemExit(f'{path}:{number}: second line for {cells[0]}, {cells[1]}')
                rows[cells[1]] = dict(zip(COLUMNS, map(int, cells[2:-1])))


def text_at(m, addr):
    out = bytearray()
    while (byte := m.read8(addr + len(out))) != 0:
        out.append(byte)
    return out.decode()


def functions_of(elf):
    """[(address, size, name)] of the functions of an ELF file."""
    return [(v & ~1, elf.sizes[n], n) for n, v in elf.symbols.items() if v & 1 and elf.sizes[n]]


class NoCompiler(Exception):
    pass


def measure(stub, firmware, module):
    """Runs the firmware. Returns {path: {column: number, 'functions': [name, ...]}} in the order of the calls."""
    image = Image(firmware)
    m = Board(stub, image, schedule='cycles')
    fw, symbol = m.fw, m.fw.symbol
    program = Elf(module + '.elf')
    with open(module + '.kwm', 'rb') as f:
        data = f.read()
    if len(data) > fw.sizes['path_file']:
        raise EmuError(f'{module}.kwm has {len(data)} bytes, path_file in paths.c {fw.sizes["path_file"]}')
    m.write_bytes(symbol('path_file'), data)
    m.set_var('path_file_size', len(data))
    word = symbol('kw_cur_up') or symbol('kw_cpus')             # several cores: `current` is the first member of a kw_cpu
                                                                # 코어가 여럿이면 current가 kw_cpu의 첫 멤버다.
    takes = [a for a in (symbol('kw_lock'), symbol('kw_spin_acquire')) if a] if image.cores > 1 else ()
    if image.cores > 1 and len(takes) < 2:
        raise EmuError('kw_lock() or kw_spin_acquire() is no function of this image: the locks cannot be counted')
    tracer = Tracer(m, lambda: m.read32(word), takes, image.cores > 1)

    tracer.functions(functions_of(fw))
    with tempfile.TemporaryDirectory(prefix='kwpaths-') as out:
        models = library(out)
        if models is None:
            raise NoCompiler
        hw = DrvHw(m, image, models)

    for i in range(fw.sizes['kw_devices'] // 4):                # the state object: fourth member of struct kw_device
                                                                # 상태 객체는 struct kw_device의 네 번째 멤버다.
        tracer.watch(m.read32(m.var('kw_devices', i) + 12), STATE)

    def pend():                                                 # like hardware, during the NOP of run_line(): 1 cycle
                                                                # 하드웨어처럼 run_line()의 NOP 도중에 처리한다. 1사이클이다.
        m.cores[0].set_pending(m.var('path_line'))
        return 1
    tracer.on_start[LINE_ROW] = pend
    tracer.ends_at[LINE_ROW] = symbol('pathdev_isr') & ~1

    def arrive():                                               # the same with the line of the UART
                                                                # UART 라인에도 같은 작업을 한다.
        if hw.feed(b'x') != 1:
            raise EmuError('the UART had no room for a byte')
        hw.sim.tick()
        return 1
    tracer.on_start[BYTE_ROW] = arrive

    # The tables of the firmware and of the module are complete when the first path is called.
    # 첫 경로를 호출할 때 펌웨어와 모듈의 테이블이 모두 완성돼 있다.
    for _ in range(20_000_000 // SLICE):
        why = m.run(SLICE, until=symbol('path_call'))
        if why == 'max_steps' and m.cores[0].pc == symbol('path_call') & ~1:    # with its last step; the next run would go past it
            # 마지막 단계까지 포함한다. 한 번 더 실행하면 지나친다.
            why = 'until'
        if why != 'max_steps':
            break
        hw.sim.tick()
    if why != 'until':
        raise EmuError(f'the firmware has not come to its first path: {why}, exit code {m.exit_code}, {hw.sim.violations[:3]}')
    order, where = [], list(functions_of(fw))
    for table in range(2):
        rows, count = m.var('path_rows', table), m.var('path_counts', table)
        if table:
            base = rows - program.symbol('rows')
            where += [(base + a, size, name) for a, size, name in functions_of(program)]
        for i in range(count):
            order.append(text_at(m, m.read32(rows + 16 * i)))
            tracer.calls[m.read32(rows + 16 * i + 8) & ~1] = order[-1]
    hw.sim.run(20_000_000, SLICE)
    if m.exit_code != 0 or hw.sim.violations:
        raise EmuError(f'exit code {m.exit_code}, row {m.var("failed_row")}, {hw.sim.violations[:3]}')
    out = {}
    for name in order:
        r = tracer.results[name]
        gone = {(a, size, n) for a, size, n in where for pc in r['addresses'] if a <= pc < a + size}
        out[name] = {'cycles': r['cycles'], 'masked': r['masked'], 'bytes': sum(size for _, size, _ in gone),
                     **{c: r[c] for c in EXACT}, 'functions': sorted(n for _, _, n in gone)}
    here, there = out['kw_sem_give'], out['kw_sem_give, module']        # the same function by BL and through a literal
        # 같은 함수를 BL과 리터럴 두 방식으로 호출한다.
    out[IMPORT_ROW] = {**{c: there[c] - here[c] for c in COLUMNS}, 'functions': there['functions']}
    return out


def compare(board, budgets, have, compiler):
    """Prints what is wrong and returns the number of failures."""
    bad, want = [], budgets.boards.get(board, {})
    if list(want) != list(have):
        bad.append(f'the lines of {board} in budgets.tsv are {list(want)}, the paths of the firmware {list(have)}')
    limits = compiler is None or compiler == budgets.compiler
    if not limits:
        print(f'  the limits belong to "{budgets.compiler}", this is "{compiler}": only jumps, locks and state reads are compared')
    for name, row in have.items():
        budget = want.get(name)
        if budget is None:
            continue
        for column in EXACT:
            if row[column] != budget[column]:
                bad.append(f'{name}: {row[column]} {column}, expected {budget[column]}, through {", ".join(row["functions"])}')
        for column in LIMITS if limits else ():
            if row[column] > budget[column]:
                bad.append(f'{name}: {row[column]} {column}, at most {budget[column]}, through {", ".join(row["functions"])}')
            elif row[column] < budget[column] * (1 - LOOSE) and budget[column] - row[column] > LEAST:
                print(f'  tighten {name}: {row[column]} {column}, budget {budget[column]}')
    for line in bad:
        print('  ' + line)
    return len(bad)


def table(rows, columns=COLUMNS):
    width = max(map(len, rows))
    return '\n'.join([' ' * width + ''.join(f'{NAMES[c]:>13s}' for c in columns),
                      *(f'{n:{width}s}' + ''.join(f'{r[c]:13d}' for c in columns) for n, r in rows.items())])


def limit(value):
    return value + max(LEAST, int(value * MARGIN)) if value else 0


# ---- the page of the documentation ------------------------------------------------------------------------------------
# ---- 문서 페이지
HEAD = '''<!-- Generated: tests/emu/paths/test_paths.py --doc (target doc-paths). Do not edit. -->
# Cost of the most frequent calls

Measured on the simulator `scripts/kwemu`: zero wait states, nobody else active, `-Os`, {compiler}. No chip was used.
A path is everything from the set-up of the arguments in the caller to the instruction behind the return.

- **Cycles**, **Masked** (the longest stretch with interrupts masked, in cycles), **Bytes** (all functions on the way).
- **Jumps** through a pointer, **Locks** (outermost lock sections) and **State reads** (of the state object of the device)
  are exact numbers: the test `emu.paths` fails when one of them changes.

The rows of the device classes contain the work of the drivers (`xuart`, `xspi`, `xqspi`, `spi_nor`, `xwdt`, `xtimer`, `pl080`), but no
time of the hardware: the FIFO of the UART has room, and a byte on the wires of SPI takes less than one look at the status.
The rows of `kw_emmc_*` are the work of the subsystem and its guards (`subsys/emmc`, `drivers/mmc/mmc_core.c`) on a host that does nothing.
For `kw_flash_read 16 B` the unqualified row uses a fixed device pointer. `fixed` uses a compile-time handle.
`pointer` and `handle` reuse the device selected by name before the measurement. Lookup, get and put are excluded.

A row `frame` is one frame of a trigger (`kw/kw_trig.h`), from software that raises the line of its source to the return of the
handler; the functions of its list and of its jobs are empty.

The cycles of the Cortex-M3 are those of its manual. Where that gives a range they are nearly always its upper end, and
the refill after a taken branch is an estimate: a chip may be a little faster.'''


def page(results, budgets):
    out = [HEAD.format(compiler=budgets.compiler), '\n## Cycles on all boards\n']
    boards = [b for b in budgets.boards if b in results]
    out += ['| Path | ' + ' | '.join(results[b]['what'] for b in boards) + ' |', '|---|' + '---|' * len(boards)]
    out += [f'| {name} | ' + ' | '.join(str(results[b]['paths'][name]['cycles']) for b in boards) + ' |'
            for name in budgets.boards[boards[0]]] if boards else []
    for board, rows in budgets.boards.items():
        if board not in results:
            raise SystemExit(f'no results of board {board}: build its target path-report')
        have = results[board]
        out += [f'\n## {board}: {have["what"]}\n', '| Path | ' + ' | '.join(NAMES[c] for c in COLUMNS) + ' |',
                '|---|' + '---|' * len(COLUMNS)]
        out += [f'| {name} | ' + ' | '.join(str(have['paths'][name][c]) for c in COLUMNS) + ' |' for name in rows]
    return '\n'.join(out) + '\n'


def check_page(path, budgets):
    """Rows, columns and exact numbers of the committed page against budgets.tsv: a list of differences."""
    with open(path, encoding='utf-8') as f:
        parts = re.split(r'^## ([\w-]+): .*$', f.read(), flags=re.M)
    have, bad = dict(zip(parts[1::2], parts[2::2])), []
    if list(have) != list(budgets.boards):
        bad.append(f'boards {list(have)}, budgets.tsv has {list(budgets.boards)}')
    for board, text in have.items():
        lines = [[c.strip() for c in line.strip('|').split('|')] for line in text.split('\n') if line.startswith('|')]
        if lines[0] != ['Path', *(NAMES[c] for c in COLUMNS)]:
            bad.append(f'{board}: columns {lines[0]}')
            continue
        rows = {line[0]: tuple(map(int, line[1 + len(LIMITS):])) for line in lines[2:]}
        want = {n: tuple(r[c] for c in EXACT) for n, r in budgets.boards.get(board, {}).items()}
        bad += [f'{board}, {n}: {rows.get(n)}, budgets.tsv {want.get(n)}' for n in {**want, **rows} if rows.get(n) != want.get(n)]
    return bad


def doc(a, budgets):
    if a.check:
        bad = check_page(a.doc, budgets)
        for line in bad:
            print(f'{a.doc}: {line}')
        if bad:
            print('write it anew: target doc-paths')
        return 1 if bad else 0
    results = {}
    for file in a.args:
        with open(file, encoding='utf-8') as f:
            r = json.load(f)
        results[r['board']] = r
    text = page(results, budgets)
    os.makedirs(os.path.dirname(os.path.abspath(a.doc)), exist_ok=True)
    with open(a.doc, 'w', encoding='utf-8') as f:
        f.write(text)
    return 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('args', nargs='*')
    p.add_argument('--cc', help='the compiler of the firmware')
    p.add_argument('--cpu', default='', help='for the page')
    p.add_argument('--table', action='store_true')
    p.add_argument('--measured', action='store_true')
    p.add_argument('--json')
    p.add_argument('--doc')
    p.add_argument('--check', action='store_true')
    a = p.parse_args()
    budgets = Budgets()
    if a.doc:
        return doc(a, budgets)
    if len(a.args) != 4:
        p.error('expected BOARD STUB FIRMWARE MODULE')
    board, stub, firmware, module = a.args
    compiler = None
    if a.cc:
        compiler = subprocess.run([a.cc, '--version'], capture_output=True, text=True, check=True).stdout.split('\n')[0]
    try:
        have = measure(stub, firmware, module)
    except EmuError as e:
        print(f'FAILED {board}: {e}')
        return 1
    except NoCompiler:
        print('no C compiler of the host')
        return 77
    if a.json:
        o = Image(firmware).options
        cores = f'{o["NUM_CORES"]} cores, {LOCKS[o["ATOMIC_BACKEND"]]}' if o['NUM_CORES'] > 1 else 'one core'
        with open(a.json, 'w', encoding='utf-8') as f:
            json.dump({'board': board, 'what': f'{a.cpu}, {cores}', 'compiler': compiler, 'paths': have}, f, indent=1)
    if a.measured:
        for name, r in have.items():
            print('\t'.join([board, name, *(str(limit(r[c])) for c in LIMITS), *(str(r[c]) for c in EXACT), 'first measurement']))
        return 0
    if a.table:
        print(table(have))
        return 0
    bad = compare(board, budgets, have, compiler)
    print(f'{"FAILED" if bad else "ok    "} {board}: {len(have)} paths')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
