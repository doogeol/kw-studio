#!/usr/bin/env python3
"""The standard headers of the POSIX layer as a program uses them: every function and macro as a plain statement, each header
alone, any order of includes, for every Arm CPU kind and in the compiler of the host; the headers inside the SDK of a firmware,
with programs built from it."""
import os
import re
import shutil
import sys
import unittest

import test_build_system as base
from posixbuild import (GCC, HEADERS, HOST_CC, OPTIONS, REFUSAL, ROOT, compile_files, cpu_rows, image_flags, includes, kind_macro,
                        module_flags, options_on, text_of)
from test_build_system import BuildSystem
from tooltest import ToolTest

# Statements per header. A file with one entry includes this header only; one file has all of them.
USE = {
    'assert.h': '''    assert(n == 0);
    if (n) assert(b != b + 1); else assert(1);
''',
    'ctype.h': '''    n = isdigit('1') + isalpha('a') + isalnum('0') + isspace(' ') + isupper('A') + islower('a') + isxdigit('f') + isprint('~');
    isdigit(-1);
    n = toupper(tolower('X'));
''',
    'dirent.h': '''    DIR *d = opendir("/");
    struct dirent e, *p;
    while ((p = readdir(d)) != NULL) n += p->d_type == DT_DIR || p->d_type == DT_REG || p->d_name[0] || p->d_ino;
    n += kw_readdir(d, &e);
    readdir(d);
    closedir(d);
''',
    'errno.h': '''    errno = 0;
    n = errno;
    switch (errno) { case EPERM: case EWOULDBLOCK: case ETIMEDOUT: n = *__errno(); }
''',
    'fcntl.h': '''    open("f", O_RDONLY);
    n = open("f", O_WRONLY | O_CREAT | O_EXCL | O_TRUNC | O_APPEND, 0644) & O_ACCMODE;
    n = open("f", O_RDWR);
''',
    'pthread.h': '''    static unsigned long long stack[64];
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    static pthread_cond_t c = PTHREAD_COND_INITIALIZER;
    pthread_mutexattr_t unused = 0;
    pthread_condattr_t unused2 = 0;
    struct timespec t = { 1, 0 };
    pthread_attr_t a;
    pthread_t th;
    void *ret;
    (void)unused, (void)unused2;
    pthread_attr_init(&a);
    pthread_attr_setstack(&a, stack, sizeof(stack));
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_JOINABLE);
    pthread_create(&th, &a, thread, NULL);
    pthread_attr_destroy(&a);
    pthread_join(th, &ret);
    pthread_detach(th);
    if (pthread_equal(th, pthread_self())) pthread_exit(NULL);
    pthread_mutex_init(&m, NULL);
    pthread_mutex_lock(&m);
    pthread_mutex_trylock(&m);
    pthread_cond_init(&c, NULL);
    pthread_cond_wait(&c, &m);
    pthread_cond_timedwait(&c, &m, &t);
    pthread_cond_signal(&c);
    pthread_cond_broadcast(&c);
    pthread_cond_destroy(&c);
    pthread_mutex_unlock(&m);
    pthread_mutex_destroy(&m);
''',
    'sched.h': '''    sched_yield();
''',
    'semaphore.h': '''    struct timespec t = { 1, 0 };
    sem_t s;
    sem_init(&s, 0, 1);
    sem_wait(&s);
    sem_trywait(&s);
    sem_timedwait(&s, &t);
    sem_post(&s);
    sem_getvalue(&s, &n);
    sem_destroy(&s);
''',
    'stdio.h': '''    va_list *ap = list;
    FILE *f = fopen("f", "r+");
    printf("%d %s\\n", n, b);
    vprintf("%d", *ap);
    dprintf(1, "%d", n);
    vdprintf(1, "%d", *ap);
    snprintf(b, sizeof(b), "%d", n);
    vsnprintf(b, sizeof(b), "%d", *ap);
    sprintf(b, "%d", n);
    sprintf(b, "text");
    fprintf(stderr, "%d", n);
    fprintf(stderr, "text");
    vfprintf(stdout, "%d", *ap);
    puts("text");
    putchar('c');
    getchar();
    perror("text");
    rename("a", "b");
    fputs("text", stdout);
    if (n) fputs(b, f); else fprintf(f, "x");
    fputc('c', f);
    fgetc(stdin);
    fgets(b, sizeof(b), stdin);
    fread(b, 1, sizeof(b), f);
    fwrite(b, 2, 3, f);
    fseek(f, 0, SEEK_END);
    n = (int)ftell(f) + fileno(f) + EOF;
    fflush(stdout);
    fclose(f);
''',
    'stdlib.h': '''    char *end;
    long v = strtol("1", &end, 0) + (long)strtoul("1", NULL, 16);
    void *p = malloc(8);
    p = realloc(p, 16);
    free(p);
    free(calloc(2, 8));
    atoi("1");
    if (v) abort();
    exit(n ? EXIT_SUCCESS : EXIT_FAILURE);
''',
    'string.h': '''    char d[8];
    memset(d, 0, sizeof(d));
    memcpy(d, b, 4);
    memmove(d, d + 1, 4);
    strcpy(d, "a");
    strncpy(d, b, sizeof(d));
    n = memcmp(b, d, 4) + strcmp(b, d) + strncmp(b, d, 4) + (int)strlen(b) + (int)strnlen(b, 4) + (int)strspn(b, d) + (int)strcspn(b, d);
    n += memchr(b, 0, 4) != NULL || strchr(b, 'a') != strrchr(b, 'a');
''',
    'sys/stat.h': '''    struct stat s;
    stat("f", &s);
    fstat(0, &s);
    mkdir("d", 0755);
    n = S_ISREG(s.st_mode) + S_ISDIR(s.st_mode) + S_ISCHR(s.st_mode) + (int)s.st_size;
    n += (s.st_mode & S_IFMT) == S_IFREG || s.st_mode == S_IFDIR || s.st_mode == S_IFCHR;
''',
    'sys/types.h': '''    ssize_t a = 1; off_t o = 1; time_t t = 1; clockid_t c = 1; useconds_t u = 1; mode_t m = 1; pid_t p = 1; size_t z = 1;
    n = (int)a + (int)o + (int)t + (int)c + (int)u + (int)m + p + (int)z;
''',
    'time.h': '''    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    clock_gettime(CLOCK_MONOTONIC, &t);
    nanosleep(&t, NULL);
''',
    'unistd.h': '''    write(STDOUT_FILENO, b, 1);
    write(STDERR_FILENO, b, 1);
    read(STDIN_FILENO, b, 1);
    lseek(3, 0, SEEK_SET);
    lseek(3, 0, SEEK_CUR);
    lseek(3, 0, SEEK_END);
    fsync(3);
    close(3);
    unlink("f");
    rmdir("d");
    sleep(1);
    usleep(1);
    if (getpid() && isatty(0)) _exit(0);
''',
}
INTERNAL = re.compile(r'^(KW_|_)')              # names of a header that no program uses
HOST_TAGS = ['-Dkw_timespec=timespec', '-Dkw_stat=stat', '-Dkw_dirent=dirent']      # which kw/posix_abi.h does for a target
FS_ORDERS = [('kw/kw_fs.h', 'kw/posix.h'), ('kw/posix.h', 'kw/kw_fs.h')]
HOST_LIBRARY = ('dirent.h', 'errno.h', 'fcntl.h', 'pthread.h', 'stdio.h', 'stdlib.h', 'string.h', 'sys/stat.h', 'time.h', 'unistd.h')


def headers():
    out = []
    for folder in HEADERS:
        for path, _, files in os.walk(os.path.join(ROOT, folder)):
            out += [os.path.relpath(os.path.join(path, f), os.path.join(ROOT, folder)) for f in files]
    return sorted(out)


def header_text(name):
    return next(text_of(f, name) for f in HEADERS if os.path.exists(os.path.join(ROOT, f, name)))


def declared(name):
    """Functions, types and macros of a header."""
    text = re.sub(r'/\*.*?\*/', ' ', header_text(name), flags=re.S)
    macros = re.findall(r'(?m)^[ \t]*#[ \t]*define[ \t]+(\w+)', text)
    text = re.sub(r'__attribute__\s*\(\(.*?\)\)\)?', '', re.sub(r'(?m)^[ \t]*#.*$', '', text))
    functions = re.findall(r'(?m)^(?:static inline )?[a-z][\w \t]*?[ \t*](\w+)\([^;{]*\)\s*[;{\n]', text)
    types = re.findall(r'(?m)^typedef .*?(\w+);', text)
    return {n for n in (*macros, *functions, *types) if not INTERNAL.match(n) or n in ('__errno', '_exit')}


def program(names, statements=None):
    """A source that includes `names` in this order and has the statements of each header."""
    parts = [f'''void use_{i}(int n, char *b, void *list);
void use_{i}(int n, char *text, void *list)
{{
    char b[8] = "text";
    (void)list; (void)n; (void)b; (void)text;
{(statements or USE)[name]}}}
''' for i, name in enumerate(names)]
    thread = 'void *thread(void *arg);\nvoid *thread(void *arg) { return arg; }\n' if 'pthread.h' in names else ''
    return ''.join(f'#include <{n}>\n' for n in names) + thread + ''.join(parts)


class Headers(ToolTest):
    """Compiled, not linked."""

    def sources(self):
        """The programs of all cases -> their paths"""
        names = list(USE)
        texts = {'all': program(names), 'reverse': program(names[::-1])}
        texts.update({'only_' + re.sub(r'\W', '_', n): program([n]) for n in names})
        texts['twice'] = ''.join(f'#include <{n}>\n' for n in names) + program(names)
        texts['ndebug'] = '#define NDEBUG\n' + program(['assert.h']) + '#undef NDEBUG\n#include <assert.h>\n' \
            'void again(int n);\nvoid again(int n) { assert(n); }\n'
        texts['heap'] = '#define KW_HEAP_BYTES 256\n#include <kw/heap_impl.h>\n' + program(['stdlib.h'])
        texts['heap_lock'] = '#include <pthread.h>\nstatic pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;\n' \
            '#define KW_HEAP_LOCK() pthread_mutex_lock(&m)\n#define KW_HEAP_UNLOCK() pthread_mutex_unlock(&m)\n' + texts['heap']
        texts['native_first'] = '#include "kw/posix.h"\n' + texts['all']
        texts['native_last'] = texts['all'] + '#include "kw/posix.h"\n'
        return [self.write(f'{n}.c', t) for n, t in texts.items()]

    def orders(self, more=()):
        """kw/kw_fs.h and kw/posix.h in both orders, and used together."""
        body = '''int both(kw_file_t *f, struct kw_fs_dirent *a, struct kw_dirent *b, struct kw_stat *s);
int both(kw_file_t *f, struct kw_fs_dirent *a, struct kw_dirent *b, struct kw_stat *s)
{
    (void)a; (void)b; (void)f; (void)s;
    return KW_FS_O_RDONLY == KW_O_RDONLY && KW_FS_SEEK_END == KW_SEEK_END;
}
'''
        return [self.write(f'fs{i}_{k}.c', ''.join(f'#include <{h}>\n' for h in order) + body)
                for i, pair in enumerate(FS_ORDERS)
                for k, order in enumerate([pair] + ([(*more, *pair), (*pair, *more)] if more else []))]

    def target(self, kind, on=OPTIONS, files=2):
        """Compiler flags of an image for this CPU kind, the POSIX layer on."""
        return [*cpu_rows()[kind], *image_flags(), f'-DKW_CPU_KIND={kind_macro(kind)}', *options_on(self.dir.name, on, files),
                *includes('include', 'arch/arm/include', 'soc/kwref_arm', *HEADERS)]

    def good(self, *args):
        status, text = compile_files(*args, self.dir.name)
        self.assertEqual(status, 0, text[:3000])

    def bad(self, pattern, *args):
        status, text = compile_files(*args, self.dir.name)
        self.assertNotEqual(status, 0, 'the compiler accepts it')
        self.assertRegex(text, pattern)

    def test_statements_are_complete(self):
        """Every header has its statements, and they name everything that the header declares."""
        self.assertEqual(sorted({*USE, 'inttypes.h'}), headers())
        for name, text in USE.items():
            names = declared(name)
            self.assertTrue(names, name)
            if name == 'errno.h':                       # the numbers are the list of test_posix_abi.py
                names = {n for n in names if not re.match(r'E[A-Z0-9]+$', n)}
            self.assertEqual({n for n in names if not re.search(rf'\b{n}\b', text)}, set(), name)
        self.assertLess({'open', 'O_EXCL'}, declared('fcntl.h'))
        self.assertLess({'fgets', 'fputs', 'FILE', 'vsnprintf', 'EOF'}, declared('stdio.h'))
        self.assertLess({'_exit', 'getpid', 'lseek'}, declared('unistd.h'))

    @unittest.skipUnless(GCC, 'no arm-none-eabi-gcc')
    def test_programs_on_every_cpu(self):
        rows = cpu_rows()
        self.assertEqual(len(rows), 8)
        sources = self.sources()
        for kind in rows:
            with self.subTest(kind):
                self.good(GCC, [*self.target(kind), *module_flags()], sources)

    @unittest.skipUnless(GCC, 'no arm-none-eabi-gcc')
    def test_firmware_on_every_cpu(self):
        """kw_posix_abi.c with each option alone, all and none; the two headers with names of files, in both orders."""
        for kind in cpu_rows():
            for on, files in ((OPTIONS, 2), ((), 0), *(((o,), 2) for o in OPTIONS), (('TIER2', 'THREADS'), 0)):
                if kind in ('cortex-m0', 'cortex-m3') or on == OPTIONS:
                    with self.subTest(kind=kind, on=on, files=files):
                        self.good(GCC, [*self.target(kind, on, files), *includes('third_party/littlefs')],
                                  [os.path.join(ROOT, 'lib/posix/kw_posix_abi.c'), *self.orders()])

    @unittest.skipUnless(GCC, 'no arm-none-eabi-gcc')
    def test_no_code_and_no_data(self):
        self.good(GCC, self.target('cortex-m0'), [os.path.join(ROOT, 'lib/posix/kw_posix_abi.c')])
        r = base.run(['arm-none-eabi-size', self.path('kw_posix_abi.o')])
        self.assertEqual(r.text.split('\n')[1].split()[:3], ['0', '0', '0'], r.text)

    @unittest.skipUnless(HOST_CC, 'no C compiler of the host')
    def test_host_compiler(self):
        """Another compiler reads the programs; and kw/posix.h stands beside the C library of the host, as in a host test."""
        common = [*(f for f in image_flags() if f != '-ffreestanding'), '-DKW_CPU_KIND=KW_CPU_KIND_HOST', *options_on(self.dir.name),
                  '-I' + os.path.join(ROOT, 'include')]
        self.good(HOST_CC, [*common, '-ffreestanding', *HOST_TAGS, *includes(*HEADERS)], self.sources())
        self.good(HOST_CC, [*common, '-D_DEFAULT_SOURCE', *includes('arch/sim/include', 'third_party/littlefs', 'soc/sim')],
                  self.orders(HOST_LIBRARY))

    @unittest.skipUnless(HOST_CC, 'no C compiler of the host')
    def test_riscv_front_end(self):
        """No compiler for RISC-V is needed: clang reads the sources for that CPU."""
        flags = ['--target=riscv32-unknown-elf', '-march=rv32imc', '-mabi=ilp32', '-fsyntax-only', '-Qunused-arguments']
        if compile_files(HOST_CC, [*flags, '-x', 'c'], [os.devnull], self.dir.name)[0]:
            self.skipTest('this compiler does not know RISC-V')
        self.good(HOST_CC, [*flags, *image_flags(), f'-DKW_CPU_KIND={kind_macro("rv32imc")}', '-DKW_MODULE_BUILD=1',
                            *options_on(self.dir.name), *includes('include', *HEADERS)],
                  [*self.sources(), os.path.join(ROOT, 'lib/posix/kw_posix_abi.c')])

    @unittest.skipUnless(GCC, 'no arm-none-eabi-gcc')
    def test_planted_defects(self):
        """Changes of a header that the cases above have to notice."""
        flags, abi = self.target('cortex-m0'), os.path.join(ROOT, 'lib/posix/kw_posix_abi.c')
        self.sources()
        for i, (header, old, new, source, pattern) in enumerate((
                ('unistd.h', 'ssize_t  write(int fd, const void *buf', 'ssize_t  write(int fd, void *buf', abi, 'write is not declared as'),
                ('stdio.h', 'int  vdprintf(int fd,', 'long vdprintf(int fd,', abi, 'vdprintf is not declared as'),
                ('pthread.h', 'int pthread_cond_init(pthread_cond_t *c, const void *attr)',
                 'int pthread_cond_init(pthread_cond_t *c, const pthread_condattr_t *attr)', abi, 'pthread_cond_init is not declared as'),
                ('stdio.h', '#endif /* KW_POSIX_STDIO_H */', '#define fflush(f) (0)\n#endif', 'all.c', 'statement with no effect'),
                ('stdio.h', '#include "unistd.h"\n', '', 'only_stdio_h.c', 'SEEK_CUR|implicit declaration'),
                ('pthread.h', '#include "errno.h"\n', '', 'only_pthread_h.c', 'EINVAL'),
                ('assert.h', '#undef assert\n', '', 'ndebug.c', 'redefined'),
                ('sys/stat.h', '#define KW_POSIX_SYS_STAT_H\n', '#define KW_POSIX_SYS_STAT_H\n#define KW_CLOCK_MONOTONIC 5\n', 'all.c',
                 'redefined'))):
            with self.subTest(header=header, new=new):
                text = header_text(header)
                self.assertEqual(text.count(old), 1, old)
                changed = self.path(f'changed{i}')          # all headers: they include each other from their own directory
                for folder in HEADERS:
                    shutil.copytree(os.path.join(ROOT, folder), changed, dirs_exist_ok=True)
                self.write(os.path.join(changed, header), text.replace(old, new))
                self.bad(pattern, GCC, ['-I' + changed, *flags], [source])
        # The names of the file system, were they those of this layer again.
        self.write('old_fs.c', '#include "kw/posix.h"\n#include "kw/kw_fs.h"\n#define KW_O_RDONLY LFS_O_RDONLY\n')
        self.bad('redefined', GCC, [*flags, *includes('third_party/littlefs')], ['old_fs.c'])


FOLDER = 'samples/xposix'
PARTS = 'kernel work arch arch_kernel arch_common soc board boot libc libgcc crc fmt posix_headers'
CONFIG = 'CONFIG KW_CFG_FS=1'                        # these images hold no loader
ON = ' '.join(f'KW_CFG_POSIX_{o}=1' for o in OPTIONS)
# strspn() and strcspn() are declared for littlefs; modules do not get them.
PROGRAM = ('#define KW_HEAP_BYTES 256\n#include <kw/heap_impl.h>\n' + program(list(USE)) + \
    'int main(int argc, char **argv)\n{\n' + ''.join(f'    use_{i}(argc, argv[0], argv);\n' for i in range(len(USE))) + '    return 0;\n}\n').replace(
    ' + (int)strspn(b, d) + (int)strcspn(b, d)', '')
FILES = {
    'CMakeLists.txt': f'''kw_component(xposix SOURCES calls.c)
kw_add_image(pfw COMPONENTS xposix {PARTS} SOURCES main.c EXPORTS ALL {CONFIG} KW_CFG_POSIX=1 {ON})
kw_add_image(pfw_small COMPONENTS xposix {PARTS} SOURCES main.c EXPORTS ALL {CONFIG} KW_CFG_POSIX=1 KW_CFG_POSIX_FILES=0)
kw_add_image(pfw_off COMPONENTS {PARTS} SOURCES main.c EXPORTS ALL {CONFIG})
kw_add_module(everything FIRMWARE pfw SOURCES everything.c KIND app STACK 1024)
kw_add_module(hello FIRMWARE pfw_small SOURCES hello.c KIND app STACK 512)
kw_add_module(late FIRMWARE pfw_small SOURCES late.c KIND app STACK 512)
''',
    'main.c': '''#include "kw/kw.h"
#include "kw/kw_export.h"
int main(void);
uint32_t kw_export_find(uint32_t key)
{
    uint32_t i = 0;

    while (i < kw_export_count && kw_export_table[i].key != key)
        i++;
    return i < kw_export_count ? (uint32_t)(uintptr_t)kw_export_table[i].addr : 0u;
}
int main(void)
{
    kw_kernel_init();
    if (kw_export_find(1u) == 0u)
        kw_kernel_start();
    return 0;
}
''',
    'everything.c': PROGRAM,
    'hello.c': '''#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
int main(int argc, char **argv)
{
    struct timespec t = { 0, 1000000 };

    printf("hello %s\\n", strchr(argv[0], '/') ? "path" : argv[argc - 1]);
    return nanosleep(&t, NULL) < 0 ? errno : 0;
}
''',
    'late.c': '#include <unistd.h>\nint main(void) { return fsync(3); }\n',
}
BY_NAME = ('vprintf', 'vdprintf', 'vsnprintf')      # a va_list: the key sees the name only


def calls():
    """A stand-in for the code of the layer: each function that kw_posix_abi.c compares, one instruction long, with its export
    line, inside the same #if."""
    out = ['#include "kw/kw_export.h"', '#include "kw/posix.h"']
    for line in text_of('lib/posix/kw_posix_abi.c').split('/* ---- prototypes')[1].split('SAME(open);', 1)[1].split('\n'):
        m = re.fullmatch(r'SAME(?:_AS)?\((\w+)(?:, (\w+))?\);', line)
        if m:
            name, function = m[1], m[2] or 'kw_posix_' + m[1]
            if name != '_exit':
                out.append(f'__asm__(".pushsection .text.{function},\\"ax\\",%progbits\\n.balign 4\\n.global {function}\\n'
                           f'.thumb_func\\n.type {function},%function\\n{function}: bx lr\\n.size {function},.-{function}\\n.popsection");')
            out.append(f'KW_EXPORT_ATTR(posix, {name}, {function}, "nodecl");' if name in BY_NAME else
                       f'KW_EXPORT_AS(posix, {name}, {function});')
        elif line.startswith('#'):
            out.append(line)
    text = '\n'.join(out) + '\n'
    return text.replace('#include "kw/posix.h"\n', '#include "kw/posix.h"\n' + '\n'.join(
        ['__asm__(".pushsection .text.kw_posix_open,\\"ax\\",%progbits\\n.global kw_posix_open\\n.thumb_func\\n'
         '.type kw_posix_open,%function\\nkw_posix_open: bx lr\\n.popsection");', 'KW_EXPORT_AS(posix, open, kw_posix_open);']) + '\n', 1)


class Sdk(BuildSystem):
    """Firmware images with the layer, their SDK directories and programs built from them."""

    def names(self, board, image):
        rows = (line.split() for line in self.read(board, f'images/{image}/sdk/exports.keys').splitlines()[1:])
        return {r[2]: r[0] for r in rows}

    def table(self, board, image):
        return set(re.findall(r'(?m)^ +\{ 0x\w+u, kw_exp_\d+ \}, +/\* (\w+)', self.read(board, f'images/{image}/kw_exports.c')))

    def test_programs(self):
        for name, text in {**FILES, 'calls.c': calls()}.items():
            self.put(os.path.join(self.src, FOLDER, name), text)
        config = os.path.join(self.src, 'include/kw/kw_config.h')
        with open(config, encoding='utf-8') as f:
            text = f.read()
        self.put(config, REFUSAL.sub('', text))
        for board in ('emu_m0', 'ref_m3'):
            with self.subTest(board):
                self.expect(self.cmake(self.at(board), f'-DKW_BOARD={board}'), 0)
                self.expect(self.build(self.at(board), 'everything', 'hello', 'pfw', 'pfw_small', 'pfw_off'), 0)
                self.one_board(board)

    def one_board(self, board):
        all_on, small, off = (self.names(board, i) for i in ('pfw', 'pfw_small', 'pfw_off'))
        must = {'open', 'close', 'read', 'write', 'lseek', '__errno', 'printf', 'vsnprintf', 'nanosleep', 'exit', '_exit', 'abort',
                'getpid', 'memchr', 'strcpy', 'strncpy', 'strchr'}
        more = {'unlink', 'stat', 'fsync', 'isatty', 'mkdir', 'rename', 'perror', 'strtol', 'strtoul', 'atoi', 'strrchr', 'strnlen',
                'pthread_create', 'sem_getvalue', 'sched_yield', 'opendir', 'kw_readdir', 'closedir'}
        self.assertLess(must | more, all_on.keys())
        self.assertLess(must, small.keys())
        self.assertEqual(more & small.keys(), set())
        self.assertEqual((must | more) & off.keys(), set())
        self.assertEqual(self.table(board, 'pfw'), all_on.keys())
        # An option changes no key: a program that does not use it loads into both firmwares.
        self.assertEqual({n: all_on[n] for n in small}, small)
        kwmod = os.path.join(self.src, 'scripts/kwmod.py')
        for image, module, status, text in (('pfw', 'hello', 0, 'ok'), ('pfw_small', 'hello', 0, 'ok'),
                                            ('pfw_small', 'everything', 1, 'pthread_create|0x')):
            r = base.run([sys.executable, '-B', kwmod, 'check', '--keys', self.at(board, f'images/{image}/sdk/exports.keys'),
                          self.at(board, FOLDER, module + '.kwm')])
            self.expect(r, status, text)
        # The SDK has the headers of what the firmware has, and nothing of the C library of the compiler.
        def sdk(image, name):
            return os.path.exists(self.at(board, f'images/{image}/sdk/include', name))
        self.assertEqual([n for n in headers() if not sdk('pfw', n)], [])
        self.assertEqual([n for n in headers() if not sdk('pfw_small', n)], ['dirent.h', 'pthread.h', 'sched.h', 'semaphore.h'])
        self.assertTrue(sdk('pfw_off', 'kw/heap_impl.h') and not sdk('pfw_off', 'unistd.h'))
        used = self.read(board, FOLDER, 'CMakeFiles/everything.obj.dir/everything.c.obj.d').replace('\\\n', ' ').split()
        self.assertTrue(any(f.endswith('sdk/include/stdio.h') for f in used), used)
        self.assertEqual([f for f in used if '/arm-none-eabi/include/' in os.path.realpath(f)], [])
        # A call that this firmware lacks is an error of the build, not of the chip.
        self.expect(self.build(self.at(board), 'late'), 1, 'fsync')


for _generator in base.GENERATORS:
    _name = 'Sdk' + ('Ninja' if _generator == base.NINJA else 'Make')
    globals()[_name] = unittest.skipUnless(GCC and shutil.which('cmake'), 'needs cmake and arm-none-eabi-gcc')(
        type(_name, (Sdk, unittest.TestCase), {'generator': _generator, '__module__': __name__}))

if __name__ == '__main__':
    unittest.main()
