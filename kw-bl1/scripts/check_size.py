#!/usr/bin/env python3
"""Checks the size of BL1 from the linker map.

  check_size.py bl1.map [--limit BYTES] [--gate BYTES] --budget scripts/budget.txt

Every byte between __bl1_start and __bl1_end is charged to the part of the budget file that names its source file.
Fails when a part is above its budget, the sum above --gate, the image above --limit (default: the length of the
memory region LOAD, the loader area), when an object belongs to no part, or when the bytes found do not add up.
"""
import argparse
import fnmatch
import re
import sys


def source_of(obj):
    """CMakeFiles/bl1.dir/lib/a.c.obj -> lib/a.c"""
    m = re.search(r'(?:^|/)CMakeFiles/[^/]+\.dir/(.+?)\.(?:obj|o)$', obj)
    return m.group(1) if m else obj


def read_map(text):
    """(length of LOAD, start, end, {source: bytes}, filled bytes, size of .bss)"""
    m = re.search(r'^LOAD\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)', text, re.M)
    region = int(m.group(2), 16) if m else None
    text = text[text.index('Linker script and memory map'):]
    text = re.sub(r'\n (\S+)\n\s+0x', r'\n \1 0x', text)         # a long section name stands on a line of its own
        # 긴 섹션 이름은 별도 줄에 나온다.

    def symbol(name):
        s = re.search(r'^\s+0x([0-9a-f]+)\s+%s\b' % name, text, re.M)
        if not s:
            raise ValueError('no symbol %s in the map' % name)
        return int(s.group(1), 16)
    start, end = symbol('__bl1_start'), symbol('__bl1_end')
    parts, fill = {}, 0
    for m in re.finditer(r'^ (\S+) +0x([0-9a-f]+) +0x([0-9a-f]+)(?: +(\S[^\n]*?))?[ \t]*$', text, re.M):
        addr, size = int(m.group(2), 16), int(m.group(3), 16)
        if not size or not start <= addr < end:
            continue
        if m.group(1) == '*fill*':
            fill += size
        elif m.group(4):
            src = source_of(m.group(4))
            parts[src] = parts.get(src, 0) + size
    return region, start, end, parts, fill, symbol('__bss_end') - symbol('__bss_start')


def read_budget(text):
    out = []
    for line in text.splitlines():
        words = line.split('#')[0].split()
        if words:
            out.append((words[0], int(words[1]), words[2:]))
    return out


def check(map_text, budget_text, gate=None, limit=None):
    """(report lines, error lines)"""
    region, start, end, parts, fill, bss = read_map(map_text)
    budget = read_budget(budget_text)
    limit = limit if limit is not None else region
    used = {name: 0 for name, _, _ in budget}
    report, errors = [], []
    for src, size in sorted(parts.items()):
        owners = [name for name, _, patterns in budget if any(fnmatch.fnmatch(src, p) for p in patterns)]
        if len(owners) != 1:
            errors.append('%s (%d bytes) belongs to %s' % (src, size, 'no part' if not owners else ' and '.join(owners)))
        else:
            used[owners[0]] += size
    for name, most, _ in budget:
        report.append('%-12s %6d of %6d' % (name, used[name], most))
        if used[name] > most:
            errors.append('%s takes %d bytes, its budget is %d' % (name, used[name], most))
    total = end - start
    report.append('%-12s %6d' % ('padding', fill))
    report.append('%-12s %6d, gate %s, loader area %s, .bss %d' % ('image', total, gate, limit, bss))
    if sum(parts.values()) + fill != total:
        errors.append('the map lists %d bytes, the image has %d' % (sum(parts.values()) + fill, total))
    if gate is not None and total > gate:
        errors.append('the image has %d bytes, the gate is %d' % (total, gate))
    if limit is None:
        errors.append('no region LOAD in the map: give --limit')
    elif total > limit:
        errors.append('the image has %d bytes, the loader area %d' % (total, limit))
    return report, errors


def main():
    p = argparse.ArgumentParser(description='Checks the size of BL1 from the linker map.')
    p.add_argument('map')
    p.add_argument('--budget', required=True)
    p.add_argument('--gate', type=int, help='largest image')
    p.add_argument('--limit', type=int, help='size of the loader area')
    a = p.parse_args()
    with open(a.map) as m, open(a.budget) as b:
        try:
            report, errors = check(m.read(), b.read(), a.gate, a.limit)
        except ValueError as e:
            report, errors = [], [str(e)]
    print('\n'.join(report))
    for e in errors:
        print('check_size.py: ' + e, file=sys.stderr)
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())
