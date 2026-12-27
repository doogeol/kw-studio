#!/usr/bin/env python3
"""kwconf: the option table in include/kw/kw_config.h -> cache entries, per-image header, documentation.

  kwconf.py vars    --header H -o OUT.cmake
  kwconf.py resolve --header H --set NAME --cpu-kind NAME [--facts FILE]
                    [--layer 'ORIGIN:NAME=VALUE[,NAME=VALUE]...']... [--uses NAME=FILE]...
                    -o OUT.h --cmake OUT.cmake --cc COMPILER --cflags-file FILE
  kwconf.py check   --header H NAME...
  kwconf.py doc     --header H -o OUT.md

Exit status: 0 ok, 1 the table or a value is wrong, 2 usage.  Notices go to standard output, errors to
standard error.  The defaults and the rules of the table are evaluated by the compiler, never here.
An option whose range is written with hex numbers is an address: hex and without a suffix wherever it is written.
"""
import argparse
import difflib
import os
import re
import subprocess
import sys

TAG = re.compile(r'^/\* @kwopt (KW_CFG_[A-Z0-9_]+) (?:(bool)|(int) (\S+)\.\.(\S+)|(enum) (\w+(?:,\w+)+))$')
KIND_ROW = re.compile(r'^#define (KW_CPU_KIND_\w+)\s+(0x[0-9A-Fa-f]+u)\s+/\* (\S+) ')
ORIGINS = ('soc', 'board', 'image', 'cache', 'image-cache', 'pin')


class ConfError(Exception):
    pass


class Option:
    def __init__(self, name, kind, low, high, symbols, where):
        self.name, self.type, self.low, self.high, self.symbols, self.where = name, kind, low, high, symbols, where
        self.help, self.block = '', []
        self.address = False                            # its range is written in hex
                                                        # 범위를 16진수로 적는다.

    @property
    def spec(self):
        low, high = (f'{n:#x}' if self.address else n for n in (self.low, self.high))
        return {'bool': '0 or 1', 'int': f'{low}..{high}', 'enum': ', '.join(self.symbols)}[self.type]

    @property
    def suffix(self):
        """An option that can exceed INT_MAX is unsigned in C. No other option has a suffix, so that the assembler
        and the linker script can read it; an address needs none, because a hex literal is unsigned by itself."""
        return 'u' if self.type == 'int' and self.high > 2147483647 and not self.address else ''

    @property
    def default(self):
        """Text for people; the effective value always comes from the compiler."""
        values = [line.split(None, 2)[2] for line in self.block if line.startswith(f'#define {self.name} ')]
        return values[0] if len(self.block) == 3 else ' or '.join(values) + ' (depends on other options)'


def integer(text):
    """A C integer literal, or None."""
    if not re.fullmatch(r'[+-]?(0[xX][0-9a-fA-F]+|[1-9][0-9]*|0)[uU]?', text):
        return None
    return int(text.rstrip('uU'), 0)


def parse_header(path):
    with open(path, encoding='utf-8') as f:
        lines = f.read().split('\n')
    options, i = {}, 0
    while i < len(lines):
        if not re.match(r'\s*/\*\s*@kwopt', lines[i]):
            i += 1
            continue
        where = f'{path}:{i + 1}'
        m = TAG.match(lines[i])
        if not m:
            raise ConfError(f'{where}: malformed option: expected /* @kwopt KW_CFG_NAME bool | int LO..HI | enum SYM,SYM...')
        name, low, high = m.group(1), None, None
        if name in options:
            raise ConfError(f'{where}: {name} is declared twice (also {options[name].where})')
        if m.group(3):
            low, high = integer(m.group(4)), integer(m.group(5))
            if low is None or high is None or low > high:
                raise ConfError(f'{where}: {name}: bad range {m.group(4)}..{m.group(5)}')
        o = Option(name, m.group(2) or m.group(3) or m.group(6), low, high, (m.group(7) or '').split(','), where)
        o.address = bool(m.group(3)) and m.group(5).lower().startswith('0x')
        text = []
        i += 1
        while i < len(lines) and not lines[i].endswith('*/'):
            text.append(lines[i])
            i += 1
        text.append(lines[i][:-2] if i < len(lines) else '')
        o.help = ' '.join(t.strip().lstrip('*').strip() for t in text).strip()
        i += 1
        # the block: from "#ifndef NAME" on the next line to its matching #endif
        # 블록은 다음 줄의 "#ifndef NAME"부터 짝이 맞는 #endif까지다.
        if i >= len(lines) or lines[i] != f'#ifndef {name}':
            raise ConfError(f'{where}: {name}: "#ifndef {name}" must follow the comment')
        depth = 0
        while i < len(lines):
            line = lines[i]
            o.block.append(line)
            depth += line.startswith('#if')
            depth -= line.startswith('#endif')
            if not re.match(r'#(if|ifdef|ifndef|elif|else|endif|error|define)\b', line) or \
                    (line.startswith('#define') and not line.startswith(f'#define {name} ')):
                raise ConfError(f'{path}:{i + 1}: {name}: a default block holds conditions, #error and "#define {name} VALUE" only')
            i += 1
            if not depth:
                break
        if depth or not any(line.startswith('#define') for line in o.block):
            raise ConfError(f'{where}: {name}: the default block does not end or defines nothing')
        for line in o.block:
            words = line.split(None, 2)
            if o.address and words[0] == '#define' and not re.fullmatch('0x[0-9a-fA-F]+', words[2]):
                raise ConfError(f'{where}: {name}: default {words[2]}: write an address in hex, without a suffix')
            if words[0] == '#define' and len(words) == 3 and integer(words[2]) is not None and \
                    words[2].lstrip('+-').lower().endswith('u') != bool(o.suffix):
                raise ConfError(f'{where}: {name}: default {words[2]}: write it '
                                f'{"with the suffix u: its range ends above 2147483647" if o.suffix else "without a suffix"}')
        options[name] = o
    if not options:
        raise ConfError(f'{path}: no @kwopt block found')
    return options


def nearest(name, names):
    close = difflib.get_close_matches(name, names, 1, 0.6)
    return f' (did you mean {close[0]}?)' if close else ''


def check(o, value, origin):
    """value: the text of an integer literal or, for an enum, one of its symbols."""
    n = integer(value)
    good = {'bool': n in (0, 1), 'int': n is not None and o.low <= n <= o.high if o.type == 'int' else False,
            'enum': value in o.symbols}[o.type]
    if not good:
        raise ConfError(f'{o.name}={value} ({origin}): must be {o.spec}')


def spelling(o, value):
    """The one text of a value in the generated header: decimal, with the suffix of the option; an address in hex."""
    return value if o.type == 'enum' else f'{integer(value):#x}' if o.address else f'{integer(value)}{o.suffix}'


def write_if_changed(path, text):
    try:
        with open(path, encoding='utf-8') as f:
            if f.read() == text:
                return
    except OSError:
        pass
    os.makedirs(os.path.dirname(path) or '.', exist_ok=True)
    tmp = f'{path}.tmp{os.getpid()}'
    with open(tmp, 'w', encoding='utf-8') as f:
        f.write(text)
    os.replace(tmp, path)


def apply_layers(options, layers, set_name):
    """Lowest layer first.  Returns {name: (value, origin)} and the notices."""
    value, given, notices = {}, {}, []
    for layer in layers:
        origin, colon, rest = layer.rpartition(':')         # the origin may hold a path
                                                            # 출처에 경로가 들어갈 수 있다.
        kind = origin.split(' ')[0]
        if not colon or kind not in ORIGINS:
            raise ConfError(f'--layer {layer}: expected ORIGIN:NAME=VALUE,... with ORIGIN one of {", ".join(ORIGINS)}')
        for item in filter(None, rest.split(',')):
            name, equal, v = item.partition('=')
            if not equal:
                raise ConfError(f'{origin}: "{item}" is not NAME=VALUE')
            if name not in options:
                raise ConfError(f'{origin}: no option {name}{nearest(name, options)}')
            check(options[name], v, origin)
            v = spelling(options[name], v)
            before = given.setdefault(name, {})
            if kind == 'pin':
                for other in ('pin', 'image', 'image-cache'):
                    if other in before and before[other] != v:
                        what = {'pin': 'pinned to', 'image': 'set by CONFIG to', 'image-cache': 'set on the command line to'}[other]
                        raise ConfError(f'{name} is pinned to {v} in {set_name}, but {what} {before[other]} for the same image')
                if before.get('cache', v) != v:
                    notices.append(f'{set_name}: {name} pinned to {v}, command line value {before["cache"]} not applied')
            before[kind] = v
            value[name] = (v, origin)
    return value, notices


def probe(a, header):
    """Runs the compiler's preprocessor: evaluates defaults and rules.  Returns every macro."""
    with open(a.cflags_file, encoding='utf-8') as f:
        flags = [line for line in f.read().split('\n') if line]
    cmd = [a.cc, *flags, '-include', header, '-E', '-dM', '-x', 'c', os.devnull]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        rules = re.findall(r'error: (?:#error )?"(.+)"$', r.stderr, re.M)       # else: a flag or the header is wrong
            # 그 외에는 플래그나 헤더가 잘못됐다.
        raise ConfError('illegal configuration:\n' + '\n'.join('  ' + t for t in rules or [r.stderr.strip()]))
    return dict(re.findall(r'^#define (\w+) ?(.*)$', r.stdout, re.M))


def identity(a, kinds):
    """The lines KW_BOOT_* for --boot-id and --cpu-accept: numbers for C code that compares the header of another image
    with this build. All of them or, without a chip id and a board id, none."""
    ids, accept, origin = {}, [a.cpu_kind], 'the kind of the build'
    for item in a.boot_id:
        where, _, rest = item.rpartition(':')
        key, _, text = rest.partition('=')
        if not where or key not in ('chip', 'board'):
            raise ConfError(f'--boot-id {item}: expected ORIGIN:chip=N or ORIGIN:board=N')
        low, high = (1, 0xFFFE) if key == 'chip' else (0, 0xFFFF)       # board 0: every board of the chip
            # 보드 0은 해당 칩의 모든 보드를 뜻한다.
        n = integer(text)
        if n is None or not low <= n <= high:
            raise ConfError(f'{where}: a {key} id is {low}..0x{high:X}, not {text}')
        ids[key] = (n, where)
    if a.cpu_accept:
        origin, _, rest = a.cpu_accept.rpartition(':')
        accept = [k for k in rest.split(',') if k]
        for k in accept:
            if k not in kinds:
                raise ConfError(f'{origin}: KW_BOARD_BOOT_CPU_ACCEPT: no CPU kind {k}{nearest(k, kinds)}')
        if a.cpu_kind not in accept:
            raise ConfError(f'{origin}: KW_BOARD_BOOT_CPU_ACCEPT does not name {a.cpu_kind}, the kind of this build')
    if len(ids) < 2:
        return []
    mask = sum(1 << integer(kinds[k]) for k in set(accept))
    return [f'#define KW_BOOT_CHIP_ID {ids["chip"][0]} /* {ids["chip"][1]} */',
            f'#define KW_BOOT_BOARD_ID {ids["board"][0]} /* {ids["board"][1]} */',
            f'#define KW_BOOT_CPU_ACCEPT {mask} /* {origin} */']


def cmd_resolve(a, options):
    value, notices = apply_layers(options, a.layer, a.set)
    with open(os.path.join(os.path.dirname(a.header), 'cpu_kind.h'), encoding='utf-8') as f:
        kinds = {m.group(3): m.group(2) for m in map(KIND_ROW.match, f) if m}
    if a.cpu_kind not in kinds:
        raise ConfError(f'--cpu-kind {a.cpu_kind}: not in kw/cpu_kind.h{nearest(a.cpu_kind, kinds)}')
    text = [f'/* Generated by scripts/kwconf.py for set {a.set} ({a.cpu_kind}). Do not edit. */']
    for use in a.uses:
        name, equal, file = use.partition('=')
        if not (name and equal and file):
            raise ConfError(f'--uses {use}: expected NAME=FILE')
        text.append(f'/* uses {name}: {file} */')
    text += ['#ifndef KW_AUTOCONF_H', '#define KW_AUTOCONF_H']
    if a.facts:
        text.append(f'#include "{os.path.basename(a.facts)}"')
    text.append(f'#define KW_CPU_KIND {kinds[a.cpu_kind]} /* {a.cpu_kind} */')
    text += identity(a, kinds)
    text += [f'#define {n} {value[n][0]} /* {value[n][1]} */' for n in options if n in value]
    text = '\n'.join(text + ['#include <kw/kw_config.h>', '#endif', ''])
    # the compiler must accept a header before it becomes the one the build uses
    # 컴파일러가 헤더를 받아들여야 빌드에 쓸 수 있다.
    trial = a.output + '.new'
    write_if_changed(trial, text)
    try:
        macros = probe(a, trial)
    finally:
        os.unlink(trial)
    fragment = [f'# Generated by scripts/kwconf.py for set {a.set}. Do not edit.']
    for n, o in options.items():
        v, seen = n, set()
        while v in macros and v not in seen and (v == n or v not in o.symbols):
            seen.add(v)
            v = macros[v]
        check(o, v, value[n][1] if n in value else 'default')
        fragment.append(f'set(CFG_{n[7:]} "{v if o.type == "enum" else integer(v)}")')
    for n in macros:
        if n.startswith('KW_CFG_') and n not in options:
            raise ConfError(f'{n} is defined without an @kwopt block')
    write_if_changed(a.output, text)
    write_if_changed(a.cmake, '\n'.join(fragment) + '\n')
    for line in notices:
        print(line)


def cmd_vars(a, options):
    out = ['# Generated by scripts/kwconf.py from kw_config.h. Do not edit.']
    for o in options.values():
        text = f'{o.type} {o.spec}, default {o.default}: {o.help} (empty: not set)'
        out.append(f'set({o.name} "" CACHE STRING "{re.sub(r"[;$]", ",", text).replace(chr(92), "/").replace(chr(34), chr(39))}")')
    out.append('set(KW_OPTION_NAMES ' + ' '.join(options) + ')')
    write_if_changed(a.output, '\n'.join(out) + '\n')


def cmd_check(a, options):
    bad = [n for n in a.names if n not in options]
    if bad:
        raise ConfError('\n'.join(f'no option {n}{nearest(n, options)}' for n in bad))


def cmd_doc(a, options):
    out = ['<!-- Generated: scripts/kwconf.py doc (target doc-options). Do not edit. -->',
           '# Configuration options', '', '| Option | Type | Values | Default | Meaning |', '|---|---|---|---|---|']
    out += [f'| `{o.name}` | {o.type} | {o.spec} | {o.default} | {o.help} |' for o in options.values()]
    write_if_changed(a.output, '\n'.join(out) + '\n')


def main():
    p = argparse.ArgumentParser(prog='kwconf.py', description=__doc__.split('\n')[0])
    sub = p.add_subparsers(dest='cmd', required=True)
    for name, fn in (('vars', cmd_vars), ('resolve', cmd_resolve), ('check', cmd_check), ('doc', cmd_doc)):
        s = sub.add_parser(name)
        s.set_defaults(fn=fn)
        s.add_argument('--header', required=True)
        if name == 'check':
            s.add_argument('names', nargs='+')
            continue
        s.add_argument('-o', dest='output', required=True)
        if name == 'resolve':
            s.add_argument('--set', required=True)
            s.add_argument('--cpu-kind', required=True)
            s.add_argument('--facts')
            s.add_argument('--layer', action='append', default=[])
            s.add_argument('--uses', action='append', default=[])
            s.add_argument('--boot-id', action='append', default=[], metavar='ORIGIN:chip|board=N')
            s.add_argument('--cpu-accept', metavar='ORIGIN:KIND[,KIND]...')
            s.add_argument('--cmake', required=True)
            s.add_argument('--cc', required=True)
            s.add_argument('--cflags-file', required=True)
    a = p.parse_args()
    try:
        a.fn(a, parse_header(a.header))
    except (ConfError, OSError) as e:
        print(f'kwconf: error: {e}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
