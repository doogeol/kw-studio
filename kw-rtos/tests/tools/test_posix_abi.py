#!/usr/bin/env python3
"""The numbers and layouts of kw/posix_abi.h are those of newlib: one list of values, sizes and member places is compiled
twice, with the headers of newlib and with those of the SDK, and the two tables must hold the same bytes."""
import os
import re
import struct
import unittest

from posixbuild import GCC, HEADERS, ROOT, compile_files, includes, options_on, text_of
from test_build_system import run
from tooltest import ToolTest

ABI = 'include/kw/posix_abi.h'
SOURCE = 'lib/posix/kw_posix_abi.c'
# Names of kw/posix_abi.h that newlib does not have: no dirent.h for bare metal, and two that are this layer's own.
OWN = {'KW_DTYPE_DIR', 'KW_DTYPE_REG', 'KW_O_USER_MASK', 'KW_EXIT_ABORT'}
# Not in the keys of the exports: programs do not compile them in, and open() may accept more bits one day.
NO_KEY = {'KW_O_USER_MASK', 'KW_EXIT_ABORT'}

HEAD = '''#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
/* Size, sign and rank of an integer type. */
#define TYPE(t) (sizeof(t) * 1000 + ((t)-1 < (t)1) * 100 + _Generic((t)0, int: 1, unsigned: 2, long: 3, unsigned long: 4, \\
                 long long: 5, unsigned long long: 6, default: 7))
'''
# newlib leaves these parts out on bare metal unless they are asked for.
NEWLIB = ['-std=gnu11', '-D_GNU_SOURCE', '-D_POSIX_THREADS', '-D_POSIX_TIMERS=1', '-D_POSIX_MONOTONIC_CLOCK=1']


def standard_name(name):
    special = {'KW_PX_STATIC_INIT': 'PTHREAD_MUTEX_INITIALIZER'}
    return special.get(name) or re.sub(r'^KW_(PX_)?', '', name)


def numbers(text):
    """Every number that kw/posix_abi.h defines."""
    return re.findall(r'(?m)^#define (KW_\w+)\s+[-\w]', text)


def table(abi_text):
    """The C expressions to compare."""
    out = [standard_name(n) for n in numbers(abi_text) if n not in OWN]
    out += ['PTHREAD_COND_INITIALIZER', 'EWOULDBLOCK', 'STDIN_FILENO', 'STDOUT_FILENO', 'STDERR_FILENO', 'EOF',
            'EXIT_SUCCESS', 'EXIT_FAILURE', 'S_ISREG(0100644)', 'S_ISDIR(0100644)', 'S_ISCHR(0020000)', 'S_ISDIR(0060000)']
    out += [f'TYPE({t})' for t in ('ssize_t', 'size_t', 'off_t', 'time_t', 'clockid_t', 'useconds_t', 'mode_t', 'pid_t')]
    out += [f'sizeof({t})' for t in ('pthread_t', 'pthread_mutex_t', 'pthread_cond_t', 'pthread_attr_t', 'struct timespec', 'struct stat')]
    out += [f'_Alignof({t})' for t in ('pthread_attr_t', 'struct timespec', 'struct stat')]
    for kind, members in (('struct timespec', 'tv_sec tv_nsec'),
                          ('struct stat', 'st_dev st_ino st_mode st_nlink st_uid st_gid st_rdev st_size st_atim st_mtim st_ctim '
                                          'st_blksize st_blocks'),
                          ('pthread_attr_t', 'is_initialized stackaddr stacksize contentionscope inheritsched schedpolicy detachstate')):
        for m in members.split():
            out += [f'offsetof({kind}, {m})', f'sizeof((({kind} *)0)->{m})']
    return out


@unittest.skipUnless(GCC, 'no arm-none-eabi-gcc')
class Abi(ToolTest):
    def values(self, names, flags, name):
        """The table as the compiler lays it out. Text in place of the table: it did not compile."""
        source = self.write(f'{name}.c', HEAD + 'extern const unsigned long long values[];\nconst unsigned long long values[] = {\n' +
                            ''.join(f'    (unsigned long long)(long long)({n}),\n' for n in names) + '};\n')
        status, text = compile_files(GCC, ['-mcpu=cortex-m0', '-mthumb', '-Os', *flags], [source], self.dir.name)
        if status:
            return text
        r = run(['arm-none-eabi-objcopy', '-O', 'binary', '-j', '.rodata', self.path(f'{name}.o'), self.path(f'{name}.bin')])
        self.assertEqual(r.status, 0, r.text)
        with open(self.path(f'{name}.bin'), 'rb') as f:
            return f.read()

    def ours(self, names, abi_text=None):
        folders = []
        if abi_text:
            self.write('changed/kw/posix_abi.h', abi_text)
            folders = [self.path('changed')]
        return self.values(names, ['-std=c11', '-ffreestanding', '-Wall', '-Wextra', '-Werror', '-DKW_CPU_KIND=KW_CPU_KIND_CM0',
                                   *includes(*folders, *HEADERS, 'include')], 'ours')

    @staticmethod
    def differences(names, a, b):
        a, b = (struct.unpack(f'<{len(names)}Q', x) for x in (a, b))
        return [f'{n}: newlib {x}, here {y}' for n, x, y in zip(names, a, b) if x != y]

    def test_same_as_newlib(self):
        names = table(text_of(ABI))
        self.assertGreater(len(names), 120)
        newlib, ours = self.values(names, NEWLIB, 'newlib'), self.ours(names)
        self.assertIsInstance(newlib, bytes, newlib)
        self.assertIsInstance(ours, bytes, ours)
        self.assertEqual(self.differences(names, newlib, ours), [])
        self.assertEqual(newlib, ours)

    def test_planted_defects(self):
        """Each of these changes shows in the table, under the name of what it changes."""
        text = text_of(ABI)
        names = table(text)
        newlib = self.values(names, NEWLIB, 'newlib')
        for old, new, wanted in (
                ('KW_PX_EDEADLK       45', 'KW_PX_EDEADLK       35', 'EDEADLK'),
                ('KW_O_CREAT      0x0200', 'KW_O_CREAT      0x0100', 'O_CREAT'),
                ('KW_S_IFDIR      0040000', 'KW_S_IFDIR      0060000', r'S_IFDIR|S_ISDIR'),
                ('long long       kw_time_t;', 'long            kw_time_t;', r'TYPE\(time_t\)'),
                ('long            kw_off_t;', 'int             kw_off_t;', r'TYPE\(off_t\)'),
                ('typedef unsigned long   kw_mode_t;', 'typedef unsigned short  kw_mode_t;', r'offsetof\(struct stat, st_nlink\)'),
                ('unsigned short st_uid, st_gid;\n    short          st_rdev;',
                 'short          st_rdev;\n    unsigned short st_uid, st_gid;', r'offsetof\(struct stat, st_rdev\)'),
                ('schedpolicy, schedparam;', 'schedpolicy, schedparam, more;', r'offsetof\(pthread_attr_t, detachstate\)')):
            with self.subTest(new):
                self.assertEqual(text.count(old), 1, old)
                ours = self.ours(names, text.replace(old, new))
                self.assertIsInstance(ours, bytes, ours)
                self.assertRegex('\n'.join(self.differences(names, newlib, ours)), f'(?m)^({wanted}): ')

    def rules(self, source):
        return ' '.join(re.findall(r'KW_EXPORT_RULE\(posix, "const (.*?)"\);', source)).split()

    def test_numbers_are_in_the_keys(self):
        """Every number that programs compile in stands in a const rule, once and outside of every #if."""
        source, want = text_of(SOURCE), sorted(set(numbers(text_of(ABI))) - NO_KEY)
        self.assertEqual(sorted(self.rules(source)), want)
        depth = 0
        for line in source.split('\n'):
            depth += bool(re.match(r'#\s*if', line)) - bool(re.match(r'#\s*endif', line))
            self.assertFalse(depth and 'KW_EXPORT_RULE' in line, line)
        self.assertNotEqual(sorted(self.rules(source.replace(' KW_PX_EROFS', ''))), want)       # control

    def test_layouts_of_the_firmware(self):
        """kw_posix_abi.c, compiled with every image, refuses a layout that is not the one of the contract."""
        flags = ['-mcpu=cortex-m0', '-mthumb', '-std=c11', '-ffreestanding', '-Wall', '-Wextra', '-Werror', '-DKW_CPU_KIND=KW_CPU_KIND_CM0',
                 *options_on(self.dir.name)]
        text = text_of(ABI)
        for old, new, wanted in (('', '', None),
                                 ('d_name[64]', 'd_name[56]', 'size of struct dirent'),
                                 ('uint8_t  d_type;', 'uint32_t d_type;', 'place of d_name in struct dirent'),
                                 ('typedef uint32_t        kw_px_handle_t;', 'typedef uint64_t        kw_px_handle_t;', 'size of pthread_t'),
                                 ('long           st_spare4[2];', 'long           st_spare4[3];', 'size of struct stat')):
            with self.subTest(new):
                self.write('changed/kw/posix_abi.h', text.replace(old, new, 1) if old else text)
                status, out = compile_files(GCC, [*flags, *includes(self.path('changed'), *HEADERS, 'include')],
                                            [os.path.join(ROOT, SOURCE)], self.dir.name)
                if wanted:
                    self.assertNotEqual(status, 0)
                    self.assertIn(wanted, out)
                else:
                    self.assertEqual(status, 0, out)


if __name__ == '__main__':
    unittest.main()
