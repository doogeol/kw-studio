#!/usr/bin/env python3
"""Checks the shape of the project folder.

  check_tree.py [--root DIR]        DIR = the project folder, default: the one this script lies in

top        the folder holds only the directories of TOP; none of them is empty.
drivers    every C source under drivers/ is named by a binding or by classes.json of dts/bindings/, and every source they name
           exists.
classes    every class of classes.json has its header under include/.
chips      every directory of soc/ has a soc.cmake and a soc.dtsi, every directory of boards/ a board.cmake; a SoC without a
           base also has a kw_soc.h, a board without a base a board.dts and a kw_board.h.
old        no chip.h, board.h or hooks.h: numbers are in the devicetree, options in KW_BOARD_CONFIG, hooks in kw_soc.h and
           kw_board.h.
"""
import argparse
import json
import os
import re
import sys

TOP = {'arch', 'boards', 'cmake', 'doc', 'drivers', 'dts', 'include', 'lib', 'scripts', 'soc', 'subsys', 'tests'}
IGNORED = {'build', '.git'}
OLD = {'chip.h', 'board.h', 'hooks.h'}


def listing(root, *path):
    full = os.path.join(root, *path)
    return sorted(os.listdir(full)) if os.path.isdir(full) else []


def files_below(root, top):
    for folder, _, names in os.walk(os.path.join(root, top)):
        for name in names:
            yield os.path.relpath(os.path.join(folder, name), root).replace(os.sep, '/')


def check(root):
    """The list of errors."""
    errors = []
    for name in listing(root):
        if os.path.isdir(os.path.join(root, name)) and name not in TOP | IGNORED:
            errors.append('%s/: no such directory in the layout' % name)
    for top in sorted(TOP):
        files = list(files_below(root, top))
        if not files:
            errors.append('%s/: missing or empty' % top)
        errors += ['%s: a file of the old layout' % f for f in files if os.path.basename(f) in OLD]

    named = set()
    for path in sorted(files_below(root, 'dts/bindings')):
        if path.endswith('.json'):
            with open(os.path.join(root, path), encoding='utf-8') as f:
                data = json.load(f)
            if path == 'dts/bindings/classes.json':
                for name, entry in data.items():
                    named |= {(path, s) for s in entry.get('sources', [])}
                    if not os.path.exists(os.path.join(root, 'include', entry['header'])):
                        errors.append('%s: the class %s has no include/%s' % (path, name, entry['header']))
            elif 'source' in data:
                named.add((path, data['source']))
    errors += ['%s: names %s, which does not exist' % n for n in sorted(named) if not os.path.exists(os.path.join(root, n[1]))]
    sources = {s for _, s in named}
    errors += ['%s: no binding names this driver' % f for f in sorted(files_below(root, 'drivers'))
               if f.endswith('.c') and f not in sources]

    for top, need, base, root_needs in (('soc', ('soc.cmake', 'soc.dtsi'), 'KW_SOC_BASE', ('kw_soc.h',)),
                                        ('boards', ('board.cmake',), 'KW_BOARD_BASE', ('board.dts', 'kw_board.h'))):
        for name in listing(root, top):
            have = listing(root, top, name)
            derived = False
            if need[0] in have:
                with open(os.path.join(root, top, name, need[0]), encoding='utf-8') as f:
                    derived = re.search(r'^\s*set\(%s\s+\w' % base, f.read(), re.M)
            errors += ['%s/%s: has no %s' % (top, name, n) for n in need + (() if derived else root_needs) if n not in have]
    return errors


def main():
    p = argparse.ArgumentParser(description='Checks the shape of the project folder.')
    p.add_argument('--root', default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    errors = check(p.parse_args().root)
    for e in errors:
        print('check_tree.py: ' + e, file=sys.stderr)
    print('the layout is ' + ('WRONG' if errors else 'right'))
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())
