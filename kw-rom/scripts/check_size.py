#!/usr/bin/env python3
"""kw-rom: checks the size of the ROM, part by part, from the map file of the linker.

usage: check_size.py rom.map --limit 16368 --budget scripts/budget.txt [--gate 8192]

--budget  bytes per part (format: comment of budget.txt)
--limit   most bytes in front of the end record: the size of the ROM less 16
--gate    most bytes used in all, end record and padding included

Exit code 1 when a part, the limit or the gate is exceeded, when a byte belongs to no part, or when the map cannot be
read completely: the bytes found are compared with the sizes that the linker gives for its output sections."""
import argparse
import re
import sys
from fnmatch import fnmatchcase

END_RECORD = '.romend'
SECTIONS = ('.vectors', '.text', '.rodata', '.data', END_RECORD)       # what takes room in the ROM
    # ROM에서 공간을 차지하는 항목


def read_map(text):
    """Returns ({output section: (address, size)}, [(output section, file, size)], bytes of padding)."""
    head = 'Linker script and memory map'
    if head not in text:
        raise ValueError('this is no map file of GNU ld')
    # A long section name stands alone in its line: join it with the next one.
    # 긴 섹션 이름은 한 줄을 혼자 차지하므로 다음 행과 합친다.
    body = re.sub(r'^( ?[.\w][^\s]*)\n +(0x)', r'\1 \2', text[text.index(head):], flags=re.M)
    outs, items, pad, cur = {}, [], 0, None
    for line in body.splitlines():
        m = re.match(r'(\.\S+)(?:\s+0x([0-9a-f]+)\s+0x([0-9a-f]+))?', line)
        if m:                                           # an output section starts in the first column
                                                        # 출력 섹션은 첫 열에서 시작한다
            cur = m[1] if m[1] in SECTIONS else None
            if cur:
                outs[cur] = (int(m[2] or '0', 16), int(m[3] or '0', 16))
            continue
        if not cur:
            continue
        m = re.match(r' \*fill\*\s+0x[0-9a-f]+\s+0x([0-9a-f]+)', line)
        if m:
            pad += int(m[1], 16)
            items.append((cur, None, int(m[1], 16)))
            continue
        m = re.match(r' ([.\w]\S*)\s+0x[0-9a-f]+\s+0x([0-9a-f]+)\s+(\S.*)', line)
        if m and int(m[2], 16):
            items.append((cur, m[3], int(m[2], 16)))
    for sec, (_, size) in outs.items():
        found = sum(n for s, _, n in items if s == sec)
        if found != size:
            raise ValueError('%s has %d bytes, the lines of the map add up to %d' % (sec, size, found))
    if not outs.get('.text', (0, 0))[1]:
        raise ValueError('no code in the map')
    return outs, items, pad


def read_budget(text):
    parts = []
    for no, line in enumerate(text.splitlines(), 1):
        words = line.split('#')[0].split()
        if not words:
            continue
        if len(words) < 3 or not words[0].isdigit():
            raise ValueError('budget file, line %d: expected bytes, name, patterns' % no)
        parts.append((words[1], int(words[0]), words[2:]))
    return parts


def part_of(parts, sec, obj):
    name = re.sub(r'\.(obj|o)$', '', obj)
    for part, _, patterns in parts:
        if '[%s]' % sec in patterns:
            return part
    for part, _, patterns in parts:
        if any(fnmatchcase('/' + name, '*/' + p) for p in patterns):
            return part
    return None


def check(map_text, budget_text, limit, gate):
    """Returns (report lines, errors)."""
    outs, items, pad = read_map(map_text)
    parts = read_budget(budget_text)
    used, errors, report = {}, [], []
    for sec, obj, n in items:
        if obj is None:
            continue
        part = part_of(parts, sec, obj)
        if part is None:
            errors.append('%d bytes of %s belong to no part of the budget' % (n, obj))
        used[part] = used.get(part, 0) + n
    for part, most, _ in parts:
        n = used.get(part, 0)
        report.append('%-16s %6d of %6d' % (part, n, most))
        if n > most:
            errors.append('part "%s" has %d bytes, its budget is %d' % (part, n, most))
    total = sum(size for _, size in outs.values())
    # Gaps between two sections count too: what matters is where the last byte in front of the end record lies.
    # 끝 레코드 앞 마지막 바이트의 위치가 중요하므로 섹션 사이의 간격도 센다.
    start = outs['.vectors'][0] if '.vectors' in outs else 0
    top = max((a + n for s, (a, n) in outs.items() if n and s not in (END_RECORD, '.data')), default=start) - start
    gaps = top + outs.get(END_RECORD, (0, 0))[1] - total
    total += gaps
    report.append('%-16s %6d' % ('padding', pad + gaps))
    report.append('%-16s %6d of %6d%s' % ('sum', total, limit + 16, '' if gate is None else ', gate %d' % gate))
    if top > limit:
        errors.append('%d bytes in front of the end record, the ROM has room for %d' % (top, limit))
    if gate is not None and total > gate:
        errors.append('the ROM has %d bytes, the gate is %d' % (total, gate))
    return report, errors


def main():
    number = lambda s: int(s, 0)
    p = argparse.ArgumentParser(description='Checks the size of the ROM against a budget per part.')
    p.add_argument('map')
    p.add_argument('--limit', type=number, required=True)
    p.add_argument('--gate', type=number)
    p.add_argument('--budget', required=True)
    a = p.parse_args()
    try:
        with open(a.map) as m, open(a.budget) as b:
            report, errors = check(m.read(), b.read(), a.limit, a.gate)
    except ValueError as e:
        sys.exit('check_size.py: %s' % e)
    print('\n'.join(report))
    if errors:
        sys.exit('\n'.join('check_size.py: ' + e for e in errors))


if __name__ == '__main__':
    main()
