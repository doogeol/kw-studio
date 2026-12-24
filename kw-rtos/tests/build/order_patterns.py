#!/usr/bin/env python3
"""order_patterns: has the compiler kept the plain accesses around kw_atomic_get() and kw_atomic_set()?

  order_patterns.py OBJDUMP OBJECT...

Looks at the objects of order_patterns.c: pat_wait() must load `data` twice, around the loop on the flag, and pat_publish()
must store it twice, around the store of the flag.  A compiler that sees no barrier merges the two.  Counts the word accesses
per base register; other objects are skipped.

Exit status: 0 every object is right, 1 an access has been merged, 2 usage or no object holds the two functions."""
import re
import subprocess
import sys


def most(text, op):
    """The highest number of word accesses through one register."""
    count = {}
    for base in re.findall(r'\t' + op + r'(?:\.w)?\s+r\d+, \[(r\d+)(?:, #0)?\]', text):
        count[base] = count.get(base, 0) + 1
    return max(count.values(), default=0)


def main(objdump, objects):
    merged = seen = 0
    for obj in objects:
        text = subprocess.run([objdump, '-dr', obj], capture_output=True, text=True, check=True).stdout
        part = dict(re.findall(r'<(pat_\w+)>:\n(.*?)(?=\n\n|\Z)', text, re.S))
        if 'pat_wait' not in part or 'pat_publish' not in part:
            continue
        seen += 1
        loads, stores = most(part['pat_wait'], 'ldr'), most(part['pat_publish'], 'str')
        good = loads >= 2 and stores >= 2
        merged += not good
        print(f'{obj}: {loads} loads, {stores} stores: {"ok" if good else "an access has been merged"}')
    if not seen:
        print('order_patterns: no object holds pat_wait() and pat_publish()', file=sys.stderr)
        return 2
    return 1 if merged else 0


if __name__ == '__main__':
    if len(sys.argv) < 3:
        print(__doc__.split('\n\n')[1], file=sys.stderr)
        sys.exit(2)
    sys.exit(main(sys.argv[1], sys.argv[2:]))
