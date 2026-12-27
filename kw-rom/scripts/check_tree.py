#!/usr/bin/env python3
"""kw-rom: checks that every file has its place, and that nothing is there that no build would ever see.

usage: check_tree.py [--root DIR]        (DIR = the project, default: the parent of this file's directory)

 1. The top level has the directories of TOP and no other; no directory is empty.
 2. Every C file under drivers/ is the source of a binding or of a class in dts/bindings/, and every such source exists.
 3. Every class of dts/bindings/classes.json has its header below include/.
 4. Every directory of soc/ has soc.cmake and soc.dtsi, every one of boards/ has board.cmake. Without a base a SoC also needs
    kw_soc.h and kw_soc_asm.inc, a board board.dts and kw_board.h: every ROM includes them.
 5. No chip.h, board.h or hooks.h: numbers belong into the devicetree, hooks into kw_soc.h and kw_board.h.

Exit code 1 with one line per finding."""
import argparse
import json
import os
import sys

import check_names

TOP = {'arch', 'boards', 'cmake', 'doc', 'drivers', 'dts', 'include', 'lib', 'release', 'scripts', 'soc', 'subsys', 'tests'}
LATER = {'release'}                             # appears with the first frozen ROM
                                                # 첫 ROM을 확정할 때 생긴다
MADE = {'build', '.git', '__pycache__'}         # not part of the project
                                                # 프로젝트에 속하지 않음
OLD = ('chip.h', 'board.h', 'hooks.h')
LEVEL = {'soc': (('soc.cmake', 'soc.dtsi'), ('kw_soc.h', 'kw_soc_asm.inc')),
         'boards': (('board.cmake',), ('board.dts', 'kw_board.h'))}    # always, and in addition without a base
             # 항상 검사하고 기반이 없을 때도 추가로 검사한다


def check(root):
    errors, found = [], []
    for folder, dirs, names in os.walk(root):
        dirs[:] = sorted(d for d in dirs if d not in MADE)
        path = os.path.relpath(folder, root).replace(os.sep, '/')
        if path == '.':
            errors += ['%s/: unknown directory at the top' % d for d in dirs if d not in TOP]
            errors += ['%s/: missing' % d for d in sorted(TOP - LATER - set(dirs))]
        elif not dirs and not names:
            errors.append('%s/: an empty directory' % path)
        found += [n if path == '.' else path + '/' + n for n in sorted(names)]
    errors += ['%s: this kind of header is not used here' % p for p in found if p.split('/')[-1] in OLD]

    def load(path):
        with open(os.path.join(root, path), encoding='utf-8') as f:
            return json.load(f)

    named = []
    for path in [p for p in found if p.startswith('dts/bindings/') and p.endswith('.json')]:
        if path.endswith('/classes.json'):
            for name, c in load(path).items():
                named += c['sources']
                if 'include/' + c['header'] not in found:
                    errors.append('%s: class "%s" has no header include/%s' % (path, name, c['header']))
        elif 'source' in load(path):
            named.append(load(path)['source'])
    drivers = [p for p in found if p.startswith('drivers/') and p.endswith('.c')]
    errors += ['%s: no binding and no class names this source' % p for p in drivers if p not in named]
    errors += ['dts/bindings: the source %s does not exist' % p for p in named if p not in found]

    for top, (always, without_base) in LEVEL.items():
        for name in check_names.subdirs(root, top):
            wanted = always if check_names.base_of(root, top, name) else always + without_base
            errors += ['%s/%s/: %s is missing' % (top, name, n) for n in wanted if '%s/%s/%s' % (top, name, n) not in found]
    return errors


def main():
    p = argparse.ArgumentParser(description='Checks that every file of the project has its place.')
    p.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    errors = check(p.parse_args().root)
    if errors:
        sys.exit('\n'.join('check_tree.py: ' + e for e in errors))


if __name__ == '__main__':
    main()
