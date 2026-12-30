#!/usr/bin/env python3
"""Runs firmware of board qemu_m3_c16 on a QEMU with machine kw-emu-m3 (third_party/qemu-kw-emu-m3): up to 16 Cortex-M3 cores.

  run_qemu_smp.py FIRMWARE.elf                  the console of the firmware is this terminal, until it ends or Ctrl-C
  run_qemu_smp.py FIRMWARE.elf name=value ...   a test: what the firmware leaves behind is compared
    mode=mt         every core is a thread of this computer: the cores really run at the same time, and no run is like
                    another (default)
    mode=icount     one thread runs the cores in turn and counts instructions as time: the same run every time
    shift=<n>[,<n>...]  with mode=icount: one run each; an instruction of any core takes 2^n ns, default 0. All cores share
                    this time: 16 of them get 62 million instructions a second each with 0, 8 million with 3
    repeat=<n>      so many runs, default 1
    seconds=<n>     for a firmware without an end: it is stopped after that time, or after its last expected text, and
                    then looked at. It must not have ended before
    exit=<code>     exit code that the firmware must write, default 0. exit=bad: its own checks must fail, a code of
                    1 to 0xFFF: for an image with a planted fault
    expect=<symbol>:<value>[,...]   32-bit variables and the values they must have at the end; a[1] is an element, a[*]
                    every element that the array has; + means "not 0", <n and >n a comparison
    text=<text>[|<text>...]  what the console must show, in this order
    command=<line>  send one shell command after the first prompt
    abba=<array>:<A>:<B>[:<limit>]  summarize four blocks of latency samples in A-B-B-A order (us).
                    Fail if either p99 is greater than the optional limit.
    limit=<s>       seconds that a run may take, default 120
    ack=yes         the SMP block keeps a request until its core takes it back (KW_SOC_EMU_IPI_ACK)

QEMU is built on demand by scripts/kwqemu_build.py unless $KW_QEMU_SMP names an existing binary. The number of cores and the sizes of the
RAM come from the build of the image. tests/target/kernel/stub.S starts it; the compiler of $KW_ARM_GCC, or
arm-none-eabi-gcc, assembles the stub.

Exit status: 0 good, 1 bad, including QEMU setup errors. Without name=value that of QEMU: 0 if the firmware ended with 0."""
import contextlib
import json
import os
import re
import signal
import socket
import statistics
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
sys.path.insert(0, HERE)
from run_qemu import Image, compare                                             # noqa: E402
from kwqemu_build import MACHINE, resolve as find_qemu                           # noqa: E402

STUB = os.path.join(ROOT, 'tests', 'target', 'kernel', 'stub.S')
NAMES = ('mode', 'shift', 'repeat', 'seconds', 'exit', 'expect', 'text', 'limit', 'ack', 'command', 'abba')


def make_stub(folder):
    out = os.path.join(folder, 'stub.elf')
    subprocess.run([os.environ.get('KW_ARM_GCC') or 'arm-none-eabi-gcc', '-mcpu=cortex-m0', '-mthumb', '-nostdlib', '-Wa,--defsym,ONE_THREAD=1',
                    '-Wl,-Ttext=0,--entry=0,--fatal-warnings', '-o', out, STUB], check=True)
    return out


def check_wiring(image):
    """Catch stale ELFs generated before kwdt checked the QEMU-specific compatibles."""
    facts = image.facts
    base = facts.get('KW_DT_IPI_REG_BASE', 0)
    if base != 0x40001000:
        raise ValueError(f'{image.name}: {MACHINE} IPI at 0x40001000, image uses {base:#010x}')
    if any(name in facts for name in ('KW_DT_VSYNC_IRQ', 'KW_DT_CAPTURE_IRQ', 'KW_DT_VBLANK_REG_BASE')):
        if 'KW_DT_IPI_IRQ_COUNT' not in facts or image.options['NUM_CORES'] != 16 or not image.options.get('IRQ_AFFINITY'):
            raise ValueError(f'{image.name}: frame-irq needs 16 cores, packet IPI and IRQ affinity')
        for label, addr, line in (('VSYNC', 0x40010000, 3), ('CAPTURE', 0x40010040, 11)):
            prefix = f'KW_DT_{label}_'
            if (facts.get(prefix + 'REG_BASE'), facts.get(prefix + 'REG_SIZE'), facts.get(prefix + 'IRQ')) != (addr, 64, line):
                raise ValueError(f'{image.name}: {label} needs 64 bytes at {addr:#010x} and IRQ {line}')
        if 'KW_DT_VBLANK_REG_BASE' in facts and (
                facts['KW_DT_VBLANK_REG_BASE'], facts.get('KW_DT_VBLANK_REG_SIZE')) != (0x40010080, 128):
            raise ValueError(f'{image.name}: VBLANK needs 128 bytes at 0x40010080')
    generated = os.path.join(os.path.dirname(image.load), 'gen', 'devicetree_generated.h')
    if os.path.exists(generated):
        with open(generated, encoding='utf-8') as f:
            match = re.search(r'^#define KW_DT_EMU_CONSOLE_IRQ\s+(\d+)', f.read(), re.M)
        if match:
            line = int(match[1])
            cpu = line % image.options['NUM_CORES'] if image.options.get('IRQ_AFFINITY') else image.options.get('IRQ_CORE', 0)
            if line or cpu:
                raise ValueError(f'{image.name}: {MACHINE} console IRQ 0 on CPU 0, image uses IRQ {line} on CPU {cpu}')


def qemu_for(image):
    check_wiring(image)
    return find_qemu(packet='KW_DT_IPI_IRQ_COUNT' in image.facts, frame='KW_DT_VSYNC_IRQ' in image.facts,
                     vblank='KW_DT_VBLANK_REG_BASE' in image.facts)


def command(qemu, image, stub, options, shift):
    facts = image.facts
    machine = (f'{MACHINE},code-ram-size={facts["KW_DT_CODE_RAM_SIZE"]},data-ram-size={facts["KW_DT_DATA_RAM_SIZE"]},'
               f'cpu-hz={image.options["CPU_HZ"]},ipi-irq={facts["KW_DT_IPI_IRQ"]},ipi-ack={"on" if options.get("ack") == "yes" else "off"}')
    if 'KW_DT_IPI_IRQ_COUNT' in facts:
        machine += ',ipi-packet=on'
    if 'KW_DT_VSYNC_IRQ' in facts:
        machine += ',frame-irq=on'
    if 'KW_DT_VBLANK_REG_BASE' in facts:
        machine += ',vblank=on'
    mode = ['-icount', f'shift={shift},sleep=off', '-accel', 'tcg'] if options.get('mode') == 'icount' else \
        ['-accel', 'tcg,thread=multi']
    # A core that the image does not know would wait in the stub for ever and keep a processor of this computer busy.
    # 이미지가 모르는 코어는 스텁에서 끝없이 기다리며 이 컴퓨터의 프로세서 하나를 계속 쓴다. 그래서 코어 수를 이미지에 맞춘다.
    return [qemu, '-M', machine, '-smp', str(image.options['NUM_CORES']), *mode, '-display', 'none', '-nic', 'none',
            '-kernel', stub, '-device', f'loader,file={image.load},addr={image.elf.symbol("kw_vectors"):#x},force-raw=on']


class Qmp:
    """The control channel of QEMU: one JSON object in a line each way."""

    def __init__(self, sock):
        self.sock, self.file = sock, sock.makefile('rb')

    def next(self):
        line = self.file.readline()
        return json.loads(line) if line else None

    def ask(self, name, **arguments):
        self.sock.sendall(json.dumps({'execute': name, 'arguments': arguments}).encode() + b'\n')
        while (answer := self.next()) is not None:
            if 'error' in answer:
                raise RuntimeError(f'{name}: {answer["error"]["desc"]}')
            if 'return' in answer:
                return answer['return']
        raise EOFError(name)


def machine_run(argv, folder, base, size, options):
    """Runs QEMU until the firmware ends or its time is over and saves the RAM. (code or reason, console, RAM or b'')"""
    ours, theirs = socket.socketpair()
    limit, stop_at = float(options.get('limit', '120')), options.get('seconds')
    parts = [p for p in options.get('text', '').replace('\\n', '\n').split('|') if p]
    paths = {n: os.path.join(folder, n) for n in ('console', 'said', 'ram')}
    line = options.get('command')
    serial = 'stdio' if line else 'file:console'
    with open(paths['said'], 'w+b') as said, (open(paths['console'], 'wb') if line else contextlib.nullcontext(said)) as console:
        child = subprocess.Popen([*argv, '-action', 'shutdown=pause', '-serial', serial, '-monitor', 'none',
                                  '-chardev', f'socket,id=qmp,fd={theirs.fileno()}', '-object', 'monitor-qmp,id=control,chardev=qmp'],
                                 cwd=folder, stdin=subprocess.PIPE if line else subprocess.DEVNULL,
                                 stdout=console, stderr=said, pass_fds=(theirs.fileno(),),
                                 start_new_session=True)
        theirs.close()

        def end(*_):
            try:
                os.killpg(child.pid, signal.SIGKILL)
            except (ProcessLookupError, PermissionError):
                pass
        for sig in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
            signal.signal(sig, lambda *_: (end(), sys.exit(1)))

        def read(name):
            try:
                with open(paths[name], 'rb') as f:
                    return f.read().decode(errors='replace')
            except OSError:
                return ''

        def code():
            m = re.search(r'^kw-emu-m3: exit 0x([0-9a-f]{8})$', read('said'), re.M)
            return int(m.group(1), 16) if m else None
        why, ram = None, b''
        try:
            ours.settimeout(60)
            qmp = Qmp(ours)
            qmp.next()                                                          # the greeting
            # 첫인사
            qmp.ask('qmp_capabilities')
            begin = time.monotonic()
            while why is None and child.poll() is None:
                past = time.monotonic() - begin
                why = code()
                if line and 'kw> ' in read('console'):
                    child.stdin.write(line.encode() + b'\r')
                    child.stdin.flush()
                    line = None
                if why is None and stop_at and (past > float(stop_at) or parts and find_all(read('console'), parts) is None):
                    why = 'stopped'
                elif why is None and past > limit:
                    why = f'no end within {limit:g} s'
                time.sleep(0.02)
            if child.poll() is None:
                qmp.ask('stop')
                qmp.ask('pmemsave', val=base, size=size, filename='ram')
                qmp.ask('quit')
                with open(paths['ram'], 'rb') as f:
                    ram = f.read()
        except (OSError, EOFError, RuntimeError, ValueError) as e:
            why = f'QEMU: {e or type(e).__name__}; {read("said")[-400:]}'
        finally:
            ours.close()
            end()
            child.wait()
            if child.stdin:
                child.stdin.close()
        return why if why is not None else f'QEMU ended: {read("said")[-400:]}', read('console'), ram


def find_all(text, parts):
    """None if the parts are there in this order, else the first that is missing."""
    at = 0
    for part in parts:
        at = text.find(part, at)
        if at < 0:
            return part
        at += len(part)
    return None


def latency(image, spec, ram, wrong, seen):
    """Merge the outer and inner blocks separately. Percentiles use nearest rank."""
    match = re.fullmatch(r'(\w+):(\w+):(\w+)(?::(\d+))?', spec)
    if not match:
        wrong.append(f'invalid abba={spec}')
        return
    name, a, b, limit = match.groups()
    at, size = image.elf.symbol(name), image.elf.sizes.get(name, 0)
    base = image.facts['KW_DT_DATA_RAM_BASE']
    if at is None or not size or size % 16 or not ram or at < base or at + size > base + len(ram):
        wrong.append(f'{name}: need four complete blocks of 32-bit samples')
        return
    values = struct.unpack_from(f'<{size // 4}I', ram, at - base)
    block = size // 16
    for label, samples in ((a, values[:block] + values[-block:]), (b, values[block:-block])):
        data = sorted(samples)
        n = len(data)
        p95, p99 = (data[(p * n + 99) // 100 - 1] for p in (95, 99))
        seen.append(f'{label} n={n} median={statistics.median(data):g} p95={p95} p99={p99} '
                    f'max={data[-1]} us over_1ms={sum(x > 1000 for x in data)}')
        if limit and p99 > int(limit):
            wrong.append(f'{label} p99 {p99} us exceeds {limit} us')


def judge(image, options, why, text, ram):
    """(what is wrong, what was seen)"""
    base, wrong, seen = image.facts['KW_DT_DATA_RAM_BASE'], [], []
    want = options.get('exit', '0')
    if want == 'bad':
        said = why if isinstance(why, str) else f'exit code {why:#x}'
        return [] if isinstance(why, int) and 0 < why < 0x1000 else [f'no check has failed: {said}'], said
    if options.get('seconds'):
        if why != 'stopped':
            wrong.append(f'it should run on: {why if isinstance(why, str) else f"exit code {why:#x}"}')
    elif why != int(want, 0):
        wrong.append(f'{why if isinstance(why, str) else f"exit code {why:#x}"}, not exit code {int(want, 0):#x}')
    missing = find_all(text, [p for p in options.get('text', '').replace('\\n', '\n').split('|') if p])
    if missing is not None:
        wrong.append(f'{missing!r} is not in the output')
    if 'abba' in options:
        latency(image, options['abba'], ram, wrong, seen)
    for item in filter(None, options.get('expect', '').split(',')):
        name, index, value = re.fullmatch(r'(\w+)(?:\[(\d+|\*)\])?:(\+|[<>]?-?\w+)', item).groups()
        at = image.elf.symbol(name)
        if at is None or not ram:
            wrong.append(f'{name}: {"no such variable" if at is None else "no RAM to look at"}')
            continue
        places = range(image.elf.sizes[name] // 4) if index == '*' else [int(index or 0)]
        have = [int.from_bytes(ram[at - base + 4 * i:at - base + 4 * i + 4], 'little', signed=True) for i in places]
        seen.append(f'{item.split(":")[0]} = {" ".join(map(str, have))}')
        if not have or not all(compare(x, value) for x in have):
            wrong.append(f'{item.split(":")[0]} is {" ".join(map(str, have))}, expected {value}')
    return wrong, f'{why if isinstance(why, str) else f"exit code {why:#x}"}; {", ".join(seen)}'


def main(args):
    options = dict(x.split('=', 1) for x in args[1:] if '=' in x)
    if not args or args[0] in ('-h', '--help') or len(options) != len(args) - 1 or not set(options) <= set(NAMES) or \
            options.get('mode', 'mt') not in ('mt', 'icount'):
        print(__doc__)
        return 2
    image, bad = Image(args[0]), 0
    try:
        qemu = qemu_for(image)
    except ValueError as error:
        print(f'kwqemu: {error}', file=sys.stderr)
        return 1
    with tempfile.TemporaryDirectory(prefix='kwqemu-') as folder:
        stub = make_stub(folder)
        if not options:
            try:
                return subprocess.call([*command(qemu, image, stub, options, 0), '-serial', 'stdio', '-monitor', 'none'])
            except KeyboardInterrupt:                                           # QEMU got it as well
                # QEMU에도 같은 신호가 갔다.
                return 130
        shifts = options.get('shift', '0').split(',') if options.get('mode') == 'icount' else ['0']
        for shift in shifts:
            for _ in range(int(options.get('repeat', '1'))):
                with tempfile.TemporaryDirectory(dir=folder) as place:
                    begin = time.monotonic()
                    why, text, ram = machine_run(command(qemu, image, stub, options, shift), place, image.facts['KW_DT_DATA_RAM_BASE'],
                                                 image.facts['KW_DT_DATA_RAM_SIZE'], options)
                    wrong, seen = judge(image, options, why, text, ram)
                for line in wrong:
                    print(f'  {line}')
                if wrong:
                    print(f'  console: {text[-1500:]!r}')
                how = f'shift {shift}' if options.get('mode') == 'icount' else 'mt'
                print(f'{"FAILED" if wrong else "ok    "} {image.name}, {image.options["NUM_CORES"]} cores, {how}, '
                      f'{time.monotonic() - begin:.1f} s: {seen}', flush=True)
                bad += bool(wrong)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
