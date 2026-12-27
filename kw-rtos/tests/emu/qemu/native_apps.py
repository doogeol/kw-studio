#!/usr/bin/env python3
"""Applications (kw/app.h) on the calls of kw-rtos alone: tests/target/qemu/native.cmake.

  native_apps.py --kind KIND --images DIR --cc GCC --cpu CPU --flags FILE --modules FILE.kwm... [--machine MACHINE]

  names     no name of POSIX in the images, the export table, the module SDK and the program files; hello.kwm needs
            five calls; a source that wants such a name is refused; the checks notice a planted name. Runs nothing
  builtin   the applications as parts of the firmware: text, whole lines from two threads and exit codes
  loader    the same sources as program files, one that is killed with a device, a file and a timer in its hands, one that is
            killed while two threads of it print, and one that crashes in kw_printf()
  cost      instructions, stack and bytes of the print functions, against the limits below

Exit status: 0 good, 1 bad, 77 no qemu-system-arm."""
import argparse
import json
import os
import re
import resource
import shlex
import signal
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import ratchet                                                                  # noqa: E402
import run_qemu                                                                 # noqa: E402
from kwelf import Elf                                                           # noqa: E402

IMAGES = ('native_builtin', 'native_loader', 'native_cost')
HELLO = r'hello: 0 argument\(s\), up \d+ ms'
HELLO_IMPORTS = {'kw_console_dev', 'kw_dev_get_from', 'kw_dev_put_from', 'kw_printf', 'kw_uptime_ms'}
TEXT = {'kw_vfmt', 'kw_vprint', 'kw_snprintf', 'kw_vsnprintf', 'kw_printf', 'kw_serial_printf', 'kw_serial_vprintf', 'kw_err_text'}
LIBC = {'memchr', 'strcpy', 'strncpy', 'strchr', 'strnlen', 'strrchr', 'strtol', 'strtoul', 'atoi'}
# Limits on the Cortex-M3, GCC 13.3 -Os: the least and the most. In the order of the enum of cost.c: 200 nop; kw_printf() of a
# number with 5 digits and of a text with 5 letters, above kw_serial_write() and with the line lock; kw_snprintf() of the
# number; the line lock alone. Then bytes of stack: above
# kw_serial_write(), and all of a thread that only prints a number (kw/app.h says how many: the same for every compiler).
# Another compiler gets a little more of the rest (ratchet.py).
# Cortex-M3, GCC 13.3 -Os의 최솟값과 최댓값이다. cost.c의 열거형 순서로 nop 200개, 다섯 자리 숫자와 다섯 글자 텍스트의
# kw_printf()(kw_serial_write() 위쪽, 라인 잠금 포함), 숫자의 kw_snprintf(), 라인 잠금만의 비용이다. 그다음은 스택 바이트 수다.
# kw_serial_write() 위쪽과 숫자만 출력하는 스레드 전체를 잰다. 전체 크기는 kw/app.h에 명시하며 컴파일러와 관계없이 같다. 다른
# 컴파일러는 나머지 항목에 약간의 여유를 더 준다(ratchet.py).
INSNS = {'insns[0]': (195, 210), 'insns[1]': (100, 680), 'insns[2]': (100, 480), 'insns[4]': (100, 380), 'insns[6]': (10, 90)}
STACK = {'stack_print': (100, 240), 'stack_thread': (260, 336)}
ENDS = 8                                                                        # as in loader.c
    # loader.c와 같다.
BYTES = {'kw_vfmt': 794, 'kw_vsnprintf+kw_snprintf': 99, 'kw_vprint+print_flush': 99, 'kw_serial_write_text+write_whole': 142,
         'kw_serial_vprintf+kw_serial_printf+kw_printf+put_serial': 124, 'kw_console_dev': 8,
         'kw_serial_line_lock+kw_serial_line_unlock': 54}
APP_BYTES = {'kw_apps_start+app_entry+kw_app_exit': 175, 'kw_app_': 24}


# Names of POSIX and of the C library that kw-rtos does not have; its own functions have the prefix kw_.
# kw-rtos에 없는 POSIX와 C 라이브러리 이름이다. 자체 함수에는 kw_ 접두사를 붙인다.
POSIX = frozenset('''open close read write lseek unlink stat fstat fsync isatty mkdir rmdir rename opendir closedir readdir __errno
    perror printf vprintf dprintf vdprintf fprintf sprintf snprintf vsnprintf puts putchar getchar clock_gettime nanosleep usleep
    sleep exit _exit abort getpid ioctl select poll malloc free calloc realloc pthread_create pthread_join pthread_exit pthread_self
    pthread_detach pthread_mutex_init pthread_mutex_lock pthread_mutex_unlock pthread_cond_wait pthread_cond_signal sched_yield
    sem_init sem_wait sem_post sem_getvalue sem_trywait sem_timedwait sem_destroy pipe dup dup2 fcntl access truncate ftruncate chdir getcwd
    kill raise signal sigaction alarm pause time gettimeofday clock clock_settime clock_getres clock_nanosleep environ getenv errno strerror
    fopen fclose fread fwrite fflush fseek ftell fgetc fgets fputc fputs getc gets putc ungetc feof ferror fileno fdopen fscanf scanf sscanf
    vfprintf vsprintf stdin stdout stderr strdup strndup atexit system mmap munmap mprotect sbrk _sbrk _write _read _open _close _lseek _fstat
    _isatty _kill _getpid pthread_equal pthread_cancel pthread_mutex_trylock pthread_cond_init pthread_cond_timedwait pthread_cond_broadcast
    pthread_attr_init pthread_key_create pthread_once mq_open mq_send mq_receive timer_create timer_settime'''.split())
HEADERS = frozenset('''assert.h dirent.h errno.h fcntl.h pthread.h sched.h semaphore.h stdio.h time.h unistd.h sys/stat.h
    sys/types.h'''.split())


def posix_in(names):
    return sorted(n for n in names if n in POSIX or re.match(r'kw_posix_|kw_px_|px_', n))


def defined(path):
    return {s.name for s in Elf(path).symbols if s.name and s.shndx}


def call(command):
    """Runs a program with at most 60 s of CPU time; its process group ends with this call. Returns (exit status, output)."""
    child = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                             start_new_session=True, preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_CPU, (60, 61)))
    try:
        out = child.communicate(timeout=run_qemu.WALL)[0]         # a paused process is not a hung one
            # 일시 정지된 프로세스는 멈춰 버린 것으로 보지 않는다.
        return child.returncode, out
    finally:
        try:
            os.killpg(child.pid, signal.SIGKILL)
        except (ProcessLookupError, PermissionError):
            pass
        child.wait()


class Names:
    def __init__(self, a):
        self.a, self.wrong = a, []
        self.sdk = os.path.join(a.images, 'native_loader', 'sdk')

    def must(self, good, text):
        if not good:
            self.wrong.append(text)

    def flags(self):
        with open(self.a.flags, encoding='utf-8') as f:
            return [w for line in f.read().split('\n') for w in shlex.split(line.removeprefix('SHELL:'))]

    def compile(self, folder, text):
        """Compiles a source as kw_add_module() compiles hello.c. Returns (exit status, messages, object file)."""
        source, target = os.path.join(folder, 'm.c'), os.path.join(folder, 'm.o')
        with open(source, 'w', encoding='utf-8') as f:
            f.write(text)
        status, message = call([self.a.cc, *self.flags(), '-c', source, '-o', target])
        return status, message, target

    def pack(self, folder, target):
        """The steps of kw_add_module() behind the compiler. Returns (exit status, messages) of the one that fails, or 0."""
        tool, out = [sys.executable, '-B', os.path.join(self.sdk, 'kwmod.py')], os.path.join(folder, 'm')
        cpu = [w for w in self.flags() if w.startswith(('-mcpu=', '-mthumb', '-mfpu=', '-mfloat-abi='))]     # KW_CPU is not a name of GCC
            # KW_CPU는 GCC가 쓰는 이름이 아니다.
        libgcc = call([self.a.cc, *cpu, '-print-libgcc-file-name'])[1].strip()
        for step in ([*tool, 'stubs', '--cpu', self.a.cpu, '--keys', os.path.join(self.sdk, 'exports.keys'), '--libgcc', libgcc,
                      '-o', out + '.S', target],
                     [self.a.cc, *cpu, '-nostdlib', '-nostartfiles', '-Wl,-q', '-Wl,-e,0', '-Wl,-T' + os.path.join(self.sdk, 'kwmod.ld'),
                      '-Wl,--fatal-warnings', target, out + '.S', '-lgcc', '-o', out + '.elf'],
                     [*tool, 'pack', '--cpu', self.a.cpu, '-o', out + '.kwm', out + '.elf']):
            status, message = call(step)
            if status:
                return status, message
        return 0, ''

    def imports(self, path):
        _, text = call([sys.executable, '-B', os.path.join(self.sdk, 'kwmod.py'), 'info', path, '--keys',
                        os.path.join(self.sdk, 'exports.keys')])
        return set(re.findall(r'^ +import 0x[0-9a-f]{8} (\w+):', text, re.M))

    def table(self, exports):
        """What is wrong with exports.json."""
        names = {e['name'] for e in exports} | {e['target'] for e in exports}
        return posix_in(names) + [e['name'] for e in exports if e['group'] == 'posix']

    def run(self):
        for image in IMAGES:
            path = os.path.join(self.a.images, image, image + '.elf')
            found = defined(path)
            self.must({'kw_vfmt', 'kw_vprint', 'main'} <= found, f'{image}: is this the right file?')
            self.must(not posix_in(found), f'{image}: {posix_in(found)}')
        with open(os.path.join(self.a.images, 'native_loader', 'exports.json'), encoding='utf-8') as f:
            exports = json.load(f)['exports']
        self.must(not self.table(exports), f'export table: {self.table(exports)}')
        for group, want in (('text', TEXT), ('libc', LIBC), ('module', {'kw_app_exit'})):       # the words of EXPORTS in the guide
            # 안내서의 EXPORTS에 나오는 단어
            have = {e['name'] for e in exports if e['group'] == group}
            self.must(want <= have, f'not exported in the group {group}: {sorted(want - have)}')
            self.must(group != 'text' or have <= want, f'also exported in the group {group}: {sorted(have - want)}')
        with open(os.path.join(self.sdk, 'exports.keys'), encoding='utf-8') as f:
            keys = set(re.findall(r'\w+', f.read()))
        self.must('kw_printf' in keys and not posix_in(keys), f'exports.keys: {posix_in(keys)}')
        headers = {os.path.relpath(os.path.join(at, n), os.path.join(self.sdk, 'include'))
                   for at, _, files in os.walk(os.path.join(self.sdk, 'include')) for n in files}
        self.must({'kw/app.h', 'kw/fmt.h', 'ctype.h', 'string.h'} <= headers and not headers & HEADERS,
                  f'headers of the SDK: {sorted(headers & HEADERS)}')
        for path in self.a.modules:
            used = self.imports(path)
            self.must(used and not posix_in(used), f'{path}: {sorted(used)}')
            if 'hello' in os.path.basename(path):
                self.must(used == HELLO_IMPORTS, f'{path}: imports {sorted(used)}')
            if 'quitter' in os.path.basename(path):
                self.must('kw_app_exit' in used, f'{path}: imports {sorted(used)}')
        self.controls(exports)
        return self.wrong

    def controls(self, exports):
        """The same checks on what they must refuse."""
        good = ('#include <kw/app.h>\nstatic int f(int n, char **v) { (void)v; return kw_printf("%d\\n", n); }\n'
                'KW_APP("m", 1, f, 512, 3);\n')
        with tempfile.TemporaryDirectory(prefix='kwnative-') as folder:
            rc, text, target = self.compile(folder, good)
            status, message = self.pack(folder, target) if rc == 0 else (rc, text)
            self.must(status == 0, f'a good source is refused: {message[-300:]}')
            self.must(not posix_in(defined(target)), 'a good object is refused')
            rc, text, _ = self.compile(folder, '#include <stdio.h>\n' + good)
            self.must(rc != 0 and 'stdio.h' in text, 'a program file can include <stdio.h>')
            rc, text, _ = self.compile(folder, good.replace('%d', '%s'))
            self.must(rc != 0 and 'format' in text, 'a wrong argument of kw_printf() compiles')
            rc, text, target = self.compile(folder, 'int printf(const char *, ...);\n' + good.replace('kw_printf', 'printf'))
            status, message = self.pack(folder, target) if rc == 0 else (0, text)
            self.must(status != 0 and 'printf' in message, f'a program that calls printf() is accepted: {message[-300:]}')
            rc, text, target = self.compile(folder, 'int write(int, const void *, unsigned);\n'
                                            'int write(int f, const void *b, unsigned n) { (void)b; return f + (int)n; }\n')
            self.must(rc == 0 and posix_in(defined(target)) == ['write'], 'a planted function is not found')
        self.must(self.table(exports + [dict(exports[0], name='printf')]) == ['printf'], 'a planted export is not found')


def run(a, image, files=(), shift=5, expect='failed_at:0'):
    """Runs an image; returns (what is wrong, the console text)."""
    with tempfile.TemporaryDirectory(prefix='kwnative-') as folder:
        output = os.path.join(folder, 'text')
        wrong, seen = run_qemu.one_run(a.machine, run_qemu.Image(os.path.join(a.images, image, image + '.elf')),
                                       {'expect': expect, 'output': output, 'files': ','.join(files)}, shift)
        print(f'{image}, shift {shift}: {seen}')
        with open(output, encoding='utf-8', newline='') as f:
            return wrong, re.sub(r'^qemu-system-arm: .*\n', '', f.read(), flags=re.M)      # what QEMU says itself
                # QEMU 자체의 출력


def lines_of(text, wrong):
    """The lines of the console; every one ends in CR LF."""
    if text.count('\n') != text.count('\r\n') or text.count('\r') != text.count('\n') or not text.endswith('\n'):
        wrong.append(f'line ends: {text[-80:]!r}')
    return text.replace('\r\n', '\n').split('\n')[:-1]


def builtin(a):
    bad = []
    for shift in (4, 5, 6):                             # the ticks change the thread at other characters
                                                        # 틱에 따라 다른 문자 위치에서 스레드가 전환된다.
        wrong, text = run(a, 'native_builtin', shift=shift,
                          expect='failed_at:0,applications:2,hello_code:0,quitter_code:7,in_handler:1')
        lines = lines_of(text, wrong)
        if lines[:1] != ['boot b007'] or lines[-1:] != ['end: no such device, failed']:
            wrong.append(f'the first and the last line are {lines[:1]} and {lines[-1:]}')
        if len([x for x in lines if re.fullmatch(HELLO, x)]) != 1:
            wrong.append('no whole line of hello.c')
        at = lines.index('a') if 'a' in lines else 0
        if lines[at:at + 3] != ['a', '', 'b']:
            wrong.append(f'an empty line inside a text: {lines[at:at + 3]}')
        printed = [x for x in lines if x.startswith('<') or x.endswith('>')]
        fifty = 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWX'
        want = {f'<{c}{i:04}{fifty}{"":43}>' for c in 'AB' for i in range(40)}
        if len(printed) != 80 or set(printed) != want:
            wrong.append(f'{len(printed)} lines of the two threads, {len(set(printed) - want)} of them broken')
        elif [x[1] for x in printed] in (['A'] * 40 + ['B'] * 40, ['B'] * 40 + ['A'] * 40):
            wrong.append('the two threads printed one after the other: nothing was tried')
        bad += wrong
    return bad


def loader(a):
    names = ('hello', 'quitter', 'holder', 'talker', 'crasher')            # by their numbers in loader.c
        # loader.c에서 정한 번호 순서다.
    order = {next(k for k in names if k in os.path.basename(m)): m for m in a.modules}
    wrong, text = run(a, 'native_loader', [order[n] for n in names],
                      expect='failed_at:0,missing:0,hello_code:0,quitter_code:7')
    lines = lines_of(text, wrong)
    if not lines or not re.fullmatch(HELLO, lines[0]):
        wrong.append(f'the first line is {lines[:1]}')
    # talker.c, ended ENDS times: each time whole lines of both threads, counted from 0, and then the line of the firmware.
    # crasher.c, whose own line never comes: alone, and beside talker.c.
    # talker.c를 ENDS번 종료한다. 매번 두 스레드의 온전한 줄을 0부터 세고 이어서 펌웨어의 줄을 본다. 자체 줄을 출력하지 못하는
    # crasher.c는 단독으로도, talker.c와 함께도 실행한다.
    want = [(['second', 'talker'], 'unloaded')] * ENDS + [([], 'after the fault'), (['second', 'talker'], 'after the fault')]
    count, at = {}, 0
    for line in lines[1:]:
        m = re.fullmatch(r'\[(talker|second) (\d{4})(?: 0123456789){4}\]', line)
        if m and int(m[2]) == count.get(m[1], 0):
            count[m[1]] = int(m[2]) + 1
        elif at < len(want) and (sorted(count), line) == want[at]:
            count, at = {}, at + 1
        elif not m or at < len(want) or int(m[2]) == 0:         # the last talker.c goes on until it is unloaded
                                                                # 마지막 talker.c는 언로드할 때까지 계속 실행한다.
            wrong.append(f'behind {at} ends of a program and {count}: the line {line!r}')
            break
    if at != len(want):
        wrong.append(f'{at} ends of a program that prints, not {len(want)}')
    return wrong


def cost(a):
    insns = {n: (low, ratchet.limit(high, a.cc)) for n, (low, high) in INSNS.items()}
    expect = [f'{n}:{s}{v}' for n, (low, high) in {**insns, **STACK}.items() for s, v in (('>', low), ('<', high + 1))]
    wrong, _ = run(a, 'native_cost', shift=0, expect='insns[3]:+,insns[5]:+,' + ','.join(expect))
    for image, limits in (('native_cost', BYTES), ('native_builtin', APP_BYTES)):
        sizes = {}
        for s in Elf(os.path.join(a.images, image, image + '.elf')).symbols:
            sizes[s.name] = max(sizes.get(s.name, 0), s.size)
        for names, most in limits.items():
            have, most = sum(sizes.get(n, 0) for n in names.split('+')), ratchet.limit(most, a.cc)
            print(f'  {names}: {have} bytes')
            if not 0 < have <= most:
                wrong.append(f'{names}: {have} bytes, the limit is {most}')
    return wrong


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--kind', required=True, choices=('names', 'builtin', 'loader', 'cost'))
    p.add_argument('--images', required=True)
    p.add_argument('--cc', required=True)
    p.add_argument('--cpu', required=True)
    p.add_argument('--modules', default=[], nargs='+', help='all kinds but builtin')
    p.add_argument('--flags', required=True, help='compile options of hello.kwm, one per line')
    p.add_argument('--machine')
    a = p.parse_args()
    if a.kind != 'names' and not run_qemu.shutil.which(run_qemu.QEMU):
        print(f'no {run_qemu.QEMU}')
        return 77
    wrong = Names(a).run() if a.kind == 'names' else {'builtin': builtin, 'loader': loader, 'cost': cost}[a.kind](a)
    for line in wrong:
        print(f'  {line}')
    print(f'{a.kind}: {"FAILED" if wrong else "ok"}')
    return 1 if wrong else 0


if __name__ == '__main__':
    sys.exit(main())
