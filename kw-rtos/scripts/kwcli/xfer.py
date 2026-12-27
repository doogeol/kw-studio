"""kw send and kw update: a file for a shell command of a device, in blocks that the device asks for (the device side is
subsys/diag/kw_xfer.c), and the installation of an image that way.

    taken, result = transfer(device, 'insmod 1234', data)
"""
import re
import struct
import zlib

import kwimg

from . import ident, status, tables
from .link import open_link
from .mline import Line, Reader
from .run import Stop

PROMPT = 'kw> '
CALM = 3.5                                      # seconds without input after which no command waits for raw bytes any more
                                                # 입력이 이 시간(초) 동안 없으면 어떤 명령도 원시 바이트를 더 기다리지 않는다.
SETTLE = 25                                     # a device gives up an earlier transfer after 32 attempts of 550 ms
                                                # 장치는 550 ms씩 32번 시도한 뒤 이전 전송을 포기한다.
SILENCE, SILENCE_PER_4K = 30, 0.5               # a flash is erased without a word: 400 ms for a sector of 4 KB
                                                # 플래시는 아무 출력 없이 지운다. 4 KB 섹터에 400 ms가 걸린다.
CHATTER = 4                                     # times that limit, while lines come but none of them is of the transfer
                                                # 행은 들어오지만 전송에 속하는 행이 없을 때 한도에 곱할 배수
LARGEST = 1024                                  # bytes of a block: XFER_MOST of the device
                                                # 블록의 바이트 수로 장치의 XFER_MOST다.
AFTER_TRIAL = 30                                # seconds for a start, besides those of the watchdog
                                                # watchdog 시간 외에 시작에 허용할 시간(초)
SLOT = re.compile(r'([1-4]) (bl1|fw) (\w+) v(\d+) (\d+)( running)?')


# ---- the transfer
# 전송

def frame(offset, data):
    """A block as the device wants it: 02, length, offset, data, CRC-32 of the three."""
    head = struct.pack('<HI', len(data), offset)
    return b'\x02' + head + data + struct.pack('<I', zlib.crc32(data, zlib.crc32(head)))


def settle(device):
    """Waits until the shell of the device reads command lines: it answers Ctrl-C then. A device that still asks for the blocks
    of an earlier transfer would take this file for the rest of that one."""
    end, seen = device.now() + SETTLE, b''
    while device.now() < end:
        device.write(b'\x03')
        again = device.now() + CALM
        while (left := again - device.now()) > 0:
            data = device.read(left)
            if data is None:
                raise Stop(f'{device.name}: the link has ended', 1)
            seen = (seen + data)[-4096:]
            if b'^C' in seen:
                return
    raise Stop(f'{device.name}: no shell answers', 1)


def transfer(device, command, data, show=print):
    """Runs `xfer command` on the device and serves the blocks of `data` that it asks for. show(text) gets every other line that
    it prints. Returns (bytes that the command took, its result). Stop with status 1 when the device falls silent, or prints
    other things only: it was reset in the middle and its application logs, or the last line of the transfer was lost."""
    settle(device)
    typed = f'xfer {command}'
    device.write(typed.encode() + b'\r')
    reader, silent, idle, limit = Reader(), 0.0, 0.0, SILENCE + SILENCE_PER_4K * -(-len(data) // 4096)
    while silent < limit and idle < CHATTER * limit:
        start = device.now()
        got = device.read(1.0)
        passed = min(device.now() - start, 2.0)         # not the time in which this computer slept
                                                        # 이 컴퓨터의 절전 시간은 제외한다.
        silent, idle = silent + passed, idle + passed
        if got is None:
            raise Stop(f'{device.name}: the link has ended in the middle of the transfer', 1)
        for item in reader.feed(got):
            silent = 0.0
            if isinstance(item, Line):
                end = _request(device, item, data)
                if end:
                    return end
                if item.type == 'X':
                    idle = 0.0
                continue
            text = plain(item)
            if text.startswith('xfer: command not found'):
                raise Stop(f'{device.name}: its firmware has no command xfer: it needs KW_CFG_XFER=1', 1)
            if text and text != typed:
                show(text)
    raise Stop(f'{device.name}: ' + (f'silent for {limit:.0f} s' if silent >= limit else
                                     f'asked for nothing for {CHATTER * limit:.0f} s') + ': outcome unknown', 1)


def _request(device, line, data):
    """Serves the block that a $KX line asks for; (bytes, result) if it is the last line of the transfer."""
    if line.type != 'X':
        return None
    try:
        offset, size, *result = line.numbers()
    except ValueError:
        return None
    if size == 0 and len(result) == 1:
        return offset, result[0] - (result[0] >> 31 << 32)
    if not result and 0 < size <= LARGEST and offset + size <= len(data):   # nobody can send what lies behind: the device gives up
        # 뒤에 있는 내용을 아무도 보낼 수 없어 장치가 포기한다.
        device.write(frame(offset, data[offset:offset + size]))
    return None


def plain(item):
    """A line of text of the shell without its end and the prompt in front; '' for the answer to Ctrl-C."""
    text = item.decode('utf-8', 'replace').strip()
    while text.startswith(PROMPT.strip()):
        text = text[len(PROMPT) - 1:].strip()
    return '' if text == '^C' else text


def judge(ctx, device, size, taken, result):
    """Stop with status 1 unless the command took the whole file and was content with it."""
    if result:
        row = tables.read(ctx.root, 'result').get(result)
        raise Stop(f'{device.name}: refused after {taken} of {size} bytes: ' + (f'KW_{row[0]} ({row[1]})' if row else str(result)), 1)
    if taken != size:
        raise Stop(f'{device.name}: the command took {taken} bytes, the file has {size}', 1)


def read_file(path):
    try:
        with open(path, 'rb') as f:
            data = f.read()
    except OSError as e:
        raise Stop(f'{path}: {e.strerror}') from None
    if not data:
        raise Stop(f'{path}: is empty')
    return data


def send(ctx, a):
    data, command = read_file(a.file), ' '.join(a.rest)
    if not re.fullmatch('[ -~]+', command):
        raise Stop('the shell of a device takes ASCII characters only')
    if ctx.dry:
        return 0
    with open_link(ctx, a) as device:
        judge(ctx, device, len(data), *transfer(device, command, data, lambda text: print(text, flush=True)))
        ctx.say(f'{device.name}: {len(data)} bytes sent')
    return 0


# ---- the updater of the device, through its shell
# 장치의 셸을 통해 쓰는 업데이터

def ask(device, command, answer, seconds):
    """Runs a command of the shell and returns its lines of text up to and with the first one that matches `answer`. Without
    one the wait ends after so many seconds; see the last line."""
    device.write(b'\x03' + command.encode() + b'\r')
    reader, lines, end = Reader(), [], device.now() + seconds
    while (left := end - device.now()) > 0:
        data = device.read(min(left, 1.0))
        if data is None:
            break
        for item in reader.feed(data):
            text = '' if isinstance(item, Line) else plain(item)
            if text and text != command:
                lines.append(text)
                if re.fullmatch(answer, text):
                    return lines
    return lines


def slots(device):
    """[(slot, 'bl1' or 'fw', state, version, runs)] of "update status", whose line of slot 4 is the last one."""
    lines = ask(device, 'update status', r'4 .*|error: .*|usage: .*|update: command not found.*', kwimg.ANSWER)
    found = [m for m in map(SLOT.fullmatch, lines) if m]
    if not found or found[-1][1] != '4':
        raise Stop(f'{device.name}: no complete answer to "update status"{": " + lines[-1] if lines else ""}', 1)
    return [(int(m[1]), m[2], m[3], int(m[4]), bool(m[6])) for m in found]


def order(device, command, seconds=kwimg.ANSWER):
    """A command of the updater that says ok."""
    lines = ask(device, command, r'ok|error: .*|usage: .*', seconds)
    if not lines or lines[-1] != 'ok':
        raise Stop(f'{device.name}: {command}: {lines[-1] if lines else "no answer"}', 1)


class RawPort:
    """A link as upload() of kwimg.py wants it."""

    def __init__(self, device):
        self.device, self.write = device, device.write

    def read(self, seconds):
        data = self.device.read(seconds)
        if data is None:
            raise kwimg.ImageError('the link has ended')
        return data


def loader_check(path, data, h, boot):
    """The checks of the loader that is going to read the image, as far as the device has said what it is (its $KS,boot line).
    Stop with status 1 for a file that it would not start."""
    chip, board, versions = h.ids[0][0], 0, {}
    if boot and boot['rom'] >> 16:
        chip, board = boot['rom'] >> 16, boot['board'] or 0
        versions = {'rom': boot['rom'] & 0xFFFF}                                # a BL1 asks for that of the ROM, too
            # BL1은 ROM의 것도 요청한다.
        if h.type == kwimg.FIRMWARE and boot['slots'] >> 16:                    # a BL1 ran; a BL1 itself is loaded by the ROM
            # BL1이 실행됐다. BL1 자체는 ROM이 로드한다.
            versions['bl1'] = boot['bl1_version']
    v = kwimg.verify(data, chip, board, image_type=h.type, **versions)
    if v.code:
        raise Stop(f'{path}: not for this device: {v.reason} (reject code {v.code:#04x}). Nothing was sent', 1)
    if v.extra:
        raise Stop(f'{path}: {v.extra} bytes behind the image. Nothing was sent', 1)


def about(device):
    """(Identity or None, the $KS,boot fields or None) of what runs; None: this firmware does not say it."""
    try:
        who = ident.of_device(device)
        return who, status.sample(device)['boot']
    except Stop:
        return None, None


def install(ctx, a, device, data, kind):
    if a.raw:
        try:
            why = kwimg.upload(RawPort(device), data, kind, a.downgrade, a.force, ctx.say)
        except kwimg.ImageError as e:
            raise Stop(f'{device.name}: {e}', 1) from None
        if why:
            raise Stop(f'{device.name}: {why}', 1)
        return
    words = f'update put {kind} {len(data)}{" down" * a.downgrade}{" force" * a.force}'
    judge(ctx, device, len(data), *transfer(device, words, data, ctx.say))


def verdict(h, new_id, target, before, who, boot, whole):
    """What runs now: 'new', 'old', 'other', or None while the answer is not complete. before: (Identity, boot) of the old image.
    whole: the answer to "status" came to its end, so without `boot` the firmware does not say it. The build id alone makes no
    'new' before that: a new image that ends in its status command has not passed its trial."""
    slot, how = (boot['slots'] >> 8 & 0xFF, boot['slots'] & 0xFF) if boot else (None, None)
    trial = 2                                                                   # KW_BOOT_HOW_TRIAL
        # KW_BOOT_HOW_TRIAL로 시험 시작
    if h.type != kwimg.FIRMWARE:
        if not boot:
            return None
        slot, how = boot['slots'] >> 24, boot['slots'] >> 16 & 0xFF
        if slot == before[1]['slots'] >> 24:
            return 'old'
        return 'new' if slot == target and how == trial and boot['bl1_version'] == h.version else 'other'
    if not who:
        return None
    if who.build_id != new_id:
        return 'old' if who.build_id == before[0].build_id else 'other'
    if new_id == before[0].build_id:                                            # the same image again: only its slot tells
        # 같은 이미지가 다시 왔으므로 slot으로만 구별할 수 있다.
        return None if not boot else 'new' if slot == target and how == trial else 'old'
    if boot:
        return 'new' if slot == target and how == trial else 'other'
    return 'new' if whole else None


def after_trial(device, seconds, judge_it):
    """Asks once per second what runs until judge_it(Identity, boot, whole) knows it: see verdict()."""
    end = device.now() + seconds
    while device.now() < end:
        turn, who, boot, whole = device.now() + 1, None, None, False
        lines = ident.ask(device, 'version', lambda line: line.type == 'V', 1.0)
        if lines and lines[-1].type == 'V':
            who = ident.from_line(lines[-1])
            lines = ident.ask(device, 'status', lambda line: line.type == 'S' and line.fields[:1] == ['end'], 1.0)
            try:
                boot, whole = status.parse(lines)['boot'], True
            except status.Incomplete:
                pass
        found = judge_it(who, boot, whole)
        if found:
            return found
        while (left := turn - device.now()) > 0:
            if device.read(left) is None:
                end = 0                                                         # nobody will answer any more
                    # 더는 아무도 응답하지 않는다.
                break
    raise Stop(f'{device.name}: no answer after the trial: outcome unknown. Nothing more was sent', 1)


def check_confirmed(ctx, device, target, new_id):
    """Stop with status 1 unless what is in the slot runs and is confirmed. "update confirm" says ok in every start, also in that
    of the old image, which may have come back just before."""
    who, boot = about(device)
    if not who:
        raise Stop(f'{device.name}: does not answer after "update confirm": outcome unknown', 1)
    state, runs = next((state, runs) for slot, word, state, version, runs in slots(device) if slot == target)
    if state != 'confirmed' or boot and not runs or new_id and who.build_id != new_id:
        explain(ctx, device)
        raise Stop(f'{device.name}: the new image is not confirmed: slot {target} is {state}{"" if runs else " and does not run"}', 1)


def explain(ctx, device):
    """What the device knows about a trial that came back."""
    try:
        s = status.sample(device)
    except Stop as e:
        ctx.say(str(e))
        return
    print(status.Report(ctx, s, status.Names()).text(), flush=True)
    if s['up']['crash_record']:
        ctx.say('the device holds a crash record: "kw crash" decodes it')


def update(ctx, a):
    data = read_file(a.image)
    if len(data) < kwimg.PAYLOAD_AT or kwimg.Header(data).magic != kwimg.MAGIC:
        raise Stop(f'{a.image}: not an image file (.img)', 1)
    h = kwimg.Header(data)
    kind = next((word for word, number in kwimg.WORDS.items() if number == h.type), None)
    if kind is None or a.type not in (None, kind):
        raise Stop(f'{a.image}: its type is {kwimg.TYPES.get(h.type, h.type)}{f", not {a.type}" if a.type else ""}', 1)
    if a.trial and a.trial > 255:
        raise Stop('--trial: at most 255 seconds')
    if a.confirm and not a.trial:
        raise Stop('--confirm accepts what runs on trial: it needs --trial')
    if a.mirror and not (kind == 'bl1' and a.confirm):
        raise Stop('--mirror copies a loader that was confirmed: it needs a BL1 image, --trial and --confirm')
    new_id = ident.of_file(a.image).build_id[:8] if a.trial and kind == 'fw' else None
    if ctx.dry:
        return 0
    with open_link(ctx, a) as device:
        return _update(ctx, a, device, data, h, kind, new_id)


def _update(ctx, a, device, data, h, kind, new_id):
    settle(device)
    before = who, boot = about(device)
    if a.trial and (not who or not boot and (kind == 'bl1' or who.build_id == new_id)):
        raise Stop(f'{device.name}: does not say what runs, so nobody could judge the trial: it needs KW_CFG_DIAG_SHELL=1 and a '
                   'loader. Nothing was sent', 1)
    loader_check(a.image, data, h, boot)
    install(ctx, a, device, data, kind)
    ctx.say(f'{device.name}: version {h.version} is installed')
    now = slots(device)
    if not a.trial:
        for slot, word, state, version, runs in now:
            print(f'{slot} {word} {state} v{version}{" running" * runs}')
        behind_bl1 = boot['slots'] >> 16 if boot else any(word == 'bl1' and runs for slot, word, state, version, runs in now)
        if kind == 'fw' and behind_bl1:
            ctx.say('WARNING: the next reset of any cause tries it, without a watchdog: "update trial <slot> <seconds>" tries it with '
                    'one, "update revoke <slot>" takes it back')
        else:
            ctx.say('nothing starts it by itself: "update trial <slot> <seconds>", or --trial')
        return 0
    target = next((slot for slot, word, state, version, runs in now
                   if word == kind and state in ('pending', 'new') and version == h.version and not runs), None)
    if target is None:
        raise Stop(f'{device.name}: no slot holds the new image: {now}', 1)
    lines = ask(device, f'update trial {target} {a.trial}', r'error: .*|usage: .*', 2)          # good: no answer, a reset
        # 응답 없이 리셋되면 정상이다.
    if lines and re.match('error: |usage: ', lines[-1]):
        raise Stop(f'{device.name}: the trial is refused: {lines[-1]}', 1)
    found = after_trial(device, a.trial + AFTER_TRIAL, lambda *now: verdict(h, new_id, target, before, *now))
    if found != 'new':
        explain(ctx, device)
        raise Stop(f'{device.name}: ' + ('the trial came back: the old image runs' if found == 'old' else
                                         'neither the new image nor the old one runs'), 1)
    if not a.confirm:
        print(f'version {h.version} runs from slot {target} on trial, not confirmed')
        return 0
    order(device, 'update confirm')
    check_confirmed(ctx, device, target, new_id)
    print(f'version {h.version} runs from slot {target}, confirmed')
    if a.mirror:
        order(device, 'update mirror', kwimg.ERASE)
        print('the other BL1 slot holds the same loader')
    return 0
