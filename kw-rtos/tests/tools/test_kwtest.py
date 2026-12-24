import contextlib
import os
import re
import signal
import subprocess
import sys
import time
import unittest
from unittest import mock

from tooltest import SCRIPTS, ToolTest
import kwtest

GOOD = 'test_a                      ok\n\n4 cores, 12 checks, 0 failures\n'


class Wrapper(ToolTest):
    def fake(self, name, text='', status=0, seconds=0.0, more=''):
        """An executable that logs its start and end, sleeps, prints and exits."""
        code = (f'#!{sys.executable}\nimport sys, time\nlog = open({self.path("log")!r}, "a")\n'
                f'log.write(f"{{time.time()}} start {name}\\n"); log.flush()\n{more}time.sleep({seconds})\n'
                f'log.write(f"{{time.time()}} end {name}\\n"); log.flush()\nsys.stdout.write({text!r})\nsys.exit({status})\n')
        path = self.write(name, code)
        os.chmod(path, 0o755)
        return path

    def command(self, exe, *args):
        return [sys.executable, '-B', os.path.join(SCRIPTS, 'kwtest.py'), 'run', '--exe', exe, '--cores', '4', '--lock', self.path('lock'), *args]

    def go(self, exe, *args):
        return subprocess.run(self.command(exe, *args), capture_output=True, text=True)

    def test_verdicts(self):
        for text, status, code, message in (
                (GOOD, 0, 0, 'PASS'), (GOOD, 1, 1, 'exit status 1'), ('test_a ok\n', 0, 1, 'last line is not'), ('', 0, 1, 'last line is not'),
                (GOOD.replace('4 cores', '2 cores'), 0, 1, 'built for 2 cores'), (GOOD.replace('12 checks', '0 checks'), 0, 1, 'no check was executed'),
                (GOOD.replace('0 failures', '3 failures'), 0, 1, '3 failed checks'), (GOOD.replace('ok', 'FAILED'), 0, 1, 'failed tests: test_a'),
                (GOOD, -6, 1, 'exit status')):
            self.expect(self.go(self.fake('t', text, status if status >= 0 else 134)), code, message)
        self.expect(self.go(self.path('missing')), 2, 'NOT RUN')
        self.expect(self.go(self.dir.name), 2, 'NOT RUN')
        os.chmod(self.write('text', b'\x7fELF no program'), 0o755)
        self.expect(self.go(self.path('text')), 2, 'NOT RUN text: ')
        self.expect(self.go(self.fake('t', GOOD), '--lock', self.path('no/lock')), 2, 'cannot lock .*no/lock')
        self.expect(self.go(self.fake('t', GOOD), '--timeout', '0'), 2, '--timeout')

    def test_line_of_a_run(self):
        busy = self.fake('busy', GOOD, more='end = time.process_time() + 0.3\nwhile time.process_time() < end: pass\n')
        r = self.go(busy)
        self.expect(r, 0, r'kwtest: PASS busy: 4 cores, 12 checks, 0 failures; ran \d+\.\d s, used \d+\.\d s of CPU, '
                          r'waited 0\.\d s for the lock, load \d+\.\d -> \d+\.\d$')
        self.assertGreaterEqual(float(re.search(r'used (\S+) s', r.stdout).group(1)), 0.3)
        self.expect(self.go(self.fake('large', 'x' * 300000 + '\n' + GOOD)), 0)         # more than a pipe holds

    def test_timeout(self):
        start = time.time()
        self.expect(self.go(self.fake('slow', GOOD, seconds=30), '--timeout', '1'), 1, r'no end after 1 s \(killed\)')
        self.assertLess(time.time() - start, 5)

    def test_timeout_ends_the_process_group(self):
        """A process that the test started must not live on: it would hold the lock."""
        more = 'import subprocess\nchild = subprocess.Popen(["sleep", "60"])\nopen(%r, "w").write(str(child.pid))\n' % self.path('pid')
        self.expect(self.go(self.fake('slow', GOOD, seconds=30, more=more), '--timeout', '1'), 1, 'killed')
        with open(self.path('pid')) as f:
            pid = int(f.read())
        for _ in range(100):                                    # init collects it
            try:
                os.kill(pid, 0)
            except ProcessLookupError:
                return
            time.sleep(0.05)
        self.fail('the child of the test is still there')

    def test_end_with_a_process_left_behind(self):
        """It holds the pipe: the run ends with the test, not with what it started."""
        start = time.time()
        more = 'import subprocess\nsubprocess.Popen(["sleep", "20"])\n'
        self.expect(self.go(self.fake('t', GOOD, more=more)), 0)
        self.assertLess(time.time() - start, 5)

    def test_terminated_wrapper_ends_its_test(self):
        first = subprocess.Popen(self.command(self.fake('t1', GOOD, seconds=20)), stdout=subprocess.DEVNULL)
        self.wait_for_start()
        first.terminate()
        self.assertEqual(first.wait(), 128 + signal.SIGTERM)
        self.expect(self.go(self.fake('t2', GOOD), '--lock-timeout', '3'), 0)

    def test_stopped_longer_than_the_limit(self):
        """A supervisor stops one busy process, here the test: that time is not counted."""
        # the fake counts its own running time, at most 0.05 s per turn: it cannot finish while it is stopped
        more = (f'import os\nopen({self.path("pid")!r}, "w").write(str(os.getpid()))\ndone, before = 0.0, time.monotonic()\n'
                'while done < 1.0:\n    time.sleep(0.01)\n    now = time.monotonic()\n    done += min(now - before, 0.05)\n    before = now\n')
        limit = 5.0
        run = subprocess.Popen(self.command(self.fake('t', GOOD, more=more), '--timeout', str(limit)), stdout=subprocess.PIPE, text=True)
        while not os.path.exists(self.path('pid')) or not os.path.getsize(self.path('pid')):
            time.sleep(0.01)
        with open(self.path('pid')) as f:
            pid = int(f.read())
        end = time.monotonic() + limit + 1
        while time.monotonic() < end and run.poll() is None:
            with contextlib.suppress(ProcessLookupError):
                os.kill(pid, signal.SIGSTOP)        # again and again: a supervisor may continue what it did not stop
            time.sleep(0.05)
        with contextlib.suppress(ProcessLookupError):
            os.kill(pid, signal.SIGCONT)
        output, _ = run.communicate()
        self.assertEqual(run.returncode, 0, output)
        self.assertGreater(float(re.search(r'ran (\S+) s', output).group(1)), limit, output)

    def test_everything_stopped_longer_than_the_limit(self):
        """A sleeping computer, or wrapper and test stopped together: the clock jumps, which counts as one step of 2 s."""
        real, calls = time.monotonic, []

        def clock():
            calls.append(1)
            return real() + (1000.0 if len(calls) > 2 else 0.0)

        for seconds, killed in ((0.5, False), (30, True)):
            exe = self.fake('t', GOOD, seconds=seconds)
            calls.clear()
            with open(self.path('lock'), 'a+') as lock, mock.patch.object(kwtest.time, 'monotonic', clock):
                status, output, _, late = kwtest.execute(exe, lock, 4.0)
            self.assertEqual((late, status, output), (killed, -signal.SIGKILL if killed else 0, '' if killed else GOOD))

    def wait_for_start(self):
        while not os.path.exists(self.path('log')):
            time.sleep(0.05)

    def overlap(self):
        with open(self.path('log')) as f:
            open_now, worst = 0, 0
            for line in sorted(f):
                open_now += 1 if ' start ' in line else -1
                worst = max(worst, open_now)
        return worst

    def test_mutual_exclusion(self):
        runs = [subprocess.Popen(self.command(self.fake(f't{i}', GOOD, seconds=0.4)), stdout=subprocess.DEVNULL) for i in range(3)]
        self.assertEqual([r.wait() for r in runs], [0, 0, 0])
        self.assertEqual(self.overlap(), 1)

    def test_killed_wrapper_keeps_the_lock_while_its_test_runs(self):
        first = subprocess.Popen(self.command(self.fake('t1', GOOD, seconds=2)), stdout=subprocess.DEVNULL)
        self.wait_for_start()
        first.send_signal(signal.SIGKILL)
        first.wait()
        self.expect(self.go(self.fake('t2', GOOD)), 0, 'waiting for the host test lock')
        self.assertEqual(self.overlap(), 1)

    def test_lock_timeout_and_replaced_file(self):
        first = subprocess.Popen(self.command(self.fake('t1', GOOD, seconds=3)), stdout=subprocess.DEVNULL)
        self.wait_for_start()
        self.expect(self.go(self.fake('t2', GOOD), '--lock-timeout', '0.5'), 2, 'no host test lock after')
        first.wait()


if __name__ == '__main__':
    unittest.main()
