#!/usr/bin/env python3
"""A firmware is updated: tests/target/boot as machine code on scripts/kwemu, with the C models of an SPI controller and of a NOR
chip (tests/models, kwsim.py) and with this program as everything around the chip: power, watchdog, the sender of an image
(upload() of scripts/kwimg.py) and what runs before a firmware.

  run_update.py FIRMWARE update|no_block|kw_update [--out DIR] [--fault ignores_request|forgets_request]

update    starts from slot 3; receives an image that hangs, tries it, comes back; receives a good one, tries it, comes back
          without a confirmation; the good one once more, with the confirmation; it is still there after the power was off.
kw_update the same with "kw update" (scripts/kwcli/xfer.py) as the sender, in checked blocks: image upd_diag.
no_block  nobody has written an information block: one core, no updater.
--fault   the stage before the firmware does something wrong; the run is good if that is noticed.
Exit status: 0 good, 1 bad, 77 no compiler for the models."""
import argparse
import contextlib
import ctypes
import io
import os
import re
import shutil
import struct
import subprocess
import sys
import time
import zlib
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, '..', 'kernel')]
from kwrun import EmuError, Board, Image, bootstub, verdict                     # noqa: E402
from kwsim import KwSim                                                         # noqa: E402
import kwimg                                                                    # noqa: E402
from kwcli import commands, ident, link, run, xfer                              # noqa: E402

ROOT = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
INPUT = 0x40013000                                                              # tests/target/boot/app.c
    # tests/target/boot/app.c 참조
SLOTS = {3: 0x20000, 4: 0x90000}                                                # boot contract, 3: SPI NOR
    # 부트 규약 3절의 SPI NOR
NOR_SIZE, HZ = 1 << 24, 6_000_000
MEDIUM_NOR, HOW_CONFIRMED, HOW_TRIAL, HOW_LAST_RESORT = 3, 1, 2, 3              # include/kw/boot_share.h
    # include/kw/boot_share.h 참조
F_WDT = 4
HANG = b'\xfe\xe7' * 2                                                          # b . in Thumb code
    # Thumb 코드의 b . 명령


class Wrong(Exception):
    """The firmware has not done what it should."""


def models(out):
    """The shared library with the models, or None without a compiler."""
    cc = next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang') if c and shutil.which(c)), None)
    if not cc:
        return None
    os.makedirs(out, exist_ok=True)
    library = os.path.join(out, f'libnor-{os.getpid()}.so')
    sources = [os.path.join(ROOT, 'tests', 'models', f) for f in ('nor_chip_model.c', 'xspi_model.c', 'kw_regfile.c')]
    include = ['-I' + os.path.join(ROOT, *d.split('/')) for d in ('include', 'arch/sim', 'tests/models')]
    subprocess.run([cc, '-shared', '-fPIC', '-O1', '-std=c11', '-DKW_CPU_KIND=KW_CPU_KIND_HOST', '-DKW_CFG_SIM_BUS=1',
                    '-DKW_CFG_NUM_CORES=1', *include, *sources, '-o', library], check=True, timeout=120)
    return library


class World:
    def __init__(self, image, library, chip_id, fault=None):
        self.chip_id, self.fault, self.starts = chip_id, fault, []
        self.input, self.asked = bytearray(), None
        self.m = Board(None, image, direct=True)
        self.m.map_mmio(INPUT, 4, self.take, None)
        self.sim = KwSim(self.m, library, cycles_per_us=HZ // 1_000_000)
        self.nor = (ctypes.c_uint8 * NOR_SIZE)()
        self.sim.models.append(('array', self.nor, None, None, 0))              # so that attach() takes it for a link
            # attach()가 링크로 인식하도록 한다.
        lib = self.sim.lib
        lib.nor_chip_find.restype = ctypes.c_uint32
        self.chip = self.sim.attach('nor_chip', params=[lib.nor_chip_find(b'W25Q128JV')], link=[self.nor])
        with open(os.path.join(os.path.dirname(image.path), 'gen', 'devicetree_generated.h'), encoding='utf-8') as f:
            base = int(re.search(r'^#define KW_DT_SPI0_REG_BASE\s+(\w+)', f.read(), re.M)[1].rstrip('uU'), 0)
        self.sim.attach('xspi', base, 0x20, params=[100_000_000, 4, 16], link=[self.chip])
        self.m.on_sysreset = lambda machine: self.start(bootstub.SOFTWARE)

    def take(self, addr, size, core):
        return 0x100 | self.input.pop(0) if self.input else 0

    def say(self, text):
        print(f'  {self.now() / 1e6:7.2f} s  {text}', flush=True)

    def now(self):
        """Microseconds of the chip."""
        return self.m.cores[0].cycles // (HZ // 1_000_000)

    # ---- the stage before the firmware: a ROM without BL1, boot contract 4.1, from the bytes of the chip
    # ---- 펌웨어 이전 단계다. 부트 규약 4.1에 따라 BL1 없이 ROM이 칩에 담긴 바이트를 사용한다.
    def usable(self, slot):
        at = SLOTS[slot]
        data = bytes(self.nor[at:at + kwimg.SLOT_SIZE])
        facts = self.m.image.facts
        v = kwimg.verify(data, self.chip_id, 0, rom=1, code_ram=(facts['KW_DT_CODE_RAM_BASE'], facts['KW_DT_CODE_RAM_SIZE']))
        return None if v.code or not v.crc_fits else (kwimg.Header(data), data, kwimg.slot_state(data))

    def start(self, reason):
        """Any reset up to the first instruction of the firmware."""
        m = self.m
        magic, cmd, check = struct.unpack('<3I', m.read_bytes(m.share + bootstub.REQUEST, 12))
        valid = reason != bootstub.POWER_ON and magic == bootstub.REQUEST_MAGIC and check == cmd ^ 0xFFFFFFFF
        self.asked = (cmd >> 2 & 3) + 2 if valid and cmd >> 2 & 3 else None
        self.seconds = cmd >> 8 & 0xFF if valid else 0
        good = {slot: found for slot in SLOTS if (found := self.usable(slot))}
        if self.asked in good and self.fault != 'ignores_request':
            slot, how = self.asked, HOW_TRIAL
        else:
            sure = [s for s in good if good[s][2] == 'CONFIRMED']
            if not good:
                raise Wrong('no slot can be started')
            slot = max(sure or good, key=lambda s: good[s][0].version)
            how = HOW_CONFIRMED if sure else HOW_LAST_RESORT
        h, data, _ = good[slot]
        m.write_bytes(h.load_addr, data[kwimg.PAYLOAD_AT:kwimg.PAYLOAD_AT + h.payload_size])
        m.start(reason)                                                         # with bootstub.py, which takes the request
            # 요청을 받는 bootstub.py와 함께 쓴다.
        if self.fault == 'forgets_request':
            m.write_bytes(m.share + bootstub.REQUEST, bytes(12))
        trial = how == HOW_TRIAL
        bootstub.write_info(m, m.share, m.read_bytes(m.share + bootstub.INFO, bootstub.INFO_SIZE), rom=self.chip_id << 16 | 1,
                            medium=MEDIUM_NOR, fw_slot=slot, fw_how=how,
                            flags=(bootstub.F_REQ if self.asked else 0) | (F_WDT if trial and self.seconds else 0),
                            reject=int.from_bytes(bytes(0 if s < 3 else 1 if s == slot else 2 if s in good else 0x11
                                                        for s in (1, 2, 3, 4)), 'little'))
        self.starts.append((reason, slot, how))

    def power_on(self):
        self.sim.lib.nor_chip_power_cycle(self.chip)
        m, f = self.m, self.m.image.facts
        m.write_bytes(m.share, b'\xa5' * f['KW_DT_DATA_RAM_SIZE'])
        self.start(bootstub.POWER_ON)

    # ---- the console
    # ---- 콘솔
    def step(self, n=2000):
        why = self.sim.run(n)
        if why != 'max_steps':
            raise Wrong(f'the firmware has ended: {why}, exit code {self.m.exit_code}')

    def read(self, seconds):
        """The output since the last call; for upload(). The time is that of the chip."""
        end = self.now() + max(1, int(seconds * 1e6))        # a rest below 1 us is a wait, too: else the time stands still for the caller
                                                             # 1 us 미만의 나머지 시간도 기다려야 한다. 그렇지 않으면 호출자에게는
                                                             # 시간이 멈춘다.
        while len(self.m.console.data) == 0:
            if self.now() >= end:
                return b''
            self.step()
        data = bytes(self.m.console.data)
        self.m.console.data.clear()
        return data

    def write(self, data):
        self.input += data

    def until(self, pattern, seconds=5):
        """The output up to a match of `pattern`, with nothing behind it."""
        text = b''
        while not re.search(pattern.encode() + rb'\Z', text, re.S):
            more = self.read(seconds)
            if not more:
                raise Wrong(f'waited in vain for {pattern!r}; the console has {text[-600:]!r}')
            text += more
        return text.decode('ascii', 'replace').replace('\r', '')

    def command(self, line):
        self.write(line.encode() + b'\r')
        return self.until('\nkw> ')

    def expect(self, line, *texts):
        said = self.command(line)
        for text in texts:
            if text not in said:
                raise Wrong(f'{line}: {text!r} is not in {said!r}')

    def banner(self, text):
        said = self.until(r'cores online \d+\r\nkw> ')
        if text not in said:
            raise Wrong(f'the start says {said!r}, expected {text!r}')

    def send(self, data, want=None, **flags):
        why = kwimg.upload(self, data, 'fw', **flags)
        if why != want:
            raise Wrong(f'the upload ends with {why!r}, expected {want!r}')
        self.step(20_000)                                                       # the prompt, which upload() may have read
            # upload()가 이미 읽었을 수 있는 프롬프트
        self.m.console.data.clear()


def update(w, good):
    data = confirmed(good(1))
    w.nor[SLOTS[3]:SLOTS[3] + len(data)] = data
    w.power_on()
    w.banner('init 0, result 0, trial 0, cores online 3')
    w.expect('boot', 'path   direct\n', 'medium SPI NOR\n', 'reset  power\n', 'slot 3 started (0x01), confirmed\n', 'slot 4 magic (0x11)\n')
    w.expect('update status', f'\n3 fw confirmed v1 {len_of(good(1))} running\n4 fw empty v0 0\n')
    w.say('started from slot 3')

    w.send(good.hang(2, chip=0x4B7E), 'refused: identity (0x17); error: not a valid module (-9)')
    hang = good.hang(2)
    w.send(hang)
    w.expect('update status', f'4 fw pending v2 {len_of(hang)}\n')
    w.say('an image that hangs is in slot 4')
    w.write(b'update trial 4 5\r')
    n = len(w.starts)
    for _ in range(2000):
        w.step()
        if len(w.starts) > n:
            break
    else:
        raise Wrong('update trial does not reset the chip')
    if w.starts[-1][1:] != (4, HOW_TRIAL) or w.seconds != 5:
        raise Wrong(f'the trial has started {w.starts[-1]} with {w.seconds} s')
    w.m.console.data.clear()
    w.step(20_000)
    if w.m.console.data:
        raise Wrong('the image that hangs prints')
    w.start(bootstub.WATCHDOG)
    w.banner('init 0, result 3, trial 0')                                       # KW_UPD_R_RETURNED
        # KW_UPD_R_RETURNED 상태
    w.expect('boot', 'reset  watchdog\n')
    w.expect('update status', '3 fw confirmed v1', '4 fw tried v2')
    w.expect('update trial 4', '(-5)')
    w.say('its trial came back')

    # The good image is long: only once does it take the way over the console.
    # 정상 이미지는 길어서 콘솔로는 한 번만 보낸다.
    w.send(good(3))
    w.say('a good image is in slot 4')
    w.write(b'update trial 4\r')
    w.banner('init 0, result 1, trial 1, cores online 3')                              # KW_UPD_R_TRIAL
        # KW_UPD_R_TRIAL 상태
    w.expect('boot', 'reset  software\n', 'flags  request\n', 'slot 4 started (0x01), trial\n')
    w.expect('update status', f'4 fw pending v3 {len_of(good(3))} running\n')
    w.start(bootstub.WATCHDOG)
    w.banner('init 0, result 3, trial 0')
    w.say('its trial came back without a confirmation')
    data = good(3)
    w.nor[SLOTS[4]:SLOTS[4] + len(data)] = data
    w.write(b'update trial 4\r')
    w.banner('init 0, result 1, trial 1')
    w.expect('update confirm', '\nok\n')
    w.expect('update status', '3 fw confirmed v1', '4 fw confirmed v3')
    w.power_on()
    w.banner('init 0, result 0, trial 0, cores online 3')
    if w.starts[-1] != (bootstub.POWER_ON, 4, HOW_CONFIRMED):
        raise Wrong(f'the start after the confirmation is {w.starts[-1]}')
    w.expect('update revoke 3', '\nok\n')
    w.expect('update status', '3 fw invalid', '4 fw confirmed v3')
    w.say('confirmed, and started again after the power was off')


class Chip(link.Link):
    """The World at the other end of a link. A trial that says nothing until its seconds are over ends by the watchdog.
    dies: an image on trial ends in its first status command."""
    name = 'chip'

    def __init__(self, w, dies=False):
        self.w, self.starts, self.silent_from, self.dies = w, len(w.starts), None, dies

    def write(self, data):
        w = self.w
        if self.dies and data.startswith(b'\x03status') and w.starts[-1][2] == HOW_TRIAL:
            self.dies = False
            w.input.clear()
            w.start(bootstub.WATCHDOG)
        else:
            w.write(data)

    def read(self, limit):
        w = self.w
        data = w.read(limit)
        if len(w.starts) > self.starts:
            self.starts, self.silent_from = len(w.starts), w.now()
            data = b''                                                          # said before the reset
                # 리셋 전에 출력한 내용
        elif data:
            self.silent_from = None
        elif self.silent_from is not None and w.now() - self.silent_from > w.seconds * 1_000_000:
            w.start(bootstub.WATCHDOG)
            self.starts, self.silent_from = len(w.starts), None
        return data

    def now(self):
        return self.w.now() / 1e6


def with_id(data, build_id):
    """The image file as if its firmware had this build id."""
    at = data.index(ident.NOTE) + len(ident.NOTE)
    h, d = kwimg.Header(data), bytearray(data)
    d[at:at + len(build_id)] = build_id
    struct.pack_into('<I', d, 44, zlib.crc32(d[kwimg.PAYLOAD_AT:kwimg.PAYLOAD_AT + h.payload_size]))
    struct.pack_into('<I', d, 124, zlib.crc32(d[:124]))
    return bytes(d)


def kw_update(w, good):
    def kw(data, *options, dies=False):
        """(exit status, output and error) of "kw update"."""
        path = os.path.join(good.out, f'{os.getpid()}-kw.img')
        with open(path, 'wb') as f:
            f.write(data)
        out = io.StringIO()
        a = commands.parse(['update', '--port', 'chip', path, *options])
        try:
            with mock.patch.object(xfer, 'open_link', lambda ctx, a: Chip(w, dies)), contextlib.redirect_stdout(out), \
                    contextlib.redirect_stderr(out):
                return commands.handler_of(a.chosen)(run.Context(ROOT), a), out.getvalue()
        except run.Stop as e:
            return e.status, out.getvalue() + str(e)
        finally:
            os.unlink(path)

    def expect(result, status, *texts):
        if result[0] != status or any(t not in result[1] for t in texts):
            raise Wrong(f'kw update ends with {result}, expected {status} and {texts}')

    data = confirmed(good(1))
    w.nor[SLOTS[3]:SLOTS[3] + len(data)] = data
    w.power_on()
    w.banner('init 0, result 0, trial 0, cores online 3')
    # Refused on the PC: another board of this chip, by the word of the device.
    # 장치가 알려 준 정보에 따르면 같은 칩을 쓰는 다른 보드용이므로 PC에서 거부한다.
    expect(kw(kw_changed_board(good.hang(2)), '--type', 'fw'), 1, 'is not in the list', 'Nothing was sent')
    w.say('an image for another board was not sent')
    about = data[data.index(ident.NOTE) - ident.BLOCK.size:][:ident.BLOCK.size + len(ident.NOTE)]
    expect(kw(good.hang(2, more=about + b'H' * 20), '--trial', '3', '--confirm'), 1, 'the trial came back: the old image runs')
    w.expect('update status', '3 fw confirmed v1', '4 fw tried v2')
    w.say('an image that hangs came back')
    expect(kw(with_id(good(3), b'N' * 20), '--trial', '5', '--confirm', dies=True), 1, 'the trial came back: the old image runs')
    w.expect('update status', '3 fw confirmed v1', '4 fw tried v3')
    w.say('an image that ends in its status command came back')
    expect(kw(with_id(good(3), b'N' * 20), '--trial', '5', '--confirm'), 0, 'version 3 runs from slot 4, confirmed')
    w.expect('update status', '3 fw confirmed v1', '4 fw confirmed v3')
    if [s[1:] for s in w.starts] != [(3, HOW_CONFIRMED), (4, HOW_TRIAL), (3, HOW_CONFIRMED), (4, HOW_TRIAL), (3, HOW_CONFIRMED),
                                     (4, HOW_TRIAL)]:
        raise Wrong(f'the starts were {w.starts}')
    w.say('a good one runs and is confirmed')


def kw_changed_board(data):
    """The image file for board 0x7777 of its chip alone."""
    d = bytearray(data)
    struct.pack_into('<H', d, 50, 0x7777)
    struct.pack_into('<I', d, 124, zlib.crc32(d[:124]))
    return bytes(d)


def no_block(w, good):
    m = w.m
    m.start(bootstub.POWER_ON)
    bootstub.write_info(m, m.share, version=0)
    w.banner('init -14, result 0, trial 0, cores online 1')
    w.expect('boot', '\nno information block\n')
    w.expect('update status', '(-14)')
    w.expect('cores', 'online ', 'offline')


def len_of(data):
    return kwimg.Header(data).payload_size


def confirmed(data):
    """The image file with its confirm word set, as `kwimg.py pack --state confirmed` writes it."""
    word = kwimg.Header(data).hdr_crc ^ kwimg.CONFIRM
    return data[:kwimg.STATE_AT] + struct.pack('<I', word) + data[kwimg.STATE_AT + 4:]


class Pack:
    """Image files from kwimg.py: Pack(...)(version) of the firmware, .hang(version) of a program that does nothing."""

    def __init__(self, image, chip, out):
        self.image, self.chip, self.out, self.known = image, chip, out, {}
        self.kind = 'cortex-m0' if image.facts['KW_DT_IRQ_PRIO_BITS'] == 2 else 'cortex-m3'

    def pack(self, version, chip, *what):
        f, path = self.image.facts, os.path.join(self.out, f'{os.getpid()}-{version}.img')
        subprocess.run([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'kwimg.py'), 'pack', *what, '-o', path, '--version', str(version),
                        '--cpu', self.kind, '--id', f'{chip}:0', '--code-ram', f'{f["KW_DT_CODE_RAM_BASE"]}:{f["KW_DT_CODE_RAM_SIZE"]}',
                        '--loader-size', str(f['KW_DT_LOADER_RAM_SIZE'])], check=True, timeout=60)
        with open(path, 'rb') as file:
            data = file.read()
        os.unlink(path)
        return data

    def __call__(self, version):
        if version not in self.known:
            self.known[version] = self.pack(version, self.chip, self.image.path)
        return self.known[version]

    def hang(self, version, chip=None, more=b''):
        """more: bytes behind the code."""
        f = self.image.facts
        base, path = f['KW_DT_CODE_RAM_BASE'], os.path.join(self.out, f'{os.getpid()}-hang.bin')
        with open(path, 'wb') as file:                                          # a vector table, then "b ." for everything
            # 벡터 테이블 뒤에는 전부 "b ."을 둔다.
            file.write(struct.pack('<48I', f['KW_DT_DATA_RAM_BASE'] + f['KW_DT_DATA_RAM_SIZE'], *[base + 193] * 47) + HANG + more)
        data = self.pack(version, chip or self.chip, '--raw', path, '--load', str(base))
        os.unlink(path)
        return data


def main():
    p = argparse.ArgumentParser(prog='run_update.py')
    p.add_argument('firmware')
    p.add_argument('way', choices=('update', 'no_block', 'kw_update'))
    p.add_argument('--out', default='.')
    p.add_argument('--fault', choices=('ignores_request', 'forgets_request'))
    a = p.parse_args()
    library = models(a.out)
    if not library:
        print('SKIP: no C compiler for the models')
        return 77
    try:
        image = Image(a.firmware)
        with open(os.path.join(os.path.dirname(a.firmware), 'kw_autoconf.h'), encoding='utf-8') as f:
            chip = int(re.search(r'^#define KW_BOOT_CHIP_ID (\w+)', f.read(), re.M)[1].rstrip('uU'), 0)
        w, began, why = World(image, library, chip, a.fault), time.monotonic(), None
        try:
            {'update': update, 'no_block': no_block, 'kw_update': kw_update}[a.way](w, Pack(image, chip, a.out))
        except (Wrong, EmuError, kwimg.ImageError) as e:
            why = str(e)[:1500]
        bad = [] if a.fault else [f'model: {v}' for v in w.sim.violations[:5]]
        good = (why is None) != bool(a.fault)
        return verdict(good, f'{image.name}: {a.way}{f", fault {a.fault}" if a.fault else ""}: {w.m.steps} steps, '
                             f'{time.monotonic() - began:.0f} s; {why or "all steps as expected"}', bad)
    finally:
        os.unlink(library)


if __name__ == '__main__':
    sys.exit(main())
