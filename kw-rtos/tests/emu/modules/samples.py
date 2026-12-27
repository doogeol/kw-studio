"""The image modhost with the modules of samples/modules: what they have to do on a simulator.

Two parts, for two kinds of simulator:

  single_calls(check, host, files)    no scheduler, no interrupts: calls the emu_* functions of samples/modhost/main.c one by one.
                                      For test_modules_m0.py --modhost and, with another simulator, for emu_modules.py
  whole_image(check, start, files)    the image runs from its reset with the kernel; everything goes through its shell

`check(what, have, want=True)` counts and prints. `files` is read_modules(). A host has interrupts
masked, call(name, *args) -> signed number, symbol(name), read(address, size), write(address, data), run_thread(stack pointer)
and `data`, the address of 128 KB of RAM that the image does not know.

What is used of samples/modhost/main.c besides the emu_* functions: console_in[], console_in_put, console_in_got, shell_out[] and
shell_out_len, the console of its shell in memory."""
import glob
import os
import re
import struct
import zlib

KW_OK, KW_EINVAL, KW_ENOMEM, KW_EBUSY, KW_EEXIST, KW_ENOEXEC, KW_EVERSION = 0, -3, -6, -7, -8, -9, -10
ARENA_OFFSETS = (0, 8, 1000, 4096 + 16, 9000)
STATUS = '<16sIIiHHBB'                                          # kw_mod_status_t, without the 2 bytes at its end
                                                                # 끝의 2바이트를 뺀 kw_mod_status_t
STATUS_SIZE = 36
LIVE = 1
PROMPT = 'kw> '


def read_modules(folder):
    """{module name: bytes} of the .kwm files in a directory. The name is the one in the file."""
    files = {}
    for path in sorted(glob.glob(os.path.join(folder, '*.kwm'))):
        with open(path, 'rb') as f:
            data = f.read()
        files[data[24:40].split(b'\0')[0].decode('latin-1')] = data
    return files


def refit(data):
    """The file with the CRC that its contents need."""
    return data[:-4] + struct.pack('<I', zlib.crc32(data[:-4]))


def patch(data, at, new):
    """The file with other bytes at one place and the right CRC."""
    return refit(data[:at] + new + data[at + len(new):])


def flip(data, at):
    """The file with a damaged byte."""
    at %= len(data)
    return data[:at] + bytes([data[at] ^ 0x10]) + data[at + 1:]


class Calls:
    """The emu_* functions of modhost."""

    def __init__(self, host):
        self.host, self.call = host, host.call
        self.text, self.list, self.file = host.data, host.data + 0x1000, host.data + 0x2000

    def string(self, text, at=0):
        self.host.write(self.text + at, text.encode() + b'\0')
        return self.text + at

    def put(self, data):
        self.host.write(self.file, bytes(data))
        return self.file, len(data)

    def insmod(self, data, *args):
        """args: strings, the arguments of a program"""
        pointers = [self.string(a, 0x100 + 0x40 * i) for i, a in enumerate(args)]
        self.host.write(self.text + 0x80, struct.pack(f'<{len(args) + 1}I', *pointers, 0))
        return self.call('emu_insmod', *self.put(data), len(args), self.text + 0x80)

    def rmmod(self, name):
        return self.call('emu_rmmod', self.string(name))

    def lsmod(self):
        """[(name, base, size, exit code, version, refs, type, state)], newest first"""
        rows = []
        for i in range(self.call('emu_lsmod', self.list, 8)):
            r = struct.unpack(STATUS, self.host.read(self.list + i * STATUS_SIZE, struct.calcsize(STATUS)))
            rows.append((r[0].split(b'\0')[0].decode(), *r[1:]))
        return rows

    def typed(self, data):
        """What the shell answers to these characters."""
        self.call('emu_shell_feed', *self.put(data.encode() if isinstance(data, str) else data))
        size = struct.unpack('<I', self.host.read(self.host.symbol('shell_out_len'), 4))[0]
        return self.host.read(self.host.symbol('shell_out'), size).decode('utf-8', 'replace')


# ---- function by function ------------------------------------------------------------------------------------
# ---- 함수별 검사
def loads(check, fw, files, offset):
    """hello and counter in an arena that starts `offset` bytes later. Returns the address of the image of hello."""
    hello, counter = files['hello'], files['counter']
    free = fw.call('emu_boot', offset)
    check('nothing is loaded', fw.lsmod(), [])
    check('insmod hello', fw.insmod(hello), KW_OK)
    rows = fw.lsmod()
    check('lsmod', [(r[0], *r[4:]) for r in rows], [('hello', 3, 0, 1, LIVE)])
    base = rows[0][1] if rows else 0
    arena = fw.host.symbol('__kw_code_free_start') + offset
    check('it is in the arena', arena <= base and base + rows[0][2] <= fw.host.symbol('__kw_code_free_end'))
    check('the driver has registered its device', fw.call('emu_dev_present'), 1)
    check('string through a pointer', [fw.call('emu_dev_name_char', i) for i in (0, 4)], [ord('h'), ord('o')])
    check('.data has its values', fw.call('emu_dev_call', 0, 5), 105)
    check('.data is written', fw.call('emu_dev_call', 0, 2), 107)
    check('.bss', [fw.call('emu_dev_call', 2, i) for i in (105 & 7, 107 & 7, 0)], [1, 1, 0])
    check('table of pointers', [fw.call('emu_dev_call', 1, i) for i in (1, 2)],
          [ord('o') * 256 + ord('n'), ord('t') * 256 + ord('w')])
    check('call into the kernel', fw.call('emu_dev_call', 3, 40), 40)       # the time stands still
        # 시간이 흐르지 않는다.
    check('64-bit division', fw.call('emu_dev_call', 4, 21), 21 * 1000003 // 7)
    check('end of the table of functions', fw.call('emu_dev_call', 9, 0), -1)

    check('the same name again', fw.insmod(hello), KW_EEXIST)
    check('pin', fw.call('emu_ref', base, 1), KW_OK)
    check('rmmod while pinned', fw.rmmod('hello'), KW_EBUSY)
    check('unpin', [fw.call('emu_ref', base, -1) for _ in range(2)], [KW_OK, KW_EINVAL])

    check('a program beside the driver', fw.insmod(counter, '4'), KW_OK)
    check('lsmod: both', [r[0] for r in fw.lsmod()], ['counter', 'hello'])
    stack = fw.call('emu_thread_sp', fw.string('counter')) & 0xFFFFFFFF
    check('the program has a thread', stack != 0)
    if stack:
        fw.host.run_thread(stack)                               # no exit code: for the kernel it is not the running thread
                                                                # 커널에서 현재 실행 중인 스레드가 아니므로 종료 코드가 없다.
    check('main() has run with its argument', fw.call('emu_last_report'), 26 * 4)
    check('rmmod counter', fw.rmmod('counter'), KW_OK)

    check('rmmod hello', fw.rmmod('hello'), KW_OK)
    check('exit() has run', (fw.call('emu_dev_present'), fw.call('emu_dev_call', 0, 1)), (0, -999))
    check('rmmod again', fw.rmmod('hello'), KW_EINVAL)
    check('memory returned', fw.call('emu_free_bytes'), free)
    for chunk in (1, 7, 64):
        check(f'in pieces of {chunk}', fw.call('emu_insmod_chunked', *fw.put(hello), chunk), KW_OK)
        check(f'in pieces of {chunk}: it works', fw.call('emu_dev_call', 0, 1), 101)
        check(f'in pieces of {chunk}: rmmod', fw.rmmod('hello'), KW_OK)
    check('memory returned again', fw.call('emu_free_bytes'), free)
    return base


def refusals(check, fw, hello):
    """Files that the loader refuses, and nothing of them stays."""
    free = fw.call('emu_boot', 0)
    words = struct.unpack_from('<H', hello, 4)[0]
    for what, data, want in (
            ('another CPU', patch(hello, 3, bytes([hello[3] ^ 1])), KW_EVERSION),
            ('another format', patch(hello, 2, b'\x01'), KW_EVERSION),
            ('no module file', patch(hello, 0, b'XX'), KW_ENOEXEC),
            ('damaged code', flip(hello, 100), KW_ENOEXEC),
            ('damaged fix-up', flip(hello, 40 + 4 * words), KW_ENOEXEC),
            ('truncated', hello[:-8], KW_ENOEXEC),
            ('something behind the end', hello + bytes(4), KW_ENOEXEC),
            ('header only', hello[:24], KW_ENOEXEC),
            ('empty', b'', KW_ENOEXEC),
            ('too large for the memory', patch(hello, 8, b'\xff\xff'), KW_ENOMEM)):
        check(what, fw.insmod(data), want)
        check(what + ': nothing stays', (fw.call('emu_dev_present'), fw.lsmod(), fw.call('emu_free_bytes')), (0, [], free))
    check('a good file still loads', (fw.insmod(hello), fw.rmmod('hello')), (KW_OK, KW_OK))


def shell(check, fw, files):
    """Modules over the same stream as the commands."""
    hello, shellcmd = files['hello'], files['shellcmd']

    def says(what, data, *parts):
        """The answer contains all parts, and the shell waits for the next command."""
        have = fw.typed(data)
        check(what, have if [p for p in (*parts, PROMPT) if p not in have] else 'as expected', 'as expected')
        return have

    fw.call('emu_boot', 16)
    fw.call('emu_shell_init')
    says('shell: help', 'help\r', 'insmod', 'lsmod')
    says('shell: unknown command', 'greet\r', 'command not found')
    waiting = fw.typed(f'insmod {len(hello)}\r')
    check('shell: insmod waits for the file', (f'send {len(hello)} bytes' in waiting, PROMPT in waiting), (True, False))
    says('shell: the file', hello, 'ok')
    check('shell: the driver works', fw.call('emu_dev_call', 0, 1), 101)
    says('shell: lsmod', 'lsmod\r', 'hello', 'driver', 'live')
    says('shell: the same name again', f'insmod {len(hello)}\r'.encode() + hello, 'already exists')
    says('shell: module with a command', f'insmod {len(shellcmd)}\r'.encode() + shellcmd, 'ok')
    says('shell: help has the command', 'help\r', 'greet')
    says('shell: the command', 'greet kw\r', 'hello kw from a module (call 1)')
    says('shell: the command again', 'greet\r', 'hello there from a module (call 2)')
    says('shell: lsmod, both', 'lsmod\r', 'shellcmd', 'hello')
    says('shell: rmmod', 'rmmod shellcmd\r', 'ok')
    says('shell: the command is gone', 'greet\r', 'command not found')
    says('shell: rmmod hello', 'rmmod hello\r', 'ok')
    check('shell: the device is gone', fw.call('emu_dev_present'), 0)
    says('shell: rmmod of an unknown module', 'rmmod hello\r', 'invalid argument')
    says('shell: damaged file', f'insmod {len(hello)}\r'.encode() + flip(hello, 60), 'not a valid module')
    says('shell: it goes on', 'echo still here\r', '\r\nstill here\r\n')

    check('files: a new disk', fw.call('emu_fs_init', 1), 0)
    size = re.search(r'of (\d+) bytes used', says('files: df', 'df\r'))
    check('files: df has the size of the disk', size is not None)
    says('files: mkdir', 'mkdir /mod\r', 'ok')
    says('files: put', b'put /note.txt 18\rline one\nline two\n', 'ok')
    says('files: cat', 'cat /note.txt\r', 'line one\r\nline two')
    says('files: put a module', f'put /mod/hello.kwm {len(hello)}\r'.encode() + hello, 'ok')
    says('files: ls', 'ls /mod\r', f'{len(hello)} hello.kwm')
    says('files: load of a missing file', 'load /mod/nope.kwm\r', 'no such file')
    says('files: load of another file', 'load /note.txt\r', 'not a valid module')
    says('files: load', 'load /mod/hello.kwm\r', 'ok')
    check('files: the driver works', fw.call('emu_dev_call', 0, 1), 101)
    says('files: load again', 'load /mod/hello.kwm\r', 'already exists')
    big = int(size[1]) + 2000 if size else 26000
    says('files: the disk is full', f'put /big {big}\r'.encode() + bytes(i * 13 & 0xFF for i in range(big)), 'no space left')
    says('files: the shell goes on', 'rm /big\r')

    says('files: rmmod', 'rmmod hello\r', 'ok')                 # the loader keeps its arena while a module is loaded
                                                                # 모듈이 로드돼 있는 동안 로더가 메모리 영역을 유지한다.
    fw.call('emu_boot', 16)                                     # the RAM keeps the disk, as flash does
                                                                # 플래시처럼 RAM에 디스크 내용이 남는다.
    fw.call('emu_shell_init')
    check('restart: nothing is loaded', fw.lsmod(), [])
    check('restart: the disk is still good', fw.call('emu_fs_init', 0), 0)
    check('restart: no stored module is refused', fw.call('emu_fs_autoload'), 0)
    check('restart: the driver works', fw.call('emu_dev_call', 0, 2), 102)
    says('restart: rmmod', 'rmmod hello\r', 'ok')


def single_calls(check, host, files):
    fw = Calls(host)
    bases = []
    for offset in ARENA_OFFSETS:
        check.where = f'arena + {offset}: '
        bases.append(loads(check, fw, files, offset))
    check.where = ''
    check('hello was at different addresses', len(set(bases)), len(bases))
    refusals(check, fw, files['hello'])
    shell(check, fw, files)


# ---- the whole image -----------------------------------------------------------------------------------------
# ---- 전체 이미지
class Terminal:
    """The console of modhost. `machine` is a kwemu Machine in which the start code of the image has run."""

    def __init__(self, machine, symbol):
        self.machine, self.symbol, self.said = machine, symbol, ''
        self.ring = symbol('console_in_put') and machine.elfs[-1].sizes['console_in']

    def run(self, until, steps):
        """Runs until until() is true; looks from time to time, because a look costs more than an instruction."""
        for _ in range(steps // 2000):
            if until():
                return True
            if self.machine.run(2000) != 'max_steps':
                break
        return until()

    def output(self):
        size = self.machine.read32(self.symbol('shell_out_len'))
        return self.machine.read_bytes(self.symbol('shell_out'), size).decode('utf-8', 'replace')

    def answer(self):
        """Runs until the shell has asked for a command and nobody has work -> what it has said"""
        if not self.run(lambda: PROMPT in self.output() and self.machine.cores[0].sleeping, 60_000_000):
            return self.output() + '<no prompt>'
        return self.output()

    def type(self, data):
        """Types a command, and the file behind it, as the console gets them -> the answer up to the next prompt"""
        data = data.encode() if isinstance(data, str) else data
        self.machine.write32(self.symbol('shell_out_len'), 0)
        while data:
            put = self.machine.read32(self.symbol('console_in_put'))
            part, data = data[:self.ring], data[self.ring:]
            for i, byte in enumerate(part):
                self.machine.write_bytes(self.symbol('console_in') + (put + i) % self.ring, bytes([byte]))
            put = put + len(part) & 0xFFFFFFFF
            self.machine.write32(self.symbol('console_in_put'), put)
            if not self.run(lambda put=put: self.machine.read32(self.symbol('console_in_got')) == put, 60_000_000):
                return self.output() + '<no input is taken>'
        return self.answer()


def whole_image(check, start, files):
    """start(machine or None): starts the image up to main(), in a new machine or again in this one, RAM as it is
    -> (machine, symbol)"""
    machine, symbol = start(None)
    terminal = Terminal(machine, symbol)

    def says(what, data, *parts):
        have = terminal.type(data) if data else terminal.answer()
        check(what, have if [p for p in (*parts, PROMPT) if p not in have] else 'as expected', 'as expected')
        return have

    def free():
        return re.search(r'(\d+) bytes free for modules', says('lsmod', 'lsmod\r'))[0]

    def report():
        return machine.cores[0].call(symbol('emu_last_report'))

    check.where = 'whole image: '
    says('first prompt', '')
    before = free()
    says('mkdir', 'mkdir /mod\r', 'ok')
    for name, data in files.items():
        program = data[18] == 2
        says(f'insmod {name}', f'insmod {len(data)}{" 3" if program else ""}\r'.encode() + data, 'ok')
        if program:                                             # it has ended; the shell releases it before the next prompt
                                                                # 이미 끝났으므로 다음 프롬프트 전에 셸이 해제한다.
            check(f'{name} has run', report(), 26 * 3)
            says('empty command', '\r')
        else:
            says(f'lsmod {name}', 'lsmod\r', name, 'driver', 'live')
            if name == 'shellcmd':
                says('its command', 'greet kw\r', 'hello kw from a module (call 1)')
            says(f'rmmod {name}', f'rmmod {name}\r', 'ok')
        check(f'{name}: memory returned', free(), before)
        says(f'put {name}', f'put /mod/{name}.kwm {len(data)}\r'.encode() + data, 'ok')
    says('run counter', 'run /mod/counter.kwm 3\r', 'counter: exit code 79')
    hello = files['hello']
    says('damaged file', f'insmod {len(hello)}\r'.encode() + flip(hello, 60), 'not a valid module')
    check('nothing stays', free(), before)

    # Another start: the RAM keeps the disk, and the firmware loads what is in /mod. One device is all that modhost takes.
    # 다시 시작한다. RAM에 디스크 내용이 남아 있어 펌웨어가 /mod에 있는 것을 로드한다. modhost는 장치 하나만 받는다.
    check.where = 'whole image, second start: '
    machine, symbol = start(machine)
    terminal = Terminal(machine, symbol)
    said = says('first prompt', '')
    owners = [n for n in files if n in ('hello', 'twofile')]
    check('modules that are refused', re.findall(r'/mod/(\w+)\.kwm: ', said), owners[1:])
    check('the program has run without argument', report(), 26)
    says('empty command', '\r')
    listed = says('lsmod', 'lsmod\r')
    check('modules that are loaded', sorted(n for n in files if n in listed),
          sorted(n for n in files if n != 'counter' and n not in owners[1:]))
