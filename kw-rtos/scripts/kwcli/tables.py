"""Numbers and names that a device reports, for the tools that decode them and for the generated documents. The headers
of the firmware are the only place where they are assigned: read() takes them from there."""
import os
import re

from .run import Stop

# table: (header, names without their prefix)
# 표별 (헤더, 접두사를 뺀 이름들)
HEADERS = {
    'result': ('kw/kw_err.h', r'KW_(OK|E[A-Z]+)'),
    'reset': ('kw/boot_share.h', r'KW_BOOT_RESET_(\w+)'),
    'medium': ('kw/boot_share.h', r'KW_BOOT_MEDIUM_(\w+)'),
    'how': ('kw/boot_share.h', r'KW_BOOT_HOW_(\w+)'),
    'device': ('kw/device.h', r'KW_DEV_(UNBOUND|STARTING|READY|STOPPING|SUSPENDED|FAILED)'),
    'thread': ('kw/kw.h', r'KW_THREAD_(INACTIVE|READY|RUNNING|BLOCKED|SUSPENDED|DEAD|SLEEPING)'),
    'crash': ('kw/crash.h', r'KW_CRASH_(FAULT|FAULT_MODULE|FAULT_FATAL|FATAL|SUPERVISION|PANIC)'),
    'recovery': ('kw/recovery.h', r'KW_RECOVER_(\w+)'),
}

# Why a loader did not start the image of a slot: boot contract 1.0, section 2.3. No header of the firmware names them.
# 로더가 slot의 이미지를 시작하지 않은 이유는 부팅 계약 1.0의 2.3절에 있다. 펌웨어 헤더에는 이 이름들이 없다.
REJECT = {
    0x00: 'slot not examined',
    0x01: 'slot started',
    0x02: 'header usable, image not loaded',
    0x10: 'header block cannot be read',
    0x11: 'no image: wrong magic',
    0x12: 'unknown version of the header',
    0x13: 'CRC of the header',
    0x14: 'image of another type',
    0x15: 'image requires a feature that the loader does not know',
    0x16: 'image for another CPU kind',
    0x17: 'image for another chip or board',
    0x18: 'size, load address or entry out of range',
    0x19: 'image needs a newer ROM',
    0x1A: 'image needs a newer BL1',
    0x1B: 'older than the rollback floor',
    0x20: 'payload cannot be read',
    0x21: 'CRC of the payload',
    0x22: 'signature refused or missing',
}

COMMENT = re.compile(r'/\*\s*(.*?)\s*\*/', re.S)


def names(text, pattern):
    """{number: (name, meaning)} of the #defines and the enumerations of a header whose name matches the pattern.
    The meaning is the comment that begins on the line, or ''."""
    found = {}
    for m in re.finditer(rf'^#define {pattern}\s+\(?(-?\w+)\)?[ \t]*(?:$|(?=/\*))', text, re.M):
        meaning = COMMENT.match(text, m.end())
        value = m.group(2).rstrip('uU')
        if re.fullmatch(r'-?(0[xX][0-9a-fA-F]+|\d+)', value):
            found[int(value, 0)] = (m.group(1), re.sub(r'\s*\n\s*\*\s*', ' ', meaning.group(1)) if meaning else '')
    for m in re.finditer(r'\benum\s*\w*\s*\{(.*?)\}', text, re.S):
        number = 0
        for item in COMMENT.sub('', m.group(1)).split(','):
            name, equal, value = (part.strip() for part in item.partition('='))
            number = int(value.rstrip('uU'), 0) if equal else number
            hit = re.fullmatch(pattern, name)
            if hit:
                found[number] = (hit.group(1), '')
            number += 1
    return found


def read(root, table):
    """The table of that name, {number: (name, meaning)}, from the headers of the tree in root."""
    if table == 'reject':
        return {code: (f'0x{code:02X}', text) for code, text in REJECT.items()}
    header, pattern = HEADERS[table]
    try:
        with open(os.path.join(root, 'include', header), encoding='utf-8') as f:
            found = names(f.read(), pattern)
    except FileNotFoundError:
        raise Stop(f'table "{table}": this tree has no include/{header} yet') from None
    if not found:
        raise Stop(f'table "{table}": include/{header} holds no name of the form {pattern}', 1)
    return found
