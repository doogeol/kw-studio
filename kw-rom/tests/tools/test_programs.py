#!/usr/bin/env python3
"""kw-rom: tests of the programs that people start: scripts/send_image.py, check_alone.py and runner.py, and what can be said
about the RISC-V draft without its compiler. Python and CMake only.

usage: test_programs.py"""
import os
import pty
import re
import select
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import tty
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
import check_alone      # noqa: E402
import runner           # noqa: E402
import send_image       # noqa: E402


class SenderRules(unittest.TestCase):
    """The protocol of contract 3.3 without a port."""
    image = bytes(range(256)) * 5                   # 1280 bytes: two blocks and a half
                                                    # 1280바이트는 두 블록 반이다

    def sender(self):
        return send_image.Sender(self.image)

    def test_blocks(self):
        s = self.sender()
        self.assertEqual(s.feed(ord('x')), b'')
        self.assertEqual([s.feed(ord('?')) for _ in range(3)],
                         [self.image[:512], self.image[512:1024], self.image[1024:] + bytes(256)])
        self.assertIsNone(s.result)
        s.feed(ord('K'))
        self.assertEqual(s.result, 0)
        self.assertEqual(s.feed(ord('?')), b'')

    def test_refused(self):
        s = self.sender()
        s.feed(ord('?'))
        s.feed(ord('E'))
        self.assertIsNone(s.result)
        s.feed(0x17)
        self.assertEqual(s.result, 0x17)

    def test_unanswered_rounds(self):
        """A ROM that waited alone sends E 0x10 in every round: that says nothing about this image."""
        s = self.sender()
        for byte in b'E\x10E\x10':
            self.assertEqual(s.feed(byte), b'')
        self.assertIsNone(s.result)
        self.assertEqual(s.feed(ord('?')), self.image[:512])

    def test_past_the_end(self):
        s = self.sender()
        for _ in range(3):
            s.feed(ord('?'))
        self.assertEqual(s.feed(ord('?')), b'')
        s.feed(ord('E'))
        s.feed(0x20)
        self.assertEqual(s.result, 0x20)


class SerialPort(unittest.TestCase):
    """The program on a real terminal device; a thread plays the ROM at the other end."""

    def talk(self, answer, image, timeout=10):
        rom, port = pty.openpty()
        received = bytearray()

        def play():
            for _ in range(len(image) // 512):
                time.sleep(0.02)
                os.write(rom, b'?')
                end = len(received) + 512
                while len(received) < end:
                    received.extend(os.read(rom, end - len(received)))
            os.write(rom, answer)
        thread = threading.Thread(target=play, daemon=True)
        try:
            fd = send_image.open_port(os.ttyname(port), 115200)
            try:
                thread.start()
                result = send_image.transfer(fd, send_image.Sender(image), timeout)
                thread.join(10)
                return result, bytes(received)
            finally:
                os.close(fd)
        finally:
            os.close(port)
            os.close(rom)

    def test_accepted(self):
        image = bytes(range(256)) * 8               # every value, so also the ones a terminal would translate
                                                    # 터미널이 변환하는 값까지 포함해 모든 값을 쓴다
        self.assertEqual(self.talk(b'K', image), (0, image))

    def test_refused(self):
        self.assertEqual(self.talk(b'E\x21', bytes(1024))[0], 0x21)

    def test_program(self):
        """The command line, from arguments to exit code."""
        rom, port = pty.openpty()
        tty.setraw(port)                            # else the terminal echoes until the program has set it up
                                                    # 그렇지 않으면 프로그램이 터미널을 설정할 때까지 터미널이 입력을 그대로
                                                    # 되돌려 보낸다
        with tempfile.NamedTemporaryFile() as file:
            file.write(bytes(700))
            file.flush()
            program = subprocess.Popen([sys.executable, '-B', os.path.join(ROOT, 'scripts', 'send_image.py'), os.ttyname(port),
                                        file.name, '--timeout', '20'], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            try:
                blocks = 0
                while blocks < 2:                   # a question every 0.2 s until the program has opened the port
                                                    # 프로그램이 포트를 열 때까지 0.2 s마다 물음표를 보낸다
                    os.write(rom, b'?')
                    if select.select([rom], [], [], 0.2)[0]:
                        got = 0
                        while got < 512 and select.select([rom], [], [], 10)[0]:
                            got += len(os.read(rom, 512 - got))
                        self.assertEqual(got, 512)
                        blocks += 1
                os.write(rom, b'E\x18')
                output, _ = program.communicate(timeout=30)
            finally:
                program.kill()
                os.close(port)
                os.close(rom)
        self.assertEqual((program.returncode, output[:7]), (1, b'E 0x18:'))

    def test_silence(self):
        with self.assertRaisesRegex(TimeoutError, 'no byte from the ROM'):
            self.talk(b'', b'', 0.1)


class Alone(unittest.TestCase):
    def test_this_folder(self):
        self.assertEqual(check_alone.check_paths(ROOT), [])

    def test_planted(self):
        """Every kind of violation is found, and what looks similar is not."""
        other = 'kw-' + 'rtos'                      # in two parts: this file is checked as well
                                                    # 이 파일도 검사 대상이므로 두 부분으로 나눈다
        bad = [('lib/x.c', '#include "../' + '../other/x.h"', 'leaves'),
               ('scripts/x.py', "os.path.join(here, '..', '" + "..', 'x')", 'leaves'),
               ('CMakeLists.txt', 'include(..' + '/common.cmake)', 'leaves'),
               ('lib/x.c', '/* see /' + 'Users/me/x.h */', 'absolute'),
               ('cmake/x.cmake', 'set(CC /' + 'opt/gcc/bin/gcc)', 'absolute'),
               ('lib/x.c', '/* as in %s */' % other, 'another project'),
               ('doc/x.md', 'see %s/doc' % other, 'another project'),
               ('cmake/x.cmake', 'set(P $EN' + 'V{TOOLS})', 'environment')]
        good = [('lib/x.c', '#include "../soc/a.h"'), ('doc/x.md', 'it shares nothing with %s.' % other),
                ('scripts/x.py', "os.path.join(here, '..', 'x')"), ('lib/x.c', 'a = b/home/c;')]
        for path, line, *text in bad + good:
            with tempfile.TemporaryDirectory() as tmp:
                os.makedirs(os.path.join(tmp, os.path.dirname(path)), exist_ok=True)
                with open(os.path.join(tmp, path), 'w', encoding='utf-8') as f:
                    f.write('\n' + line + '\n')
                errors = check_alone.check_file(tmp, path)
                if text:
                    self.assertEqual(len(errors), 1, (line, errors))
                    self.assertIn(text[0], errors[0])
                else:
                    self.assertEqual(errors, [], line)

    def test_link(self):
        with tempfile.TemporaryDirectory() as tmp:
            os.symlink(os.path.dirname(tmp), os.path.join(tmp, 'out'))
            self.assertIn('symbolic link', check_alone.check_file(tmp, 'out')[0])


class RiscvDraft(unittest.TestCase):
    """The text of the draft: no RISC-V compiler is at hand. These cases replace neither assembling nor running it."""

    def test_trap_has_a_stack(self):
        """A trap may come before the reset code has set sp, and on a hart that never sets it: the way from every entry of
        rom_trap to rom_fault(), which is C, sets it again."""
        with open(os.path.join(ROOT, 'arch', 'riscv', 'kw_rv_start.S')) as f:
            text = re.sub(r'/\*.*?\*/|#[^\n]*', '', f.read(), flags=re.S)
        entry = re.search(r'rom_trap:\s*\.rept\s+32\s+j\s+(\w+)\s+\.endr', text)
        self.assertTrue(entry, 'rom_trap is not 32 jumps')
        self.assertRegex(text, r'\b%s:\s*li\s+sp,\s*KW_DT_DATA_RAM_BASE \+ KW_DT_DATA_RAM_SIZE\s+j\s+rom_fault\b' % entry[1])

    def test_no_global_pointer(self):
        """Nothing sets gp, so no code may be relative to it."""
        with tempfile.TemporaryDirectory() as tmp:
            script = os.path.join(tmp, 'flags.cmake')
            with open(script, 'w') as f:
                f.write('cmake_minimum_required(VERSION 3.21)\ninclude("%s/cmake/toolchain/riscv.cmake")\nmessage(STATUS "flags: ${KW_CPU_FLAGS}")\n' % ROOT)
            done = subprocess.run([os.environ.get('KW_CMAKE', 'cmake'), '-DKW_BOARD=ref_rv32', '-P', script], capture_output=True, text=True, timeout=600)
        self.assertEqual(done.returncode, 0, done.stderr)
        flags = re.search(r'flags: (.*)', done.stdout)[1].split(';')
        self.assertIn('-msmall-data-limit=0', flags)
        self.assertIn('-mno-relax', flags)
        with open(os.path.join(ROOT, 'CMakeLists.txt')) as f:
            self.assertRegex(f.read(), r'KW_ARCH STREQUAL "riscv"\)\s+target_link_options\(rom PRIVATE -Wl,--no-relax\)')


class Runner(unittest.TestCase):
    def test_time_out_takes_the_children(self):
        """A program that is stopped must not leave a process behind."""
        with tempfile.TemporaryDirectory() as tmp:
            note = os.path.join(tmp, 'pid')
            with self.assertRaisesRegex(runner.Failed, 'stopped after'):
                runner.run(['sh', '-c', 'sleep 60 & echo $! > pid; wait'], tmp, seconds=1)
            with open(note, encoding='ascii') as f:
                child = int(f.read())
            for _ in range(100):                    # the system may take a moment to remove it
                                                    # 시스템이 이를 제거하는 데 잠시 걸릴 수 있다
                try:
                    os.kill(child, 0)
                except ProcessLookupError:
                    return
                time.sleep(0.05)
            self.fail('the child still runs')

    def test_failure_shows_output(self):
        with self.assertRaisesRegex(runner.Failed, 'ended with 3:\nreason'):
            runner.run(['sh', '-c', 'echo reason; exit 3'], ROOT)

    def test_copy(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = os.path.join(tmp, 'root')
            for d in ('build', 'release', '.git', 'lib/build', 'lib/__pycache__'):
                os.makedirs(os.path.join(root, d))
            runner.copy_project(root, os.path.join(tmp, 'copy'))
            self.assertEqual(sorted(os.listdir(os.path.join(tmp, 'copy'))), ['lib'])
            self.assertEqual(os.listdir(os.path.join(tmp, 'copy', 'lib')), ['build'])


if __name__ == '__main__':
    if shutil.which('sh') is None:
        sys.exit('needs a POSIX system')
    unittest.main(verbosity=0)
