#!/usr/bin/env python3
"""kw-rom: checks the rules that keep one source tree good for every chip and board, and a ROM reproducible.

usage: check_names.py [--root DIR]        (DIR = the project, default: the parent of this file's directory)

 1. No file of src/ and no build file contains the name of a chip or a board (a directory of chips/ or boards/): what
    differs is a number, a hook or an erratum flag of the chip, never a decision by name. Comments count.
 2. No file of src/ compares an identity (chip id, board id, ROM version) outside hdr_check(), which must do it.
 3. <chip.h>, <board.h>, <hooks.h> and <start.inc> are included in angle brackets. The quoted form in a file of a base
    would find the base's own header first and drop the differences of a derivative without any diagnostic. The only
    exception is the first step of a derivation: chips/x/chip.h includes "../<base>/chip.h", and so on. The base must be
    the one that chip.cmake names.
 4. Every chip.h, board.h and hooks.h has an include guard that contains the name of its directory: with one guard name
    for two levels the content of the base would be skipped.
 5. No __DATE__, __TIME__, __TIMESTAMP__, __FILE__ or __BASE_FILE__: they would put the date or a path into the ROM.

Exit code 1 with one line per finding."""
import argparse
import os
import re
import sys

HEADERS = ('chip.h', 'board.h', 'hooks.h', 'start.inc')
IDENTITY = re.compile(r'\b(KW_CHIP_ID|KW_ROM_VERSION|board_id)\b|->\s*rom\b')
COMPARE = re.compile(r'[=!]=|(?<![<])<=?(?!<)|(?<![->])>=?(?!>)|\bswitch\b|\bcase\b|^\s*#\s*(el)?if\b')
MOVING = re.compile(r'\b(__DATE__|__TIME__|__TIMESTAMP__|__FILE__|__BASE_FILE__)\b')


def read(path):
    with open(path, encoding='utf-8') as f:
        return f.read()


def strip_comments(text):
    return re.sub(r'/\*.*?\*/|//[^\n]*', lambda m: re.sub(r'[^\n]', ' ', m[0]), text, flags=re.S)


def files(root, top):
    for d, dirs, names in os.walk(os.path.join(root, top)):
        dirs.sort()
        for n in sorted(names):
            if not n.startswith('.'):
                yield os.path.relpath(os.path.join(d, n), root).replace(os.sep, '/')


def subdirs(root, top):
    d = os.path.join(root, top)
    return sorted(n for n in os.listdir(d) if os.path.isdir(os.path.join(d, n)) and not n.startswith('.'))


def line_of(text, pos):
    return text.count('\n', 0, pos) + 1


def check_identity(path, text):
    """Looks at whole statements, so that a comparison cannot hide behind a line break."""
    code = strip_comments(text)
    m = re.search(r'^static uint32_t hdr_check\(.*?^\}', code, flags=re.S | re.M)
    if m:                                               # the one place that must compare identities
        code = code[:m.start()] + re.sub(r'[^\n]', ' ', m[0]) + code[m.end():]
    errors = []
    code = re.sub(r'\\\n', '  ', code)
    for m in re.finditer(r'^[ \t]*#[^\n]*|[^;{}#]+', code, flags=re.M):
        if IDENTITY.search(m[0]) and COMPARE.search(re.sub(r'#\s*include[^\n]*', '', m[0])):
            at = m.start() + IDENTITY.search(m[0]).start()
            errors.append('%s:%d: compares an identity outside hdr_check()' % (path, line_of(code, at)))
    return errors


def check_includes(root, path, text):
    errors = []
    level = re.fullmatch(r'(chip|board)s/([^/]+)/([^/]+)', path)
    for m in re.finditer(r'^[ \t]*#[ \t]*include[ \t]*"([^"]*)"', strip_comments(text), flags=re.M):
        name = m[1].split('/')[-1]
        if name not in HEADERS:
            continue
        where = '%s:%d' % (path, line_of(text, m.start()))
        if not level or name != level[3] or not re.fullmatch(r'\.\./[^./]+/' + re.escape(name), m[1]):
            errors.append('%s: "%s": include <%s> in angle brackets' % (where, m[1], name))
        elif level[1] == 'chip':
            base = m[1].split('/')[1]
            cmake = os.path.join(root, 'chips', level[2], 'chip.cmake')
            named = re.search(r'set\(\s*KW_CHIP_BASE\s+"?(\w*)"?\s*\)', read(cmake)) if os.path.exists(cmake) else None
            if not named or named[1] != base:
                errors.append('%s: the base is "%s", chip.cmake names "%s"' % (where, base, named[1] if named else ''))
    return errors


def check_guard(path, text):
    m = re.fullmatch(r'(chips|boards)/([^/]+)/(chip|board|hooks)\.h', path)
    if not m:
        return []
    guard = 'KW_%s_%s_H' % (m[3].upper(), m[2].upper())
    if re.match(r'\s*#ifndef[ \t]+%s\s+#define[ \t]+%s\s' % (guard, guard), strip_comments(text)):
        return []
    return ['%s: the include guard must be %s' % (path, guard)]


def check(root):
    errors = []
    names = subdirs(root, 'chips') + subdirs(root, 'boards')
    if not names:
        return ['no chip and no board found']
    any_name = re.compile(r'(?<![A-Za-z0-9])(%s)(?![A-Za-z0-9])' % '|'.join(sorted(names, key=len, reverse=True)), re.I)
    src = list(files(root, 'src'))
    for path in src + ['CMakeLists.txt'] + list(files(root, 'cmake')):
        for no, line in enumerate(read(os.path.join(root, path)).splitlines(), 1):
            m = any_name.search(line)
            if m:
                errors.append('%s:%d: contains the name "%s"' % (path, no, m[1]))
    if not re.search(r'^static uint32_t hdr_check\(', read(os.path.join(root, 'src/rom_image.c')), flags=re.M):
        errors.append('src/rom_image.c: hdr_check() not found: the check of identities is blind')
    for path in src:
        errors += check_identity(path, read(os.path.join(root, path)))
    for path in src + list(files(root, 'chips')) + list(files(root, 'boards')):
        text = read(os.path.join(root, path))
        errors += check_includes(root, path, text) + check_guard(path, text)
        for m in MOVING.finditer(strip_comments(text)):
            errors.append('%s:%d: %s makes the ROM depend on when or where it is built'
                          % (path, line_of(text, m.start()), m[1]))
    return errors


def main():
    p = argparse.ArgumentParser(description='Checks names, includes and identities in the sources of the ROM.')
    p.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    errors = check(p.parse_args().root)
    if errors:
        sys.exit('\n'.join('check_names.py: ' + e for e in errors))


if __name__ == '__main__':
    main()
