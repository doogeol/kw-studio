#!/usr/bin/env python3
"""Runs test firmware (tests/target/) on QEMU and compares what it leaves behind.

  run_qemu.py MACHINE FIRMWARE.elf [name=value ...]
    MACHINE         of qemu-system-arm: mps2-an385, mps2-an386, mps2-an500, netduino2
    shift=<n>[,<n>...]  one run each; an instruction takes 2^n ns, so the ticks fall on other instructions. Default 5: 32 ns,
                    nearly the 40 ns of the 25 MHz of the MPS2
    ram=no          the data RAM in use is not filled with 0xA5 before the start (QEMU would fill it again at every reset)
    block=<field>:<value>[,...]     information block of the stage before (kw/boot_share.h) with these fields; the CRC fits,
                    unless crc is among them. block=no: none. Default: a valid block of a chip with one core
    entry=reset     the CPU starts at kw_reset, not through a vector table at address 0: for an image in another place.
                    entry=<symbol>: at this function
    exit=<code>     exit code that the firmware must write (default 0)
    expect=<symbol>:<value>[,...]   32-bit variables of the firmware and the values they must have at the end; <symbol>
                    may be an array element, a[1]; the value + means "not 0", <n and >n a comparison
    text=<text>[|<text>...]  what the firmware must have written to its UART or to the console of the host, in this order;
                    \\n for a line end
    input=<text>    what comes in at the first UART, from the start on, as fast as the firmware takes it
    stack=no        do not judge how much of the handler and idle stacks was used
    files=<path>[,...]  each into the PSRAM of the machine, 64 KB apart: a word with its size, then the file
    output=<path>   writes what the UART and the host console got into this file
    limit=<s>       seconds of CPU that QEMU may take, default 20 (a run takes less than 1)

Time in the machine is counted in instructions (-icount), not in seconds: a run gives the same result on a slow or a paused
computer. One process, one thread, no network, no display; its process group ends with the script.

Exit status: 0 good, 1 bad, 77 no qemu-system-arm."""
import os
from pathlib import Path
import re
import resource
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', '..', 'scripts'))
from kwcli.runner import stage_qemu_modules                                     # noqa: E402
from kwcli.run import Stop                                                      # noqa: E402
from kwemu.elf import Elf                                                       # noqa: E402

QEMU = 'qemu-system-arm'
NAMES = ('shift', 'ram', 'block', 'entry', 'exit', 'expect', 'text', 'input', 'stack', 'files', 'output', 'limit')
PSRAM = {'mps2-an500': 0x60000000}                                              # 16 MB: Arm DAI 0500, memory map
    # 16 MB는 Arm DAI 0500의 메모리 맵을 따른다.
PSRAM_ELSE = 0x21000000                                                         # Arm DAI 0385D, table 3-1
    # Arm DAI 0385D의 표 3-1
# The USART of these machines throws away what arrives while it is off: the input would be gone before the firmware has started.
# So the firmware says when it is on, and stands still until the first byte is there (tests/target/qemu/uart_input.h).
# 이 머신들의 USART는 꺼진 동안 들어온 데이터를 버리므로 미리 보낸 입력은 펌웨어가 시작되기 전에 사라진다. 그래서 펌웨어는 USART를
# 켰다고 알린 뒤 첫 바이트가 도착할 때까지 기다린다(tests/target/qemu/uart_input.h).
INPUT_WAITS = {'netduino2': b'ready\n'}
FILL = 0xA5                                                                     # of RAM before the start
    # 시작 전 RAM 값
STACKS = ('kw_arch_hstack', 'kw_arm_istack')
INFO = 4                                                                        # information block: kw/boot_share.h
    # 정보 블록은 kw/boot_share.h를 본다.
INFO_FIELDS = {'version': (0, 4), 'rom': (4, 4), 'medium': (8, 1), 'reset': (9, 1), 'cores': (10, 1), 'flags': (11, 1),
               'bl1_how': (13, 1), 'fw_how': (15, 1), 'clk_hz': (24, 4), 'crc': (28, 4)}
INFO_USUAL = {'version': 1, 'rom': 0x4B7F0001, 'medium': 4, 'reset': 1, 'cores': 1, 'fw_how': 4}
WALL = 900                                                                      # seconds: a paused process is not a hung one
    # 초 단위다. 일시 정지된 프로세스를 멈춰 버린 것으로 보지 않는다.


class Image:
    """An ELF file of the build with its load image, facts (KW_DT_*) and options (without KW_CFG_)."""

    def __init__(self, path):
        folder = os.path.dirname(os.path.abspath(path))
        self.name = os.path.basename(path)[:-4]
        self.load, self.elf = os.path.abspath(path)[:-4] + '.bin', Elf(path)
        with open(os.path.join(folder, 'gen', 'devicetree_facts.h'), encoding='utf-8') as f:
            self.facts = {n: int(v, 0) for n, v in re.findall(r'^#define (KW_DT_\w+)\s+(0x[0-9a-fA-F]+|\d+)', f.read(), re.M)}
        with open(os.path.join(folder, 'kw_autoconf.cmake'), encoding='utf-8') as f:
            text = dict(re.findall(r'set\(CFG_(\w+) "([^"]*)"\)', f.read()))
        self.options = {n: int(v) if re.fullmatch(r'-?\d+', v) else v for n, v in text.items()}


def info_block(fields):
    block = bytearray(32)
    for name, value in {**INFO_USUAL, **fields}.items():
        at, size = INFO_FIELDS[name]
        block[at:at + size] = value.to_bytes(size, 'little')
    if 'crc' not in fields:
        block[28:] = struct.pack('<I', zlib.crc32(bytes(block[:28])))
    return bytes(block)


def qemu(machine, shift, folder, more, cpu_limit, given=''):
    """Runs the machine in `folder`. Returns (exit status or the reason of the end, output)."""
    command = [QEMU, '-M', machine, '-display', 'none', '-monitor', 'none', '-serial', 'stdio', '-parallel', 'none',
               '-nic', 'none', '-icount', f'shift={shift},sleep=off', '-semihosting-config', 'enable=on,target=native,arg=save',
               *more]

    def limits():
        resource.setrlimit(resource.RLIMIT_CPU, (cpu_limit, cpu_limit + 1))
        resource.setrlimit(resource.RLIMIT_CORE, (0, 0))

    sign = INPUT_WAITS.get(machine) if given else None
    with open(os.path.join(folder, 'input'), 'wb') as file:
        file.write(given.encode())
    with open(os.path.join(folder, 'output'), 'w+b') as out, open(os.path.join(folder, 'input'), 'rb') as file:
        child = subprocess.Popen(command, cwd=folder, stdin=subprocess.PIPE if sign else file, stdout=out, stderr=subprocess.STDOUT,
                                 start_new_session=True, preexec_fn=limits)

        def end(*_):
            try:
                os.killpg(child.pid, signal.SIGKILL)
            except (ProcessLookupError, PermissionError):
                pass
        for sig in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
            signal.signal(sig, lambda *_: (end(), sys.exit(1)))
        try:
            if sign:
                give_later(child, sign, given.encode(), os.path.join(folder, 'output'))
            status = child.wait(WALL)
        except subprocess.TimeoutExpired:
            status = f'no end within {WALL} s'
        finally:
            end()
            child.wait()
        out.seek(0)
        text = out.read(65536).decode(errors='replace')
    if status in (-signal.SIGXCPU, -signal.SIGKILL):
        status = f'no end within {cpu_limit} s of CPU time'
    return status, text


def give_later(child, sign, given, output):
    """Writes the input when the firmware has written `sign`."""
    end = time.monotonic() + WALL
    while child.poll() is None and time.monotonic() < end:
        with open(output, 'rb') as f:
            if sign in f.read():
                try:
                    child.stdin.write(given)
                    child.stdin.close()
                except BrokenPipeError:                                         # it has ended meanwhile
                    # 그사이 자식 프로세스가 종료됐다.
                    pass
                return
        time.sleep(0.002)


def compare(have, want):
    if want == '+':
        return have != 0
    if want[0] in '<>':
        return have < int(want[1:], 0) if want[0] == '<' else have > int(want[1:], 0)
    return have == int(want, 0)


def one_run(machine, image, options, shift):
    """Returns (list of what is wrong, text about the run)."""
    base, table = image.facts['KW_DT_DATA_RAM_BASE'], image.elf.symbol('kw_vectors')
    wrong, seen = [], []
    with tempfile.TemporaryDirectory(prefix='kwqemu-') as folder:
        manifest = Path(image.load).with_name('qemu-modules.txt')
        if manifest.is_file():
            try:
                stage_qemu_modules(manifest, folder)
            except (OSError, Stop) as error:
                return [str(error)], ''
        more = ['-device', f'loader,file={image.load},addr={table:#x},force-raw=on']
        in_use = image.elf.symbol('__kw_data_free_start') - base
        before = bytearray([FILL]) * in_use if options.get('ram') != 'no' else bytearray()
        if options.get('block') != 'no' and before:
            fields = {n: int(v, 0) for n, v in (x.split(':') for x in filter(None, options.get('block', '').split(',')))}
            before[INFO:INFO + 32] = info_block(fields)
        if before:
            with open(os.path.join(folder, 'before'), 'wb') as f:
                f.write(before)
            more += ['-device', f'loader,file=before,addr={base:#x},force-raw=on']
        if options.get('entry'):
            entry = image.elf.symbol('kw_reset' if options['entry'] == 'reset' else options['entry'])
            if entry is None:
                return [f'{options["entry"]}: no such function'], ''
            more += ['-device', f'loader,addr={entry | 1:#x},cpu-num=0']
        for i, path in enumerate(filter(None, options.get('files', '').split(','))):
            at = PSRAM.get(machine, PSRAM_ELSE) + 0x10000 * i
            more += ['-device', f'loader,addr={at:#x},data={os.path.getsize(path)},data-len=4',
                     '-device', f'loader,file={os.path.abspath(path)},addr={at + 4:#x},force-raw=on']
        status, text = qemu(machine, shift, folder, more, int(options.get('limit', '20')),
                            options.get('input', '').replace('\\n', '\n'))
        if 'output' in options:
            with open(options['output'], 'w', encoding='utf-8', newline='') as f:
                f.write(text)
        try:
            with open(os.path.join(folder, 'ram'), 'rb') as f:
                ram = f.read()
            with open(os.path.join(folder, 'end'), 'rb') as f:
                code, msp, psp, control, _, vtor, _, _ = struct.unpack('<8I', f.read())
        except (OSError, struct.error):
            return [f'the firmware did not end: {status if isinstance(status, str) else f"exit status {status}"}; output: '
                    f'{text[-600:]!r}'], ''

    def var(name, index=0):
        at = image.elf.symbol(name)
        at = None if at is None else at + 4 * index - base
        return None if at is None or not 0 <= at <= len(ram) - 4 else struct.unpack_from('<i', ram, at)[0]

    want = int(options.get('exit', '0'), 0)
    if code != want:
        record = image.elf.symbol('kw_last_fault')
        fault = f'; last fault: {ram[record - base:record - base + 84].hex()}' if record and var('kw_fault_count') else ''
        wrong.append(f'exit code {code:#x}, not {want:#x}{fault}')
    if vtor != table:
        wrong.append(f'VTOR is {vtor:#x}, the vector table at {table:#x}')
    size, top = image.options['HANDLER_STACK_SIZE'], image.elf.symbol('kw_arch_hstack') + image.options['HANDLER_STACK_SIZE']
    if not top - size < msp <= top:
        wrong.append(f'MSP {msp:#x} is not in the handler stack {top - size:#x}..{top:#x}')
    at = 0
    for part in options['text'].replace('\\n', '\n').split('|') if options.get('text') else ():
        at = text.find(part, at)
        if at < 0:
            wrong.append(f'{part!r} is not in the output {text[-300:]!r}')
            break
        at += len(part)
    if before:
        for name in STACKS:
            at = image.elf.symbol(name)
            if at is None:
                continue
            whole = image.elf.sizes[name]
            data = ram[at - base:at - base + whole]
            used = whole - next((i for i, x in enumerate(data) if x != FILL), whole)
            seen.append(f'{name} {used}/{whole}')
            if used > 0.75 * whole and options.get('stack') != 'no':
                wrong.append(f'{used} of {whole} bytes of {name} were used')
    for item in filter(None, options.get('expect', '').split(',')):
        name, index, value = re.fullmatch(r'(\w+)(?:\[(\d+)\])?:(\+|[<>]?-?\w+)', item).groups()
        have = var(name, int(index or 0))
        if have is None:
            wrong.append(f'{name}: no such variable')
            continue
        seen.append(f'{item.split(":")[0]} = {have}')
        if not compare(have, value):
            wrong.append(f'{item.split(":")[0]} is {have}, expected {value}')
    return wrong, f'exit code {code:#x}; {", ".join(seen)}'


def main(args):
    options = dict(x.split('=', 1) for x in args[2:] if '=' in x)
    if len(args) < 2 or len(options) != len(args) - 2 or not set(options) <= set(NAMES):
        print(__doc__)
        return 2
    if not shutil.which(QEMU):
        print(f'no {QEMU}')
        return 77
    image, bad = Image(args[1]), 0
    for shift in options.get('shift', '5').split(','):
        before = resource.getrusage(resource.RUSAGE_CHILDREN)
        wrong, text = one_run(args[0], image, options, int(shift))
        after = resource.getrusage(resource.RUSAGE_CHILDREN)
        cpu = after.ru_utime + after.ru_stime - before.ru_utime - before.ru_stime
        for line in wrong:
            print(f'  {line}')
        print(f'{"FAILED" if wrong else "ok    "} {image.name} on {args[0]}, shift {shift}, {cpu:.2f} s: {text}', flush=True)
        bad += bool(wrong)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
