#!/usr/bin/env python3
"""Tests of scripts/kwgate.py and of the *.gates files of the tree.

Cases that need a compiler for Arm or a host compiler, and those that build a copy of the tree, are skipped without it."""
import glob
import itertools
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import unittest

import test_build_system as base
from test_build_system import BuildSystem
from tooltest import ROOT, ToolTest

import kwcheck                                                       # noqa: E402  (tooltest adds scripts/ to the path)
import kwelf                                                         # noqa: E402
import kwgate                                                        # noqa: E402
from kwid import id32                                                # noqa: E402

sys.path.insert(0, os.path.join(ROOT, 'tests', 'subsys', 'module'))
from test_kwmod import FLAGS, WARNINGS                               # noqa: E402

GCC = 'arm-none-eabi-gcc'
HOST_CC = shutil.which('cc')
arm = unittest.skipUnless(shutil.which(GCC), f'needs {GCC}')
host = unittest.skipUnless(HOST_CC, 'needs a host compiler')
CLASSES = os.path.join(ROOT, 'dts/bindings/classes.json')

# {name: type text of the declaration as kwmod.py writes it; '' = nodecl, 'var ...' = a variable}
SMALL = {
    'read': 'func(int32,*byte,uint32)int32', 'open': 'func(*uint8,int32,...)int32', 'getpid': 'func()int32',
    'opendir': 'func(*uint8)*kw_px_dir{fd int32;pos [2]uint32;}#12', 'create': 'func(*uint32,*attr{a int32;}#32,func(*byte)*byte,*byte)int32',
    'five': 'func(int32,int32,int32,int32,int32)int32', 'vprintf': '', 'table': 'var [4]uint8', 'memcpy': 'func(*byte,*byte,uint32)*byte',
    'stop': 'func(int32)', 'wide': 'func(uint64)int32', 'late': 'func()uint64', 'real': 'func(float32)int32', 'copy': 'func(pair{a int32;b int32;}#8)int32',
    'names': 'func(*uint8,*uint8,*uint8)int32', 'both': 'func(*spec{s uint32;}#8,*spec{s uint32;}#8)int32', 'sized': 'func(*byte,uint32)uint32',
    'fetch': 'func(*kw_device{api *byte;cfg *byte;state *kw_devstate;}#20,*byte,uint32)int32', 'drop': 'func(*kw_device)', 'rate': 'func(*kw_device)uint32',
    'other': 'func(*kw_device_id{n uint32;}#4)int32', 'link': 'func(*byte)*kw_device'}

# The gates of the POSIX layer without its options, and what they are lines for
POSIX_GATES = '''
keep exit
open            gate  kw_posix_open            str val
close           gate  kw_posix_close           val
read            gate  kw_posix_read            val wbuf:2 val
write           gate  kw_posix_write           val rbuf:2 val
lseek           gate  kw_posix_lseek           val val val
unlink          gate  kw_posix_unlink          str
stat            gate  kw_posix_stat            str out:22
__errno         gate  kw_posix_errno
clock_gettime   gate  kw_posix_clock_gettime   val out:4
nanosleep       gate  kw_user_nanosleep        in:4 ptr
usleep          gate  kw_posix_usleep          val
sleep           gate  kw_posix_sleep           val
exit            gate  kw_posix_exit            val
_exit           gate  kw_posix_exit            val
abort           gate  kw_posix_abort
getpid          gate  kw_posix_getpid
printf          ufn   kw_user_printf +write
vprintf         ufn   kw_user_vprintf +write
dprintf         ufn   kw_user_dprintf +write
vdprintf        ufn   kw_user_vdprintf +write
puts            ufn   kw_user_puts +write
putchar         ufn   kw_user_putchar +write
getchar         ufn   kw_user_getchar +read
snprintf        pure
vsnprintf       pure
'''
POSIX_H = '''
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
struct timespec { int64_t tv_sec; int32_t tv_nsec; int32_t pad; };
struct stat { uint32_t words[22]; };
#define TWICE(result, name, ...) result name(__VA_ARGS__); result kw_posix_##name(__VA_ARGS__)
TWICE(int, open, const char *, int, ...); TWICE(int, close, int); TWICE(int, read, int, void *, size_t);
TWICE(int, write, int, const void *, size_t); TWICE(int32_t, lseek, int, int32_t, int); TWICE(int, unlink, const char *);
TWICE(int, stat, const char *, struct stat *); int *__errno(void); int *kw_posix_errno(void);
TWICE(int, clock_gettime, int, struct timespec *); TWICE(int, nanosleep, const struct timespec *, struct timespec *);
TWICE(int, usleep, uint32_t); TWICE(uint32_t, sleep, uint32_t); TWICE(void, exit, int); void _exit(int); TWICE(void, abort, void);
TWICE(int, getpid, void); TWICE(int, printf, const char *, ...); TWICE(int, vprintf, const char *, va_list);
TWICE(int, dprintf, int, const char *, ...); TWICE(int, vdprintf, int, const char *, va_list); TWICE(int, puts, const char *);
TWICE(int, putchar, int); TWICE(int, getchar, void); TWICE(int, snprintf, char *, size_t, const char *, ...);
TWICE(int, vsnprintf, char *, size_t, const char *, va_list);
'''
# The part of kw/user.h that the generated files use. It declares three targets with their own prototypes, and it brings
# in <string.h>: the generated file must not contradict either.
USER_H = '''#ifndef KW_USER_H
#define KW_USER_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
typedef intptr_t (*kw_gate_fn)(uintptr_t a0, uintptr_t a1, uintptr_t a2, uintptr_t a3);
struct kw_gate { kw_gate_fn fn; uint8_t spec[4]; };
struct kw_gate_key { uint32_t key; uintptr_t addr; };
extern const struct kw_gate kw_gates[];
extern const uint8_t kw_ngates;
extern const uint8_t kw_gate_style[3];
extern const char kw_gate_stubs[];
extern const struct kw_gate_key kw_gate_keys[];
extern const uint16_t kw_ngate_keys;
struct kw_timespec;
int kw_user_nanosleep(const struct kw_timespec *req, struct kw_timespec *rem);
int kw_user_pthread_join(uint32_t th, void **ret);
intptr_t kw_user_dispatch(uint32_t n, const volatile uintptr_t *uf);
#endif
'''


def key_of(name, tag):
    return id32(f'{name}\0{tag}'.encode()) | 1


def exported(text):
    """Names in the export lines of a C source, whatever its #if say."""
    return re.findall(r'(?m)^[ \t]*KW_EXPORT(?:_THIN|_AS|_ATTR)?\s*\(\s*\w+\s*,\s*(\w+)', kwcheck.strip_comments(text))


class Case(ToolTest):
    def exports(self, exports, cpu='cortex-m0', tagalg=1, out='t', after=';K=1,', app=()):
        """Writes the three files of the export step; the names in `app` are of that group, the others of group kernel."""
        rows = []
        for name, text in sorted(exports.items()):
            kind = 'data' if text.startswith('var ') else 'func'
            rows.append((name, kind, f'v=0;{kind};{text if tagalg else ""}{after}'))
        self.write(out + '.keys', f'kwkeys 1 cpu={cpu} tagalg={tagalg}\n' + ''.join(f'{key_of(n, t):08x} {k} {n}\n' for n, k, t in rows))
        self.write(out + '.abi', ''.join(f'{n} {key_of(n, t):08x} {t}\n' for n, _, t in rows))
        self.write(out + '.json', json.dumps({
            'format': 1, 'cpu': cpu, 'tagalg': tagalg, 'groups': {g: {'all': g != 'extra', 'headers': []} for g in ('kernel', 'app', 'extra')},
            'exports': [{'name': n, 'target': n, 'group': 'app' if n in app else 'kernel', 'owner': 'x', 'file': 'part/unit.c', 'line': 100 + i,
                         'key': f'0x{key_of(n, t):08x}', 'v': 0, 'kind': k, 'nodecl': False} for i, (n, k, t) in enumerate(rows)]}))

    def gen(self, *gates, status=0, text='', arch='arm', out='t', groups='ALL', classes=CLASSES):
        """Runs the tool on the files of `out` and on `gates`: names of files, or text for part/a.gates."""
        paths = [self.path(g) if g.endswith('.gates') else self.write('part/a.gates', g) for g in gates]
        r = self.run_tool('kwgate.py', 'gen', '--json', self.path(out + '.json'), '--groups', groups, '--keys', self.path(out + '.keys'),
                          '--abi', self.path(out + '.abi'), '--classes', classes, '--arch', arch, '-o', self.path('gen'), *paths)
        self.expect(r, status, text)
        if status:
            self.assertRegex(r.stderr, r'\A(kwgate: .+\n)+\Z')
            self.assertEqual(glob.glob(self.path('gen/kw_gate*')), [])
        return r

    def text(self, name):
        with open(self.path(name), encoding='utf-8') as f:
            return f.read()

    def numbers(self):
        """{name of a gate: (number, target, the four description bytes)} of the generated table"""
        return {m[2]: (int(m[1]), m[3], [int(b, 16) for b in m[4].split(', ')]) for m in re.finditer(
            r'/\* +(\d+) (\w+) \*/ \{ \(kw_gate_fn\)kw_gs_(\w+), \{ (.*?) \} \}', self.text('gen/kw_gates.c'))}

    def cc(self, *args, compiler=GCC):
        r = subprocess.run([compiler, *map(str, args)], capture_output=True, text=True, errors='replace', timeout=120)
        self.assertEqual(r.returncode, 0, r.stderr)


class Lines(Case):
    """What a line says, checked against three-line files."""

    def refuse(self, line, text, **exports):
        """The second of three lines is the wrong one."""
        have = exports or {line.split()[0]: SMALL[line.split()[0]]}
        self.exports(have)
        r = self.gen(f'# a component\n{line}\n# end\n', status=1, text=text)
        self.assertRegex(r.stderr, r'(?m)^kwgate: \S*part/a\.gates:2: ')

    def test_errors_of_a_gate(self):
        for line, text in (
                ('five gate f val val val val', 'five: it has 5 parameters, but a gate passes at most four'),
                ('five gate f val val val val val', 'has 5 SPECs, but a gate passes at most four'),
                ('wide gate f val', 'parameter 0 is of 64 bits'),
                ('late gate f', 'the result is of 64 bits'),
                ('real gate f val', 'parameter 0 is a floating point number'),
                ('copy gate f val', 'parameter 0 is of a structure type'),
                ('read gate f val wbuf:2', '2 SPECs for 3 parameters'),
                ('getpid gate f val', '1 SPECs for 0 parameters'),
                ('open gate f str', '1 SPECs for 2 parameters'),
                ('read gate f val val val', 'parameter 1 is a pointer, and val lets it through unchecked'),
                ('create gate f out:1 inopt:8 val ptr', 'parameter 2 is a pointer'),
                ('read gate f ptr wbuf:2 val', 'parameter 0 is an integer: write val, not ptr'),
                ('read gate f str wbuf:2 val', 'parameter 0 is an integer: write val, not str'),
                ('read gate f val wbuf:1 val', r'wbuf:1: argument 1, the number of bytes, is not an integer parameter'),
                ('read gate f val rbuf:3 val', r'rbuf:3: argument 3'),
                ('open gate f rbuf:2 val val', r"rbuf:2: the number of bytes is not an integer parameter: that argument stands for '\.\.\.'"),
                ('both gate f in:9 ptr', 'in:9: the kernel copies 1 to 8 words'),
                ('both gate f ptr inopt:9', 'inopt:9: the kernel copies 1 to 8 words'),
                ('both gate f in:0 ptr', 'in:0'),
                ('both gate f out:32 ptr', 'out:32: 1 to 31 words'),
                ('both gate f in:2 inopt:2', "two 'in' in one line"),
                ('names gate f str str str', "three 'str' in one line"),
                ('opendir gate:num f str', 'the result is not int'),
                ('stop gate:num f val', 'the result is not int'),
                ('read gate:null f val wbuf:2 val', 'the result is not a pointer'),
                ('stop gate:null f val', 'the result is not a pointer'),
                ('read gate:kw f val ptr val val', '4 SPECs for 3 parameters'),
                ('opendir gate:kw f str', 'gate:kw answers with KW_EINVAL, but the result is not int'),
                ('rate gate:kw f dev:any', 'gate:kw answers with KW_EINVAL, but the result is not int'),
                ('fetch gate:kw f ptr wbuf:2 val', 'parameter 0 is a device: write dev:CLASS or dev:any, not ptr'),
                ('fetch gate:kw f in:5 wbuf:2 val', 'parameter 0 is a device: .* not in'),
                ('fetch gate:kw f out:5 wbuf:2 val', 'parameter 0 is a device: .* not out'),
                ('fetch gate:kw f rbuf:2 wbuf:2 val', 'parameter 0 is a device: .* not rbuf'),
                ('fetch gate:kw f val wbuf:2 val', 'parameter 0 is a device: .* not val'),
                ('drop gate:kw f str', 'parameter 0 is a device: .* not str'),
                ('fetch gate:kw f dev:any dev:any val', r'parameter 1 is no const struct kw_device \*'),
                ('fetch gate:kw f dev:any wbuf:2 dev:any', r'parameter 2 is no const struct kw_device \*'),
                ('other gate:kw f dev:any', r'parameter 0 is no const struct kw_device \*'),
                ('vprintf gate f val', r'without a declaration \(nodecl\).*only pure, ufn or deny'),
                ('table gate f', 'is a variable'), ('table pure', 'is a variable'), ('table ufn f', 'is a variable')):
            with self.subTest(line):
                self.refuse(line, text)

    def test_errors_of_the_form(self):
        """They are errors for a name that the image does not export, too."""
        for line, text in (
                ('read', "nothing is said about read: write 'deny read' or a class behind it"),
                ('read gates f', "'gates' is no class"), ('read deny', "'deny' is no class.*'deny NAME"),
                ('read gate', 'gate needs the name of the function'), ('read ufn', 'ufn needs the name of the function'),
                ('read ufn f val', 'a ufn has no SPEC'), ('read pure f', 'nothing stands behind pure'),
                ('deny', 'deny without a name'), ('deny read, open', "'read,' is not a C identifier"),
                ('read gate f(x) val', r"'f\(x\)' is not a C identifier"), ('9 pure', "'9' is not a C identifier"),
                ('read gate f val wbuf val', "'wbuf' is no SPEC"), ('read gate f val out:-1 val', "'out:-1' is no SPEC"),
                ('read gate f val ioc:1 val', "'ioc:1' is no SPEC"),
                ('read gate f val dev val', "'dev' is no SPEC"), ('read gate f val dev: val', "'dev:' is no SPEC"),
                ('read gate:kw f dev:flsh', "dev:flsh: 'flsh' is no class with functions: any clock "),
                ('read gate:kw f dev:none', "dev:none: 'none' is no class with functions"),
                ('read gate:kw f dev:test', 'the class has number 250 in classes.json, but a gate can name only 1 to 31'),
                ('read gate +open', 'gate needs the name of the function'), ('read pure +open', r"nothing stands behind pure, but here '\+open'"),
                ('read ufn f +', "'' is not a C identifier"), ('read ufn f +a-b', "'a-b' is not a C identifier"),
                ('read gate f +open val', r"'\+open' is no SPEC"), ('keep', 'keep without a name'), ('keep a.b', "'a.b' is not a C identifier"),
                ('keep getpid', 'keep getpid: no .gates file has a gate line for getpid'),
                ('keep nobody', 'keep nobody: no .gates file has a gate line for nobody')):
            for name in ('read', 'getpid'):
                with self.subTest(line, exported=name):
                    self.exports({name: SMALL[name]})
                    r = self.gen(f'\n{line}\n\n', 'part/b.gates' if self.write('part/b.gates', 'deny getpid\n') else '', status=1, text=text)
                    self.assertIn('part/a.gates:2: ', r.stderr)

    def test_every_error_is_reported_at_once(self):
        self.exports({n: SMALL[n] for n in ('read', 'getpid', 'wide')})
        r = self.gen('read gate f\nwide gate f val\n', status=1)
        self.assertEqual(len(r.stderr.splitlines()), 3, r.stderr)

    def test_what_is_accepted(self):
        for line, spec in (
                ('open gate f str val', [0x20, 0, 0, 0]), ('open gate f str val val', [0x20, 0, 0, 0]),
                ('create gate:num f out:1 inopt:8 ptr ptr', [0x81, 0x68, 0, 0]), ('read gate f val wbuf:2 val', [0, 0xC2, 0, 0]),
                ('sized gate f rbuf:1 val', [0xA1, 0, 0, 0]), ('both gate f in:8 out:31', [0x48, 0x9F, 0, 0]),
                ('opendir gate:null f str', [0x20, 0, 0, 0]), ('stop gate f val', [0] * 4), ('getpid gate f', [0] * 4),
                ('fetch gate:kw f dev:flash wbuf:2 val', [0xE9, 0xC2, 0, 0]), ('fetch gate f dev:any ptr val', [0xE0, 0, 0, 0]),
                ('drop gate:kw f dev:hwlock', [0xEC, 0, 0, 0]), ('link gate:null f ptr', [0] * 4)):
            with self.subTest(line):
                name = line.split()[0]
                for after in ('', ';K=1,', ';kw_x{a int32;}#4;K=1,'):       # what may follow a declaration in exports.abi
                    self.exports({name: SMALL[name]}, after=after)
                    self.gen(line + '   # a comment\n')
                    self.assertEqual(self.numbers(), {name: (0, 'f', spec)})


class Exports(Case):
    """Every export of the image stands in exactly one line."""
    TWO = {n: SMALL[n] for n in ('read', 'getpid')}

    def test_no_line(self):
        self.exports(self.TWO)
        self.gen('deny getpid\n', status=1, text=r'part/unit\.c:101: read is exported, but no \.gates file says')
        self.gen('deny getpid\n', status=1, text=r"part/unit\.c:101: read is exported, .* write 'deny read' into \S*part/a\.gates ")
        self.gen(status=1, text=r'part/unit\.c:101: .* into a new file part/part\.gates beside this source')
        self.write('counterpart/a.gates', 'deny getpid\n')                  # another directory whose name ends alike
        self.gen('counterpart/a.gates', status=1, text=r'into a new file part/part\.gates')

    def test_the_advice_is_enough(self):
        self.exports(self.TWO)
        r = self.gen(status=1)
        for line in re.findall(r"write '(deny \w+)' into a new file (\S+)", r.stderr):
            with open(self.path('part.gates'), 'a', encoding='utf-8') as f:
                f.write(line[0] + '\n')
        self.gen('part.gates', text='0 gates, 0 functions without a gate, 2 names denied')

    def test_two_lines(self):
        self.exports(self.TWO)
        self.write('part/b.gates', 'read gate f val wbuf:2 val\n')
        for text in ('deny getpid\nread gate g val wbuf:2 val\n', 'deny getpid\ndeny read\n', 'deny getpid read\n'):
            with self.subTest(text):
                self.gen(text, 'part/b.gates', status=1, text=r'part/b\.gates:1: read has a line already \(\S*part/a\.gates:\d\)')
        for text in ('deny getpid read getpid\n', 'deny getpid\ngetpid gate f\ndeny read\n'):
            with self.subTest(text):
                self.gen(text, status=1, text=r'getpid has a line already')

    def test_a_file_that_is_named_twice_is_one_file(self):
        self.exports(self.TWO)
        self.write('part/b.gates', 'deny read getpid\n')
        self.gen('part/b.gates', 'part/../part/b.gates', text='2 names denied')

    def test_denied_and_unknown_names(self):
        """A denied name has no key in the table, which refuses the program; a name that is not exported is skipped."""
        self.exports(self.TWO)
        self.gen('deny read\ngetpid gate f\nunlink gate f str\nstat pure\ndeny rmdir rmdir\n',
                 text='1 gates, 0 functions without a gate, 1 names denied')
        text = self.text('gen/kw_gates.c')
        self.assertIn('kw_ngate_keys = 1;', text)
        self.assertNotRegex(text, r'read|unlink|stat\b|rmdir')

    def test_order(self):
        """Numbers go by failure style, then by name, whatever the order of files and lines."""
        have = {n: SMALL[n] for n in ('read', 'open', 'opendir', 'create', 'sized', 'getpid', 'memcpy', 'drop', 'fetch')}
        lines = ['read gate a val wbuf:2 val', 'opendir gate:null b str', 'create gate:num c out:1 inopt:8 ptr ptr', 'open gate d str val',
                 'memcpy pure', 'deny sized getpid', 'fetch gate:kw e dev:any wbuf:2 val', 'drop gate:kw f dev:any']
        self.exports(have)
        seen = set()
        for i, order in enumerate(itertools.islice(itertools.permutations(lines), 0, 40320, 5000)):
            names = [self.write(f'part/{i}{j}.gates', '\n'.join(order[j::3]) + '\n') for j in range(3)]
            self.gen(*names)
            seen.add(self.text('gen/kw_gates.c') + self.text('gen/kw_gate_stubs.S'))
        self.assertEqual(len(seen), 1)
        self.assertEqual({n: g[0] for n, g in self.numbers().items()}, {'open': 0, 'read': 1, 'create': 2, 'opendir': 3, 'drop': 4, 'fetch': 5})
        self.assertIn('kw_gate_style[3] = { 2, 3, 4 };', seen.pop())
        keys = [int(k, 16) for k in re.findall(r'\{ (0x\w{8})u', self.text('gen/kw_gates.c'))]
        self.assertEqual(keys, sorted(keys))
        self.assertEqual(len(keys), 7)

    def test_number_of_gates(self):
        names = [f'f{n:03}' for n in range(255)]
        for count, status in ((254, 0), (255, 1)):
            self.exports(dict.fromkeys(names[:count], 'func()int32'))
            self.gen(''.join(f'{n} gate g\n' for n in names), status=status, text='' if not status else '255 gates, but there are only 254 numbers')
        self.exports(dict.fromkeys(names, 'func()int32'))
        self.gen(''.join(f'{n} gate g\n' for n in names[:254]) + 'f254 pure\n', text='254 gates, 1 functions')
        self.assertIn('svc   #253\n', self.text('gen/kw_gate_stubs.S'))


class Choice(Case):
    """The tables hold the names of the export table and what these need."""
    HAVE = {n: SMALL[n] for n in ('read', 'open', 'getpid', 'stop', 'memcpy', 'sized', 'vprintf', 'opendir')}
    LINES = 'keep stop\nread gate f_read val wbuf:2 val +open\nopen gate f_open str val\ngetpid gate f_pid\nstop gate f_stop val\n' \
            'memcpy pure\ndeny sized\nvprintf ufn f_print +read\nopendir gate:null f_dir str\n'

    def held(self):
        text = self.text('gen/kw_gates.c')
        return {n: g[0] for n, g in self.numbers().items()}, set(re.findall(r'\}, /\* (\w+): ', text)), text

    def test_groups(self):
        self.exports(self.HAVE, app=('getpid', 'vprintf', 'sized'))
        self.gen(self.LINES, text='5 gates, 2 functions without a gate, 1 names denied')
        self.gen(self.LINES, groups='app', text='4 gates, 1 functions without a gate, 1 names denied')
        numbers, keys, text = self.held()
        self.assertEqual(numbers, {'getpid': 0, 'open': 1, 'read': 2, 'stop': 3})     # through two names; stop: keep
        self.assertEqual(keys, {'getpid', 'vprintf'})
        self.assertNotRegex(text, 'memcpy|f_dir|sized')                               # not referenced, so not linked
        self.assertEqual(self.text('gen/kw_gate_stubs.S').count('svc'), 4)
        self.gen(self.LINES, groups='kernel,app')
        both = self.held()
        self.gen(self.LINES, groups='app,ALL')
        self.assertEqual(self.held(), both)

    def test_nothing_is_chosen(self):
        """The image that export-report compares with has the gates of the start code only."""
        self.exports(self.HAVE)
        self.gen(self.LINES, groups='', text='1 gates, 0 functions without a gate, 0 names denied')
        self.assertEqual(self.held()[:2], ({'stop': 0}, set()))
        self.gen(self.LINES, groups='extra')
        self.assertEqual(self.held()[:2], ({'stop': 0}, set()))

    def test_a_name_that_is_not_chosen_is_checked_all_the_same(self):
        self.exports(self.HAVE, app=('getpid',))
        self.gen(self.LINES.replace('deny sized', ''), groups='app', status=1, text='sized is exported, but no .gates file says')
        self.gen(self.LINES + 'sized pure\ndeny sized\n', groups='app', status=1, text='sized has a line already')
        self.gen(self.LINES.replace('str val', 'val val'), groups='app', status=1, text='open: parameter 0 is a pointer')

    def test_the_image_does_not_have_the_name(self):
        """keep is skipped like every line of such a name; a function that enters its stub could not be linked."""
        self.exports({n: t for n, t in self.HAVE.items() if n != 'stop'})
        self.gen(self.LINES, groups='')
        self.assertEqual(self.held()[:2], ({}, set()))
        self.exports({n: t for n, t in self.HAVE.items() if n != 'open'})
        self.gen(self.LINES, groups='', status=1, text=r'part/a\.gates:2: \+open: this image does not export open')

    def test_wrong_names_behind_a_plus(self):
        self.exports(self.HAVE)
        for name in ('memcpy', 'sized', 'vprintf', 'nobody'):
            self.gen(self.LINES.replace('+read', '+read +' + name), status=1,
                     text=rf'part/a\.gates:8: \+{name}: no \.gates file has a gate line for {name}')
        self.gen(self.LINES.replace('+open', '+open +read'))                          # a circle is no harm

    def test_a_word_that_is_no_group(self):
        self.exports(self.HAVE)
        self.gen(self.LINES, groups='kernels', status=1, text="'kernels' is no group: ALL kernel app extra")


class Manual(Case):
    def test_the_example_of_the_manual(self):
        with open(os.path.join(ROOT, 'doc/BUILD.md'), encoding='utf-8') as f:
            example = re.search(r'```text\n(# \S+\.gates\n.*?)```', f.read(), re.S)[1]
        self.exports({'sensor_calibrate': 'func()', 'sensor_reset': 'func()', 'sensor_scale': 'func(int32)int32',
                      'sensor_read': 'func(*kw_device,*byte,uint32)int32'})
        self.gen(example, text='1 gates, 1 functions without a gate, 2 names denied')
        self.assertEqual(self.numbers()['sensor_read'][2][0] >> 5, kwgate.KINDS['dev'])


class Input(Case):
    def test_files_of_two_builds(self):
        self.exports({'read': SMALL['read']})
        good = {n: self.text('t' + n) for n in ('.keys', '.abi', '.json')}
        key = f'{key_of("read", "v=0;func;" + SMALL["read"] + ";K=1,"):08x}'
        for name, a, b, text in (
                ('.abi', key, '00000001', 'read has another key in'), ('.abi', good['.abi'], '', 'no line for read'),
                ('.abi', ' v=0', ' x', 'malformed line'), ('.abi', '#', '#', ''), ('.json', key, '00000001', 'read has another key in'),
                ('.json', '"read"', '"other"', 'read has another key in'), ('.json', '{', '[', 'not an exports.json of this tool'),
                ('.json', '"exports": [', '"exports": [], "x": [', 'read has another key in'),
                ('.keys', 'kwkeys 1', 'kwkeys 2', 'not a key file'), ('.keys', key, 'zz', 'malformed line')):
            if text:
                with self.subTest(name, text=text):
                    self.assertIn(a, good[name])
                    self.write('t' + name, good[name].replace(a, b))
                    self.gen('deny read\n', status=1, text=text)
                    self.write('t' + name, good[name])
        self.gen('deny read\n')

    def test_files_that_cannot_be_read(self):
        self.exports({'read': SMALL['read']})
        self.gen('no.gates', status=1, text='no.gates: No such file')
        self.write('bad.gates', b'deny \xff\n')
        self.gen('bad.gates', status=1, text='not a text file')
        self.write('crlf.gates', b'deny read\r\n')
        self.gen('crlf.gates')

    def test_classes(self):
        self.exports({'drop': SMALL['drop']})
        for text in ('', '[]', '{"serial": 3}', '{"serial": {"id": 3}', '{"serial": {}}'):
            self.write('classes.json', text)
            self.gen('drop gate:kw f dev:serial\n', status=1, classes=self.path('classes.json'), text='classes.json: not a list of driver classes')
        self.write('classes.json', '{"none": {"id": 0}, "last": {"id": 31}}')
        self.gen('drop gate:kw f dev:last\n', classes=self.path('classes.json'))
        self.assertEqual(self.numbers()['drop'][2][0], 0xFF)
        self.gen('drop gate:kw f dev:last\n', status=1, classes=self.path('none.json'), text='none.json: No such file')

    def test_architecture(self):
        for cpu, arch, other in (('cortex-m7f', 'arm', 'riscv'), ('rv32imc', 'riscv', 'arm'), ('host', 'host', 'arm')):
            self.exports({'getpid': SMALL['getpid']}, cpu=cpu)
            self.gen('getpid gate f\n', arch=arch)
            self.gen('getpid gate f\n', arch=other, status=1, text=f'made for CPU kind {cpu}, not for --arch {other}')
            self.gen('getpid gate f\n', arch='host')

    def test_an_error_leaves_no_older_output(self):
        self.exports({'getpid': SMALL['getpid']})
        self.gen('getpid gate f\n')
        self.assertEqual(len(os.listdir(self.path('gen'))), 2)
        self.gen('# nothing\n', status=1)                                   # gen() looks for the files

    def test_keys_without_declarations(self):
        """A compiler that is not GCC describes none: the form of a line is checked all the same."""
        self.exports({'read': SMALL['read']}, cpu='host', tagalg=0)
        self.gen('read gate f val val\n', arch='host', text='note: .* the SPECs are not compared')
        self.gen('read gate f val in:9\n', arch='host', status=1, text='in:9')

    def test_damaged_input_never_ends_in_a_traceback(self):
        self.exports({'read': SMALL['read'], 'open': SMALL['open']})
        good = {n: self.text('t' + n) for n in ('.keys', '.abi', '.json')}
        self.write('part/a.gates', 'read gate f val wbuf:2 val\ndeny open\n')
        args = ['gen', '--arch', 'arm', '--groups', 'ALL', '--classes', CLASSES, '--keys', self.path('t.keys'), '--abi', self.path('t.abi'), '--json', self.path('t.json'), '-o',
                self.path('gen'), self.path('part/a.gates')]
        self.assertEqual(self.run_in_process(kwgate, *args), 0)
        for name, text in good.items():
            for at in range(0, len(text), max(1, len(text) // 60)):
                for broken in (text[:at], text[:at] + ')' + text[at + 1:], text[:at] + '\n' + text[at:]):
                    self.write('t' + name, broken)
                    self.assertIn(self.run_in_process(kwgate, *args), (0, 1))
            self.write('t' + name, text)

    def test_help_says_how_to_write_a_line(self):
        r = self.run_tool('kwgate.py', '--help')
        self.expect(r, 0)
        for word in ('deny NAME...', 'keep NAME...', *kwgate.STYLES, 'pure', 'ufn', *kwgate.KINDS):
            self.assertRegex(r.stdout, rf'(?m)^  (NAME )?{re.escape(word)}(?!\w)')


class Output(Case):
    """The generated files with the compilers of this computer."""

    def posix(self, cpu):
        """The exports of the POSIX layer and of the C library, by the export step itself, and the gates for them."""
        names = re.findall(r'(?m)^(?!keep)(\w+)', POSIX_GATES)
        lines = ['KW_EXPORT_HEADER(posix, "posix.h");']
        for n in names:
            target = 'kw_posix_' + n.strip('_')
            lines.append(f'KW_EXPORT_ATTR(posix, {n}, {target}, "nodecl");' if n.startswith('v') else f'KW_EXPORT_AS(posix, {n}, {target});')
        self.write('inc/posix.h', POSIX_H)
        self.write('inc/kw/user.h', USER_H)
        sources = [self.write('part/posix.c', '#include "kw/kw_export.h"\n#include "posix.h"\n' + '\n'.join(lines) + '\n'),
                   os.path.join(ROOT, 'lib/libc/string.c'), os.path.join(ROOT, 'lib/libgcc/kw_libgcc.c')]
        self.flags = [*FLAGS[cpu], '-std=c11', '-Os', '-ffreestanding', '-ffunction-sections', '-fdata-sections', *WARNINGS,
                      '-I' + self.path('inc'), f'-I{ROOT}/include', f'-I{ROOT}/lib/libc/include']
        self.expect(self.run_tool('kwmod.py', 'exports', '--cpu', cpu, '--json', self.path('t.json'), '--keys', self.path('t.keys'),
                                  '--abi-text', self.path('t.abi'), '--cc', GCC, '--cflags-file',
                                  self.write('cflags.txt', '\n'.join(self.flags) + '\n'), '--sources',
                                  self.write('sources.txt', '\n'.join(sources) + '\n')), 0)
        self.write('part/posix.gates', POSIX_GATES)
        self.gen('part/posix.gates', *tree_gates('lib'))

    @arm
    def test_arm(self):
        """Compiled without a warning, linked with functions of the real types' names, for every CPU kind."""
        for cpu in FLAGS:
            with self.subTest(cpu):
                self.posix(cpu)
                gates = self.numbers()
                self.assertEqual(len(gates), 16)
                called = {t for _, t, _ in gates.values()} | set(re.findall(r'\bkw_(?:user|posix)_\w+', self.text('gen/kw_gates.c')))
                self.write('fw.S', '.syntax unified\n.thumb\n.text\n.global _start\n_start: .word kw_gates, kw_gate_keys, kw_ngates, '
                                   'kw_ngate_keys, kw_gate_style\n' +
                           ''.join(f'.global {t}\n.type {t}, %function\n.thumb_func\n{t}: bx lr\nnop\n' for t in sorted(called)))
                objects = []
                for name in ('gen/kw_gates.c', 'gen/kw_gate_stubs.S', 'fw.S'):
                    objects.append(self.path(name + '.o'))
                    self.cc(*self.flags, '-c', self.path(name), '-o', objects[-1])
                self.cc(*self.flags, '-c', os.path.join(ROOT, 'lib/libc/string.c'), '-o', self.path('string.o'))
                self.cc(*FLAGS[cpu], '-nostdlib', '-Wl,--gc-sections', '-Wl,-Ttext=0x10000', *objects, self.path('string.o'), '-lgcc', '-o',
                        self.path('fw.elf'))
                self.check_elf(kwelf.Elf(self.path('fw.elf')), gates)

    def check_elf(self, elf, gates):
        at = {y.name: y for y in elf.symbols if y.name}

        def data(address, size):
            s = next(s for s in elf.sections if s.addr and s.addr <= address and address + size <= s.addr + s.size)
            return elf.data[s.offset + address - s.addr:][:size]

        first = at['kw_gate_stubs'].value & ~1
        table = [struct.unpack('<I4B', data(at['kw_gates'].value + 8 * n, 8)) for n in range(len(gates))]
        for name, (n, target, spec) in gates.items():
            stub = at['kw_gate_' + name].value
            self.assertEqual(stub, first + 4 * n + 1, name)                 # the handler takes n from the address
            self.assertEqual(data(stub - 1, 4), struct.pack('<HH', 0xDF00 | n, 0x4770))
            self.assertEqual(table[n], (at[target].value | 1, *spec))
        count = struct.unpack('<H', data(at['kw_ngate_keys'].value, 2))[0]
        pairs = [struct.unpack('<II', data(at['kw_gate_keys'].value + 8 * n, 8)) for n in range(count)]
        self.assertEqual(pairs, sorted(pairs))
        found = dict(pairs)
        keys = {line.split()[2]: int(line.split()[0], 16) for line in self.text('t.keys').splitlines()[1:]}
        self.assertEqual(set(found), set(keys.values()))
        for name, symbol in (('read', 'kw_gate_read'), ('memcpy', 'memcpy'), ('printf', 'kw_user_printf'), ('snprintf', 'kw_posix_snprintf')):
            self.assertEqual(found[keys[name]], at[symbol].value | 1)
        self.assertEqual(data(at['kw_ngates'].value, 1) + data(at['kw_gate_style'].value, 3), bytes((16, 16, 16, 16)))
        # The planned cost of the tables and stubs: 560 bytes with the helpers of a Cortex-M0, 480 without; it counts four
        # functions of the C library that come with the POSIX layer
        later = {'memchr', 'strcpy', 'strncpy', 'strchr'} - keys.keys()
        size = 12 * len(gates) + 8 * count
        self.assertEqual(size + 8 * len(later), 560 if '__aeabi_lmul' in keys else 480)
        self.assertEqual(sum(at[n].size for n in ('kw_gates', 'kw_gate_keys')) + 4 * len(gates), size)

    @host
    def test_host(self):
        """A test on the host calls a gate like a program does: the number and all arguments arrive."""
        self.exports({**{n: SMALL[n] for n in ('read', 'opendir', 'getpid', 'memcpy')}, 'strlen': 'func(*uint8)uint32',
                      'nanosleep': SMALL['both'], 'join': 'func(uint32,**byte)int32', 'fetch': SMALL['fetch']}, cpu='host')
        self.gen('read gate my_read val wbuf:2 val\nopendir gate:null my_opendir str\ngetpid ufn my_getpid\nmemcpy pure\nstrlen pure\n'
                 'nanosleep gate kw_user_nanosleep in:4 ptr\njoin gate:num kw_user_pthread_join val ptr\n'
                 'fetch gate:kw my_fetch dev:any wbuf:2 val\n', arch='host')
        self.write('inc/kw/user.h', USER_H)
        main = self.write('main.c', '''#include "kw/user.h"
extern const int seen;
intptr_t kw_gate_read(uintptr_t a0, uintptr_t a1, uintptr_t a2, uintptr_t a3);
int my_read(int fd, void *buf, size_t n); void *my_opendir(const char *s); int my_getpid(void);
struct kw_device; int my_fetch(const struct kw_device *dev, void *buf, uint32_t n);
int my_read(int fd, void *buf, size_t n) { return buf == (void *)&seen ? fd + (int)n : -1; }
void *my_opendir(const char *s) { return (void *)(uintptr_t)s; }
int my_getpid(void) { return 7; }
int my_fetch(const struct kw_device *dev, void *buf, uint32_t n) { return dev == 0 && buf != 0 ? (int)n : -1; }
int kw_user_nanosleep(const struct kw_timespec *req, struct kw_timespec *rem) { return req == 0 && rem == 0; }
int kw_user_pthread_join(uint32_t th, void **ret) { return (int)th + (ret == 0); }
const int seen = 1;
intptr_t kw_user_dispatch(uint32_t n, const volatile uintptr_t *uf) { return n < kw_ngates ? kw_gates[n].fn(uf[0], uf[1], uf[2], uf[3]) : -2; }
int main(void)
{
    uint32_t i, hits = 0;
    if (kw_gate_read(40, (uintptr_t)&seen, 2, 0) != 42 || kw_ngates != 5 || kw_gate_style[0] != 2 || kw_gate_style[1] != 3 || kw_gate_style[2] != 4)
        return 1;
    for (i = 0; i < kw_ngate_keys; i++) {
        if (i && kw_gate_keys[i - 1].key >= kw_gate_keys[i].key)
            return 2;
        hits += kw_gate_keys[i].addr == (uintptr_t)kw_gate_read;
        hits += 10u * (kw_gate_keys[i].addr == (uintptr_t)my_getpid);
    }
    return hits == 11u && kw_ngate_keys == 8 ? 0 : 3;
}
''')
        self.cc('-std=c11', '-O2', *WARNINGS, '-I' + self.path('inc'), main, self.path('gen/kw_gates.c'), self.path('gen/kw_gate_stubs.c'),
                '-o', self.path('run'), compiler=HOST_CC)
        self.assertEqual(subprocess.run([self.path('run')], timeout=60).returncode, 0)

    @arm
    def test_an_image_without_any_gate(self):
        self.exports({'getpid': SMALL['getpid']})
        self.write('inc/kw/user.h', USER_H)
        self.gen('deny getpid\n')
        for name in ('kw_gates.c', 'kw_gate_stubs.S'):
            self.cc(*FLAGS['cortex-m0'], '-std=c11', *WARNINGS, '-I' + self.path('inc'), '-c', self.path('gen/' + name), '-o', self.path('o'))
        self.assertIn('kw_ngates = 0;', self.text('gen/kw_gates.c'))
        self.assertIn('kw_ngate_keys = 0;', self.text('gen/kw_gates.c'))

    def test_riscv(self):
        """Read only: no assembler for it is assumed here."""
        self.exports({n: SMALL[n] for n in ('getpid', 'read')}, cpu='rv32imc')
        self.gen('read gate f val wbuf:2 val\ngetpid gate g\n', arch='riscv')
        text = self.text('gen/kw_gate_stubs.S')
        self.assertRegex(text, r'\.option norvc\n[^$]*kw_gate_getpid:\n +li +t0, 0\n +ecall\n +ret\n[^$]*kw_gate_read:\n +li +t0, 1\n +ecall\n +ret\n')


def tree_gates(*tops):
    return sorted(p for top in tops or ('arch', 'boards', 'drivers', 'kernel', 'lib', 'samples', 'soc', 'subsys')
                  for p in glob.glob(os.path.join(ROOT, top, '**', '*.gates'), recursive=True))


class Tree(Case):
    """The *.gates files of this tree."""

    def lines(self):
        bad = []
        lines, _ = kwgate.read_gates(tree_gates(), lambda where, text: bad.append(f'{where}: {text}'), kwgate.read_classes(CLASSES))
        self.assertEqual(bad, [])
        return {name: [line.where.rsplit(':', 1) for line in have] for name, have in lines.items()}

    def test_every_export_line_has_its_gates_line(self):
        """Also those that no board of the tree builds. A build finds them only when an image has KW_CFG_USERSPACE=1."""
        lines, exports, problems = self.lines(), {}, []
        for top in ('arch', 'boards', 'drivers', 'kernel', 'lib', 'samples', 'soc', 'subsys'):
            for path in glob.glob(os.path.join(ROOT, top, '**', '*.c'), recursive=True):
                with open(path, encoding='utf-8') as f:
                    for name in exported(f.read()):
                        exports.setdefault(name, set()).add(os.path.dirname(path))
        self.assertGreater(len(exports), 100)
        gates = [os.path.relpath(p, ROOT) for p in tree_gates()]
        for name, folders in sorted(exports.items()):
            for folder in sorted(folders):
                if not any(os.path.dirname(path) == folder for path, _ in lines.get(name, ())):
                    problems.append(kwgate.advice(name, os.path.relpath(folder, ROOT) + '/x.c:1', gates))
        problems += [f'{path}:{n}: no source beside this file exports {name}' for name, have in lines.items() for path, n in have
                     if os.path.dirname(path) not in exports.get(name, ())]
        problems += [f'{name} has {len(have)} lines: {have}' for name, have in lines.items() if len(have) > 1]
        self.assertEqual(problems, [], '\n' + '\n'.join(problems))

    @arm
    def test_pure_functions_of_the_c_library_use_no_variable(self):
        """A program cannot read or write the memory of the firmware, and nothing may lead a pure function there."""
        pure = {name for name, have in kwgate.read_gates(tree_gates('lib/libc'), print, kwgate.read_classes(CLASSES))[0].items() if have[0].what == 'pure'}
        for cpu in ('cortex-m0', 'cortex-m3'):
            defined, wanted = set(), set()
            for name in ('string', 'stdlib'):
                self.cc(*FLAGS[cpu], '-std=c11', '-Os', '-ffreestanding', '-fno-tree-loop-distribute-patterns', f'-I{ROOT}/include',
                        f'-I{ROOT}/lib/libc/include', '-c', os.path.join(ROOT, f'lib/libc/{name}.c'), '-o', self.path(f'{name}.o'))
                elf = kwelf.Elf(self.path(f'{name}.o'))
                defined |= {y.name for y in elf.symbols if y.shndx != kwelf.SHN_UNDEF}
                wanted |= {y.name for y in elf.symbols if y.name and y.shndx == kwelf.SHN_UNDEF}
                self.assertEqual([s.name for s in elf.sections if re.match(r'\.(data|bss)', s.name) and s.size], [])
            self.assertLessEqual(pure, defined)
            self.assertEqual(wanted - pure, set())


class Images(BuildSystem):
    """The export step of real images with every component that exports, and the files of the tree for them."""
    boards = ('emu_m0', 'ref_m3')
    PARTS = 'kernel work fw arch arch_kernel arch_common soc board libc libgcc fs littlefs module shell fmt'

    def test_images(self):
        text = f'\nkw_add_image(every COMPONENTS {self.PARTS} SOURCES main.c EXPORTS ALL libgcc64 libgcc64s ' \
            'CONFIG KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1 KW_CFG_FS=1 KW_CFG_SHELL=1)\n'
        for board in self.boards:
            with self.subTest(board), self.edit('samples/smp_demo/CMakeLists.txt', text):
                self.expect(self.configure(board), 0)
                self.expect(self.build(self.at(board), 'every.sdk'), 0)
                image, gates = self.at(board, 'images/every'), [p.replace(ROOT, self.src, 1) for p in tree_gates()]

                def gen(*files):
                    return base.run([sys.executable, '-B', os.path.join(self.src, 'scripts/kwgate.py'), 'gen', '--groups', 'ALL,libgcc64,libgcc64s',
                                     '--classes', os.path.join(self.src, 'dts/bindings/classes.json'), '--keys', image + '/sdk/exports.keys',
                                     '--abi', image + '/sdk/exports.abi', '--arch', 'arm', '--json', image + '/exports.json', '-o', image + '/gates', *files])
                self.expect(gen(*gates), 0, r'gates: [1-9]\d* gates, \d+ functions without a gate, \d+ names denied')
                names = {line.split()[2] for line in self.read(board, 'images/every/sdk/exports.keys').splitlines()[1:]}
                self.assertLessEqual({'kw_sem_give', 'kw_atomic_rmw', 'kw_dev_get', 'kw_drv_wait', 'kw_fs_open', 'kw_shell_register', 'memcpy',
                                      'kw_mod_unload', 'exit', '__aeabi_uldivmod', '__aeabi_ldivmod'}, names)
                self.assertEqual(self.read(board, 'images/every/gates/kw_gates.c').count('__aeabi_uidivmod: pure'), board == 'emu_m0')
                self.expect(gen(*(g for g in gates if not g.endswith('kernel.gates'))), 1,
                            r"kernel/kw_sync\.c:\d+: kw_sem_give is exported, .* into a new file kernel/kernel\.gates")


class Isolated(BuildSystem):
    """Images with KW_CFG_USERSPACE=1: which *.gates files the build finds, what is linked, what is built again. The kernel side
    does not exist yet, so the copy of the tree gets a kw/user.h of this test and main() refers to the tables."""
    boards = ('ref_m3',)
    FOLDER = 'samples/xgates'
    IMAGE = 'kw_add_image({} COMPONENTS xapi work kernel arch arch_kernel arch_common soc board boot crc libc libgcc SOURCES main.c ' \
            'CONFIG KW_CFG_USERSPACE=1 KW_CFG_MODULES=0 KW_CFG_SHELL=0 EXPORTS {})\n'
    FILES = {
        'CMakeLists.txt': 'kw_component(xapi SOURCES api/api.c INCLUDES api)\n' +
            IMAGE.format('xall', 'ALL GATES main.gates') +
            IMAGE.format('xone', 'ALL EXPORTS_FOR xwr GATES main.gates') +
            IMAGE.format('xsay', 'app EXPORTS_FOR xputs GATES main.gates') +
            IMAGE.format('xker', 'kernel GATES main.gates') +
            'kw_add_module(xwr FIRMWARE xone SOURCES xwr.c KIND app STACK 256)\n'
            'kw_add_module(xputs FIRMWARE xsay SOURCES xputs.c KIND app STACK 256)\n',
        'api/api.h': """#ifndef API_H
#define API_H
#include <stdint.h>
struct kw_device;       /* not kw/device.h: a program that includes it needs kw_dev_abi, which these images do not have */
int wr(int fd, const void *p, uint32_t n);
int rd(int fd, void *p, uint32_t n);
int pin(const struct kw_device *dev);
int say(const char *text);
int twice(int a);
void stop(int code);
int mine(void);
#endif
""",
        'api/api.c': """#include "api.h"
#include "kw/kw_export.h"
#include "kw/user.h"
KW_EXPORT_HEADER(app, "api.h");
int x_wr(int fd, const void *p, uint32_t n);
int x_rd(int fd, void *p, uint32_t n);
int x_pin(const struct kw_device *dev);
int kw_user_dev_get(const struct kw_device *dev, const void *self);
void kw_user_dev_put(const struct kw_device *dev, const void *self);
int x_say(const char *text);
void x_stop(int code);
intptr_t kw_gate_wr(uintptr_t a0, uintptr_t a1, uintptr_t a2, uintptr_t a3);
int x_wr(int fd, const void *p, uint32_t n) { return p ? fd + (int)n : -1; }
int x_rd(int fd, void *p, uint32_t n) { return p ? fd - (int)n : -1; }
int x_pin(const struct kw_device *dev) { return dev != 0; }
int kw_user_dev_get(const struct kw_device *dev, const void *self) { return dev == self; }
void kw_user_dev_put(const struct kw_device *dev, const void *self) { (void)dev; (void)self; }
int x_say(const char *text) { return (int)kw_gate_wr(1, (uintptr_t)text, 1, 0); }
void x_stop(int code) { for (;;) __asm__ volatile("" : : "r"(code)); }
int wr(int fd, const void *p, uint32_t n) { return x_wr(fd, p, n); }
KW_EXPORT(app, wr);
int rd(int fd, void *p, uint32_t n) { return x_rd(fd, p, n); }
KW_EXPORT(app, rd);
int pin(const struct kw_device *dev) { return x_pin(dev); }
KW_EXPORT(app, pin);
int say(const char *text) { return x_wr(1, text, 1); }
KW_EXPORT(app, say);
int twice(int a) { return 2 * a; }
KW_EXPORT(app, twice);
void stop(int code) { x_stop(code); }
KW_EXPORT(app, stop);
""",
        'api/api.gates': """keep stop
wr     gate     x_wr    val rbuf:2 val
rd     gate     x_rd    val wbuf:2 val
pin    gate:kw  x_pin   dev:any
say    ufn      x_say   +wr
stop   gate     x_stop  val
twice  pure
""",
        'main.gates': 'deny mine\n',
        'main.c': """#include "kw/kw.h"
#include "kw/kw_export.h"
#include "kw/user.h"
#include "api.h"
int main(void);
intptr_t kw_gate_stop(uintptr_t a0, uintptr_t a1, uintptr_t a2, uintptr_t a3);
int mine(void) { return 3; }
KW_EXPORT(app, mine);
int main(void)
{
    uint32_t i, sum = (uint32_t)(uintptr_t)kw_gate_stubs + kw_gate_style[2] + kw_export_count;

    kw_kernel_init();
    for (i = 0; i < kw_ngate_keys; i++)
        sum += (uint32_t)kw_gate_keys[i].addr + kw_gate_keys[i].key;
    for (i = 0; i < kw_ngates; i++)
        sum += (uint32_t)kw_gates[i].fn(i, 0, 0, 0) + kw_gates[i].spec[0];
    for (i = 0; i < kw_export_count; i++)
        sum += (uint32_t)(uintptr_t)kw_export_table[i].addr;
    if (kw_gate_stop(sum, 0, 0, 0) == 0)
        kw_kernel_start();
    return 0;
}
""",
        'xwr.c': '#include "api.h"\nint main(void) { return wr(1, "x", 1); }\n',
        'xputs.c': '#include "api.h"\nint main(void) { return say("x"); }\n',
    }

    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        for name, text in {**{f'{cls.FOLDER}/{n}': t for n, t in cls.FILES.items()}, 'include/kw/user.h': USER_H}.items():
            os.makedirs(os.path.dirname(os.path.join(cls.src, name)), exist_ok=True)
            cls.write_file(name, text)
        config = cls.read('src', 'include/kw/kw_config.h')
        cls.write_file('include/kw/kw_config.h', re.sub(r'#if KW_CFG_USERSPACE\n#error .*\n#endif\n', '', config))

    @classmethod
    def write_file(cls, name, text):
        with open(os.path.join(cls.src, name), 'w', encoding='utf-8') as f:
            f.write(text)

    def image(self, name, at='gen'):
        """({gate: number}, names of the keys, symbols of the linked image)"""
        text = self.read('ref_m3', f'images/{name}/{at}/kw_gates.c')
        file = f'images/{name}/{name}{".bare" * (at == "bare")}.elf'
        return {m[2]: int(m[1]) for m in re.finditer(r'/\* +(\d+) (\w+) \*/ \{ \(kw_gate_fn\)', text)}, \
            set(re.findall(r'\}, /\* (\w+): ', text)), {y.name for y in kwelf.Elf(self.at('ref_m3', file)).symbols}

    def again(self, name, *patterns, gates=0, status=0, modules=0):
        """Builds the image xone and what it needs; `gates`: how often its gate step runs."""
        with self.subTest(name):
            r = self.build(self.at('ref_m3'), 'xone')
            self.expect(r, status, *patterns)
            self.assertNotRegex(r.text, '(?i)circular')
            self.assertEqual(os.path.exists(self.at('ref_m3/images/xone/gen/kw_gates.c')), not status)
            if not status:
                self.assertEqual((r.count('Gates of xone'), r.count('Module xwr')), (gates, modules))

    def change(self, name, a, b):
        text = self.read('src', self.FOLDER, name)
        self.assertIn(a, text)
        self.put(os.path.join(self.src, self.FOLDER, name), text.replace(a, b))

    def test_images(self):
        self.expect(self.configure('ref_m3'), 0)
        self.expect(self.build(self.at('ref_m3'), 'xall', 'xone', 'xsay', 'xker'), 0)
        gates, keys, symbols = self.image('xall')
        self.assertEqual([n for n in sorted(gates, key=gates.get) if not n.startswith('kw_')], ['rd', 'stop', 'wr', 'pin'])
        self.assertEqual(sorted(gates.values()), list(range(len(gates))))
        self.assertIn('kw_dev_find_class', gates)               # from drivers/core/core.gates, beside a source of the driver core
        self.assertLessEqual({'wr', 'rd', 'pin', 'say', 'stop', 'twice', 'memcpy'}, keys)
        self.assertEqual({'mine', 'kw_sem_give'} & keys, set())
        self.assertLessEqual({'x_wr', 'x_rd', 'x_pin', 'x_say', 'x_stop'}, symbols)

        # One program that calls wr(): one key, its gate and that of the start code; nothing else is linked
        gates, keys, symbols = self.image('xone')
        self.assertEqual((gates, keys), ({'stop': 0, 'wr': 1}, {'wr'}))
        self.assertEqual({'x_wr', 'x_rd', 'x_pin', 'x_say', 'x_stop', 'rd', 'pin'} & symbols, {'x_wr', 'x_stop'})
        # One that calls say(): the gate wr exists, although wr is no key
        gates, keys, symbols = self.image('xsay')
        self.assertEqual((gates, keys), ({'stop': 0, 'wr': 1}, {'say'}))
        self.assertEqual({'x_wr', 'x_rd', 'x_pin', 'x_say'} & symbols, {'x_wr', 'x_say'})
        # The group is not chosen: none of it
        self.assertEqual(self.image('xker')[:2], ({'stop': 0}, set()))
        self.assertEqual({'x_wr', 'x_rd', 'x_pin', 'x_say'} & self.image('xker')[2], set())

        self.again('nothing changed')
        self.change('api/api.gates', 'twice  pure', 'twice  pure    # changed')
        self.again('a file of a component', gates=1)
        self.change('main.gates', 'deny mine', 'deny  mine')
        self.again('a file of GATES', gates=1)
        self.change('xwr.c', 'return ', 'return rd(1, 0, 0) + ')
        self.again('a module that imports more', gates=1, modules=1)
        self.assertEqual(self.image('xone')[:2], ({'rd': 0, 'stop': 1, 'wr': 2}, {'rd', 'wr'}))
        self.change('api/api.gates', 'pin ', '# pin ')
        self.again('an export without a line', r"api/api\.c:\d+: pin is exported, .* write 'deny pin' into \S*api/api\.gates", status=1)
        self.again('still none', 'pin is exported', status=1)
        self.change('api/api.gates', '# pin ', 'pin ')
        self.again('repaired', gates=1)
        more = os.path.join(self.src, self.FOLDER, 'api/more.gates')
        self.put(more, 'deny twice\n')
        self.again('a new file beside the sources', r'api/more\.gates:1: twice has a line already|api/api\.gates:7: twice has a line already', status=1)
        os.unlink(more)
        self.again('without it', gates=1)
        self.change('main.gates', 'deny  mine', '# none')
        self.again('an export of the image without a line', r'main\.c:\d+: mine is exported', status=1)
        self.change('CMakeLists.txt', ' GATES main.gates', '')
        self.again('and without GATES', r'new file samples/xgates/xgates\.gates .* also named there, behind GATES', status=1)
        self.change('CMakeLists.txt', ' EXPORTS_FOR xwr', ' EXPORTS_FOR xwr GATES main.gates')
        self.change('main.gates', '# none', 'deny mine')
        self.again('with both', gates=1)

        # The report links the image without what only modules need: the gates of the start code are left
        self.expect(self.build(self.at('ref_m3'), 'xone', 'xone.bare.elf'), 0)
        self.assertEqual(self.image('xone', 'bare')[:2], ({'stop': 0}, set()))
        self.assertEqual({'x_wr', 'x_rd', 'x_stop'} & self.image('xone', 'bare')[2], {'x_stop'})

    def test_arguments(self):
        file = f'{self.FOLDER}/CMakeLists.txt'
        for text, want in ((self.IMAGE.format('b', 'ALL GATES'), r'b: expected GATES <file>\.\.\. of an image with EXPORTS'),
                           (self.IMAGE.format('b', 'ALL GATES no.gates'), r'b: GATES: no file \S*xgates/no\.gates'),
                           (self.IMAGE.format('b', 'X').replace(' EXPORTS X', ' GATES main.gates'), 'expected GATES <file>')):
            with self.subTest(want), self.edit(file, text):
                self.refuse(want, 'ref_m3')

    def test_the_option_is_off(self):
        """No step, no file: the build does not look at one *.gates file."""
        with self.edit(f'{self.FOLDER}/CMakeLists.txt', swap=(('KW_CFG_USERSPACE=1', 'KW_CFG_USERSPACE=0'),)):
            self.expect(self.cmake(self.at('off'), '-DKW_BOARD=ref_m3'), 0)
        for folder, _, names in os.walk(self.at('off')):
            for name in names:
                if name.endswith(('.make', '.marks', '.ninja', 'Makefile', 'VerifyGlobs.cmake')):
                    with open(os.path.join(folder, name), encoding='utf-8', errors='replace') as f:
                        self.assertNotRegex(f.read(), r'kwgate|kw_gates|\.gates', name)


for _generator in base.GENERATORS if shutil.which('cmake') and shutil.which(GCC) else ():
    for _part in (Images, Isolated):
        _name = _part.__name__ + ('Ninja' if _generator == base.NINJA else 'Make')
        globals()[_name] = type(_name, (_part, unittest.TestCase), {'generator': _generator, '__module__': __name__})

if __name__ == '__main__':
    unittest.main()
