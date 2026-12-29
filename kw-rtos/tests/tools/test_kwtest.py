import argparse
import contextlib
import io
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

    def test_shared_lock_path(self):
        with mock.patch.dict(os.environ, KW_TEST_LOCK=self.path('shared lock')):
            self.assertEqual(kwtest.default_lock(), self.path('shared lock'))
            exe = self.fake('t', GOOD)
            args = ('run', '--exe', exe, '--cores', '4')
            self.expect(self.run_tool('kwtest.py', *args), 0, 'PASS')
            self.assertTrue(os.path.isfile(self.path('shared lock')))
            os.environ['KW_TEST_LOCK'] = self.path('missing/lock')
            self.expect(self.run_tool('kwtest.py', *args), 2, 'cannot lock .*missing/lock')
            os.environ['KW_TEST_LOCK'] = 'relative.lock'
            self.expect(self.run_tool('kwtest.py', *args), 2, 'KW_TEST_LOCK must be an absolute path')
            self.expect(self.go(exe), 0, 'PASS')
            self.assertTrue(os.path.isfile(self.path('lock')))
            del os.environ['KW_TEST_LOCK']
            if os.path.isdir('/tmp'):
                self.assertEqual(kwtest.default_lock(), f'/tmp/kw-rtos-host-test-{os.getuid()}.lock')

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
            # 파이프 용량보다 많다.

    BUSY = 'end = time.time() + 30\nwhile time.time() < end: pass\n'

    def test_timeout(self):
        start = time.time()
        self.expect(self.go(self.fake('slow', GOOD, more=self.BUSY), '--timeout', '1', '--hard-limit', '25'), 1, r'no end after 1 s \(killed\)')
        self.assertLess(time.time() - start, 20)

    def execute(self, exe, *limits, clock=None):
        """kwtest.execute() with a stand-in for the CPU clock of the test."""
        with open(self.path('lock'), 'a+') as lock, mock.patch.object(kwtest, 'cpu_clock', clock or kwtest.cpu_clock):
            status, output, _, killed = kwtest.execute(exe, lock, *limits)
        self.assertEqual((status, output), (-signal.SIGKILL, '') if killed else (0, GOOD))
        return killed

    def test_exit_before_pipe_drain(self):
        """A fast test can exit before its output is read. Collect the status once, then drain the pipe."""
        wait4 = os.wait4
        for result in (0, 7):
            with self.subTest(result=result):
                # The output fits in the pipe. Wait for exit first, as if the supervisor were paused.
                # 출력이 파이프에 들어간 상태로 감독 프로세스가 늦게 깨어나도록 종료부터 기다린다.
                exe = self.fake('fast', GOOD, status=result)
                with open(self.path('lock'), 'a+') as lock, mock.patch.object(
                        os, 'wait4', side_effect=lambda pid, flags: wait4(pid, 0)) as wait:
                    status, output, cpu, killed = kwtest.execute(exe, lock, 5.0, 20.0)
                self.assertEqual((status, output, killed), (result, GOOD, ''))
                self.assertGreaterEqual(cpu, 0)
                wait.assert_called_once()

    def test_time_without_the_processor(self):
        """A step in which the test got no CPU time does not count against --timeout, only against the hard limit."""
        ticks = iter(range(1000))
        for clock, seconds, limits, killed in (
                (lambda pid: 7, 2.5, (1.0, 60.0), ''),
                (lambda pid: next(ticks), 60, (1.0, 60.0), 'no end after 1 s (killed)'),
                (lambda pid: None, 60, (1.0, 60.0), 'no end after 1 s (killed)'),               # not known: every step counts
                    # 알 수 없으므로 모든 단계를 센다.
                (lambda pid: 7, 60, (1.0, 2.0), 'no end after 2 s, of which it used CPU time in 0 s (killed at the hard limit)')):
            with self.subTest(limits=limits, killed=killed):
                self.assertEqual(self.execute(self.fake('t', GOOD, seconds=seconds), *limits, clock=clock), killed)

    def test_hard_limit(self):
        r = self.go(self.fake('dead', GOOD, seconds=60), '--timeout', '30', '--hard-limit', '2')
        self.expect(r, 1, r'no end after 2 s, of which it used CPU time in [012] s \(killed at the hard limit\)')
        self.expect(self.go(self.fake('t', GOOD), '--hard-limit', '0'), 2, '--hard-limit')
        for given, hard in ((None, 40.0), (7.0, 7.0)):
            args = argparse.Namespace(exe=self.fake('t'), cores=4, timeout=10.0, hard_limit=given, expect=None,
                                      lock=self.path('lock'), lock_timeout=5.0)
            with mock.patch.object(kwtest, 'execute', return_value=(0, GOOD, 0.0, '')) as run, contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(kwtest.run(args), 0)
            self.assertEqual(run.call_args.args[2:], (10.0, hard))

    def test_cpu_clock(self):
        before, end = kwtest.cpu_clock(os.getpid()), time.process_time() + 0.1
        while time.process_time() < end:
            pass
        self.assertGreater(kwtest.cpu_clock(os.getpid()), before)
        child = subprocess.Popen(['sleep', '60'])
        self.addCleanup(child.wait)
        self.addCleanup(child.kill)
        for _ in range(100):                                    # it stands still when the program has started
                                                                # 프로그램이 시작되면 멈춰 있다.
            last = kwtest.cpu_clock(child.pid)
            time.sleep(0.2)
            if kwtest.cpu_clock(child.pid) == last:
                break
        else:
            self.fail('the clock of a sleeping process moves')
        self.assertIsNotNone(last)

    def test_expected_failure(self):
        failed = GOOD.replace('ok', 'FAILED').replace('0 failures', '3 failures')
        for text, status, code, message in (
                (failed, 1, 0, r'PASS t \(expected: fail\): 4 cores, 12 checks, 3 failures; ran'),
                (GOOD, 0, 1, 'but the test passed'), (failed, 0, 1, 'but the test passed'), (GOOD, 1, 1, 'with status 1 and reported none'),
                ('  FAIL a.c:1: x\n', 1, 1, 'reported none'), ('', 1, 1, 'reported none'),
                (failed.replace('4 cores', '2 cores'), 1, 1, 'built for 2 cores'),
                ('  FAIL a.c:1: x\n\nTIMEOUT: no end after 120 s\n', 1, 1, 'but: TIMEOUT: no end after 120 s')):
            with self.subTest(text, status=status):
                self.expect(self.go(self.fake('t', text, status), '--expect', 'fail'), code, message)
        crash = 'sys.stdout.write(%r)\nsys.stdout.flush()\nimport os, signal\nos.kill(os.getpid(), signal.SIGKILL)\n' % failed
        self.expect(self.go(self.fake('t', more=crash), '--expect', 'fail'), 1, 'with status -9')
        self.expect(self.go(self.fake('t', failed, 1, more=self.BUSY), '--expect', 'fail', '--timeout', '1'), 1, r'but: no end after 1 s \(killed\)')
        self.expect(self.go(self.path('missing'), '--expect', 'fail'), 2, 'NOT RUN')
        self.expect(self.go(self.fake('t', GOOD), '--expect', 'crash'), 2, 'invalid choice')

    def test_expected_timeout(self):
        for more in (self.BUSY, 'time.sleep(60)\n'):                # the second one reaches the hard limit
            # 두 번째는 절대 한도에 도달한다.
            self.expect(self.go(self.fake('t', GOOD, more=more), '--expect', 'timeout', '--timeout', '1'), 0,
                        r'PASS t \(expected: timeout\): no end after [14] s')
        self.expect(self.go(self.fake('t', '\nTIMEOUT: no end after 120 s\n', 1), '--expect', 'timeout'), 0, 'PASS t .*: TIMEOUT: no end after 120 s; ran')
        for text, status in ((GOOD, 0), (GOOD.replace('0 failures', '3 failures'), 1), ('', 1)):
            self.expect(self.go(self.fake('t', text, status), '--expect', 'timeout'), 1, f'the test ended with status {status}')

    def test_timeout_ends_the_process_group(self):
        """A process that the test started must not live on: it would hold the lock."""
        more = 'import subprocess\nchild = subprocess.Popen(["sleep", "60"])\nopen(%r, "w").write(str(child.pid))\n' % self.path('pid')
        self.expect(self.go(self.fake('slow', GOOD, more=more + self.BUSY), '--timeout', '1'), 1, 'killed')
        with open(self.path('pid')) as f:
            pid = int(f.read())
        for _ in range(100):                                    # init collects it
                                                                # init이 회수한다.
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
        # 모의 프로그램은 한 번에 최대 0.05초씩 자신의 실행 시간을 센다. 정지된 동안에는 끝날 수 없다.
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
                                                    # 감독 프로세스가 자신이 멈추지 않은 작업도 재개할 수 있어 여러 번 반복한다.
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
            exe = self.fake('t', GOOD, more=self.BUSY.replace('30', str(seconds)))
            calls.clear()
            with open(self.path('lock'), 'a+') as lock, mock.patch.object(kwtest.time, 'monotonic', clock):
                status, output, _, why = kwtest.execute(exe, lock, 4.0, 1000.0)
            self.assertEqual((bool(why), status, output), (killed, -signal.SIGKILL if killed else 0, '' if killed else GOOD))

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
