#!/usr/bin/env python3
"""kw-rom: checks the rules that keep one source tree good for every SoC and board, and a ROM reproducible.

usage: check_names.py [--root DIR]        (DIR = the project, default: the parent of this file's directory)

"Common code" is everything under arch/, drivers/, include/, lib/ and subsys/.
 1. No common code and no build file contains the name of a SoC or a board (a directory of soc/ or boards/): what differs is a
    number, a hook or an erratum of the devicetree, never a decision by name. Comments count.
 2. No common code compares an identity (chip id, board id, ROM version) outside hdr_check(), which must do it.
 3. <devicetree_*.h>, <kw_soc.h>, <kw_soc_asm.inc> and <kw_board.h> are included in angle brackets. The quoted form in a file
    of a base would find the base's own header first and drop the differences of a derivative without any diagnostic.
 4. A derived SoC or board that has one of the files soc.dtsi, kw_soc.h, kw_soc_asm.inc, board.dts, kw_board.h includes the
    one it is derived from, as <base/file>, and no other: it would lose what the levels in between say. The base is the one
    that soc.cmake or board.cmake names, or the next one below it that has the file.
 5. Every kw_soc.h and kw_board.h has an include guard with the name of its directory: with one guard name for two levels the
    content of the base would be skipped.
 6. No common code uses a number of one device node, KW_DT_<LABEL>_<MEMBER>: a driver takes it from the cfg of the device it is
    given. These numbers are for the hooks of SoC and board and for the tests.
 7. Every function table of a driver, const struct kw_<class>_ops <driver>_api, names every member that its class has: the
    functions of the class do not ask, so an empty slot would be a jump to address 0. The compiler does not warn.
 8. Drivers depend on the hardware interface only. Boot policy gets storage and serial I/O through subsystems.
 9. No __DATE__, __TIME__, __TIMESTAMP__, __FILE__ or __BASE_FILE__: they would put the date or a path into the ROM.

Exit code 1 with one line per finding."""
import argparse
import json
import os
import re
import sys

COMMON = ('arch', 'drivers', 'include', 'lib', 'subsys')
HEADERS = ('devicetree_facts.h', 'devicetree_generated.h', 'kw_soc.h', 'kw_soc_asm.inc', 'kw_board.h')
LEVELS = {'soc': ('soc.dtsi', 'kw_soc.h', 'kw_soc_asm.inc'), 'boards': ('board.dts', 'kw_board.h')}
IDENTITY = re.compile(r'\b(KW_DT_CHIP_ID|KW_DT_ROM_VERSION|KW_DT_BOARD_ID|board_id)\b|->\s*rom\b')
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


def device_labels(texts):
    """Labels of all nodes below the node "soc" in these sources of trees, also of those added by &label { ... }."""
    labels, count = {'soc'}, 0
    while len(labels) > count:                          # until a round finds no more: &label may come before its node
                                                        # &label이 노드보다 앞에 올 수 있어 더 이상 찾지 못할 때까지 반복한다
        count = len(labels)
        for text in texts:
            inside = []
            for m in re.finditer(r'(?:(\w+)\s*:\s*)?([\w,.+@&/-]+)\s*\{|\}', strip_comments(text)):
                if m[0] == '}':
                    inside = inside[:-1]
                    continue
                if inside and inside[-1] and m[1]:
                    labels.add(m[1])
                inside.append(any(inside) or m[2] == 'soc' or m[2][0] == '&' and m[2][1:] in labels)
    return labels - {'soc'}


def device_facts(root):
    """Pattern of the numbers of single devices: every label of a device with every member that a binding has."""
    trees = [read(os.path.join(root, p)) for top in ('soc', 'boards', 'dts') for p in files(root, top)
             if p.endswith(('.dts', '.dtsi'))]
    members = {'base'}                                  # class "none"
                                                        # "none" 클래스
    for path in files(root, 'dts/bindings'):
        binding = json.loads(read(os.path.join(root, path)))
        for entry in binding.values() if path.endswith('/classes.json') else [binding]:
            members |= {f['name'] for f in entry.get('cfg', [])}
    return re.compile(r'\bKW_DT_(%s)_(%s)\b' % ('|'.join(sorted(device_labels(trees))), '|'.join(sorted(members))), re.I)


def line_of(text, pos):
    return text.count('\n', 0, pos) + 1


def check_identity(path, text):
    """Looks at whole statements, so that a comparison cannot hide behind a line break."""
    code = strip_comments(text)
    m = re.search(r'^(?:static|KW_HOST_STATIC) uint32_t hdr_check\(.*?^\}', code, flags=re.S | re.M)
    if m:                                               # the one place that must compare identities
                                                        # 식별 정보가 같은지 비교해야 하는 유일한 곳
        code = code[:m.start()] + re.sub(r'[^\n]', ' ', m[0]) + code[m.end():]
    errors = []
    code = re.sub(r'\\\n', '  ', code)
    for m in re.finditer(r'^[ \t]*#[^\n]*|[^;{}#]+', code, flags=re.M):
        if IDENTITY.search(m[0]) and COMPARE.search(re.sub(r'#\s*include[^\n]*', '', m[0])):
            at = m.start() + IDENTITY.search(m[0]).start()
            errors.append('%s:%d: compares an identity outside hdr_check()' % (path, line_of(code, at)))
    return errors


def base_of(root, top, name):
    """The directory that soc.cmake or board.cmake of this one names as its base; '' = none."""
    kind = 'soc' if top == 'soc' else 'board'
    path = os.path.join(root, top, name, kind + '.cmake')
    m = re.search(r'^\s*set\(\s*KW_%s_BASE\s+"?(\w*)"?\s*\)' % kind.upper(), read(path) if os.path.exists(path) else '', re.M)
    return m[1] if m else ''


def check_includes(root, path, text):
    errors, code = [], strip_comments(text)
    for m in re.finditer(r'^[ \t]*#[ \t]*include(?:_next)?[ \t]*"([^"]*)"', code, flags=re.M):
        name = m[1].split('/')[-1]
        if name in HEADERS or name in LEVELS['soc'] + LEVELS['boards']:
            errors.append('%s:%d: "%s": include <%s> in angle brackets' % (path, line_of(text, m.start()), m[1], name))
    level = re.fullmatch(r'(soc|boards)/([^/]+)/([^/]+)', path)
    if not level or level[3] not in LEVELS[level[1]]:
        return errors
    top, base, name = level[1], base_of(root, level[1], level[2]), level[3]
    while base and not os.path.exists(os.path.join(root, top, base, name)):
        base = base_of(root, top, base)
    wanted = ['%s/%s' % (base, name)] if base else []
    found = re.findall(r'^[ \t]*#[ \t]*include[ \t]*<([^>]*/%s)>' % re.escape(name), code, flags=re.M)
    if found != wanted:
        errors.append('%s: includes %s, but the base has %s' % (path, ', '.join(found) or 'no file of a base',
                                                                ', '.join(wanted) or 'none'))
    return errors


def check_guard(path, text):
    m = re.fullmatch(r'(?:soc|boards)/([^/]+)/kw_(soc|board)\.h', path)
    if not m:
        return []
    guard = 'KW_%s_%s_H' % (m[2].upper(), m[1].upper())
    if re.match(r'\s*#ifndef[ \t]+%s\s+#define[ \t]+%s\s' % (guard, guard), strip_comments(text)):
        return []
    return ['%s: the include guard must be %s' % (path, guard)]


def members_of_classes(root):
    """class -> members of its struct kw_<class>_ops, from the headers in include/kw/drivers/."""
    classes = {}
    for path in files(root, 'include/kw/drivers'):
        for name, body in re.findall(r'^struct kw_(\w+)_ops \{(.*?)^\};', strip_comments(read(os.path.join(root, path))), re.S | re.M):
            classes[name] = re.findall(r'\(\*(\w+)\)\(|(\w+)\[', body)
            classes[name] = [function or array for function, array in classes[name]]
    return classes


def check_tables(path, text, classes):
    errors, code = [], strip_comments(text)
    for m in re.finditer(r'\bstruct\s+kw_(\w+)_ops\s+(\w+)\s*=\s*\{(.*?)\};', code, flags=re.S):
        entries = [name for name, value in re.findall(r'\.\s*(\w+)\s*=\s*(\w+|\{)', m[3]) if value not in ('0', 'NULL')]
        where = '%s:%d: %s' % (path, line_of(code, m.start()), m[2])
        errors += ['%s has no .%s: calling it would be a jump to address 0' % (where, name)
                   for name in classes.get(m[1], ()) if name not in entries]
        if not classes.get(m[1]):
            errors.append('%s: no header of include/kw/drivers/ has the members of struct kw_%s_ops' % (where, m[1]))
    return errors


def check_layers(path, text):
    headers = re.findall(r'^\s*#\s*include\s*[<"]kw/([^>"]+)[>"]', strip_comments(text), re.M)
    driver = path.startswith(('drivers/', 'include/kw/drivers/')) or path == 'include/kw/driver.h'
    protocol = path.startswith(('subsys/emmc/', 'subsys/stream/')) or path in ('include/kw/emmc.h', 'include/kw/stream.h')
    subsystem = protocol or path.startswith('subsys/storage/') or path in (
        'include/kw/storage.h', 'include/kw/block.h', 'include/kw/typed.h', 'include/kw/class.h')
    errors = []
    for header in headers:
        if driver and header in ('rom.h', 'rom_main.h', 'boot_policy.h', 'storage.h', 'stream.h', 'emmc.h', 'typed.h', 'block.h'):
            errors.append('%s: layer violation: a driver includes kw/%s' % (path, header))
        if subsystem and header in ('rom.h', 'rom_main.h', 'boot_policy.h'):
            errors.append('%s: layer violation: a subsystem includes boot policy' % path)
        if protocol and header == 'storage.h':
            errors.append('%s: layer violation: a protocol includes slot selection' % path)
        if path.startswith('subsys/boot/') and (header.startswith('drivers/') or header in ('emmc.h', 'typed.h')):
            errors.append('%s: layer violation: use storage.h or stream.h instead of kw/%s' % (path, header))
    return errors


def check(root):
    errors = []
    names = subdirs(root, 'soc') + subdirs(root, 'boards')
    if not names:
        return ['no SoC and no board found']
    any_name = re.compile(r'(?<![A-Za-z0-9])(%s)(?![A-Za-z0-9])' % '|'.join(sorted(names, key=len, reverse=True)), re.I)
    common = [path for top in COMMON for path in files(root, top)]
    for path in common + ['CMakeLists.txt'] + list(files(root, 'cmake')):
        for no, line in enumerate(read(os.path.join(root, path)).splitlines(), 1):
            m = any_name.search(line)
            if m:
                errors.append('%s:%d: contains the name "%s"' % (path, no, m[1]))
    if not re.search(r'^(?:static|KW_HOST_STATIC) uint32_t hdr_check\(', read(os.path.join(root, 'subsys/boot/rom_image.c')), flags=re.M):
        errors.append('subsys/boot/rom_image.c: hdr_check() not found: the check of identities is blind')
    one_device, classes = device_facts(root), members_of_classes(root)
    for path in common:
        text = read(os.path.join(root, path))
        errors += check_identity(path, text) + check_tables(path, text, classes) + check_layers(path, text)
        for m in one_device.finditer(strip_comments(text)):
            errors.append('%s:%d: %s is a number of one device: take it from the cfg of the device'
                          % (path, line_of(text, m.start()), m[0]))
    for path in common + list(files(root, 'soc')) + list(files(root, 'boards')) + list(files(root, 'dts')):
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
