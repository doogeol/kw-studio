#!/usr/bin/env python3
"""kwtest: run one host test executable, one at a time on this machine, bounded in time, result checked.

  kwtest.py run --exe PATH --cores N [--timeout 150] [--hard-limit 600] [--expect fail|timeout]
                [--lock-timeout 1500] [--lock FILE]

Set KW_TEST_LOCK to one absolute file path in every terminal to keep the lock on a shared work volume.
An explicit --lock takes precedence. An unusable path stops the test without switching lock files.

The host tests depend on timing: two of them must never run at the same time, whichever build tree, terminal or
agent starts them.  The wrapper holds an exclusive flock() on one file per user.  The test process inherits the
lock, so a wrapper that is killed does not free it while its test still runs.  A failed test is never repeated.

--timeout counts only time in which the test did run: it is added up in steps of half a second, at most 2 s per
step, and not while the test is stopped (SIGSTOP) nor for a step in which it used no CPU time.  A job that is stopped
or starved from outside or a sleeping computer does not use it up.  A test whose threads all sleep for ever uses no
CPU time either: --hard-limit (default: 4 times --timeout) counts every step, at most 2 s each, but none while the test
is stopped.  At either limit the whole process group of the test is killed.

--expect is for a negative control, a test with a planted defect.  fail: PASS only if the test ends by itself with a
failed check; a crash, a time-out and a pass are failures of the control.  timeout: PASS only if the test reaches a
limit, one of the two above or the one of tests/harness/kw_test.c.

Exit status: 0 pass, 1 the test failed, 2 it was not run (no lock in time, no executable).
"""
import argparse
import ctypes
import fcntl
import os
import re
import select
import signal
import subprocess
import sys
import tempfile
import time

STEP, STEP_LIMIT = 0.5, 2.0             # seconds: length of a waiting step, and what one step counts at most
                                        # 한 번 대기하는 시간과 한 번에 계산에 넣는 최대 시간(초)
HARD_LIMIT = 4                          # times the limit of a test
                                        # 테스트 제한 시간에 곱할 배수
SUMMARY = re.compile(r'^(\d+) cores, (\d+) checks, (\d+) failures$')
OWN_LIMIT = re.compile(r'^TIMEOUT: no end after \d+ s$')     # last line of a test that the harness has ended
                                                             # 테스트 도구가 종료한 테스트의 마지막 줄


def default_lock():
    if 'KW_TEST_LOCK' in os.environ:
        return os.environ['KW_TEST_LOCK']
    # /tmp, not $TMPDIR: two terminals with different settings must meet at the same file
    # 설정이 다른 두 터미널도 같은 파일을 써야 하므로 $TMPDIR 대신 /tmp를 쓴다.
    folder = '/tmp' if os.path.isdir('/tmp') else tempfile.gettempdir()
    return os.path.join(folder, f'kw-rtos-host-test-{os.getuid()}.lock')


def take_lock(path, limit):
    """The open, locked file (or None) and the seconds waited."""
    start, told = time.monotonic(), False
    while True:
        f = open(path, 'a+')
        try:
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            f.seek(0)
            holder = f.read().strip() or 'unknown'
            f.close()
            if not told:
                print(f'kwtest: waiting for the host test lock {path} (held by {holder})', flush=True)
                told = True
            if time.monotonic() - start > limit:
                return None, time.monotonic() - start
            time.sleep(0.2)
            continue
        try:                                    # the file may have been replaced while we waited
                                                # 기다리는 사이 파일이 교체됐을 수 있다.
            same = os.fstat(f.fileno()).st_ino == os.stat(path).st_ino
        except FileNotFoundError:
            same = False
        if same:
            return f, time.monotonic() - start
        f.close()


def judge(status, output, cores, expect=None, killed=''):
    """The problems of a finished run, and its summary line.  Without `expect`: exit status 0, summary with the
    expected cores, checks > 0, no failure.  `killed`: at which limit, if it did not end by itself."""
    lines = [line for line in output.split('\n') if line.strip()]
    problems = [killed] if killed else [] if status == 0 else [f'exit status {status}']
    m = SUMMARY.match(lines[-1]) if lines else None
    if expect:
        summary = lines[-1] if m else 'no summary'
        late = killed or (lines and OWN_LIMIT.match(lines[-1]) and lines[-1])
        if expect == 'timeout':
            return [] if late else [f'a time-out was expected, but the test ended with status {status}'], late or summary
        if late:
            return [f'a failed check was expected, but: {late}'], summary
        if status == 0:
            return ['a failed check was expected, but the test passed'], summary
        if status < 0 or not m or int(m.group(3)) == 0:
            return [f'a failed check was expected, but the test ended with status {status} and reported none'], summary
        if int(m.group(1)) != cores:
            return [f'built for {m.group(1)} cores, registered for {cores}'], summary
        return [], summary
    if not m:
        problems.append('the last line is not "N cores, C checks, F failures"')
    else:
        if int(m.group(1)) != cores:
            problems.append(f'built for {m.group(1)} cores, registered for {cores}')
        if int(m.group(2)) == 0:
            problems.append('no check was executed')
        if int(m.group(3)) != 0:
            problems.append(f'{m.group(3)} failed checks')
    failed = [line.split()[0] for line in lines if line.endswith('FAILED')]
    if failed:
        problems.append('failed tests: ' + ' '.join(failed))
    return problems, lines[-1] if m else 'no summary'


def kill_group(pid):
    """The test is the leader of its own process group: what it started ends with it."""
    try:
        os.killpg(pid, signal.SIGKILL)
    except (ProcessLookupError, PermissionError):       # macOS reports a group of zombies as EPERM
                                                        # macOS에서는 좀비 프로세스 그룹에 EPERM을 반환한다.
        pass


def cpu_clock(pid):
    """A number that grows whenever the process uses CPU time; None if this system does not tell."""
    if sys.platform == 'darwin':
        info = (ctypes.c_uint64 * 64)()         # struct rusage_info_v0: 16 bytes of UUID, user time, system time, ...
                                                # struct rusage_info_v0의 필드는 16바이트 UUID, 사용자 시간, 시스템 시간 등이다.
        if ctypes.CDLL(None).proc_pid_rusage(pid, 0, ctypes.byref(info)) == 0:
            return info[2] + info[3]
        return None
    try:
        with open(f'/proc/{pid}/stat', encoding='utf-8', errors='replace') as f:
            fields = f.read().rpartition(')')[2].split()        # the name in front may hold blanks
                                                                # 맨 앞 이름에는 공백이 있을 수 있다.
        return int(fields[11]) + int(fields[12])                # utime, stime
                                                                # 사용자 시간(utime)과 시스템 시간(stime)
    except (OSError, IndexError, ValueError):
        return None


def execute(exe, lock, limit, hard_limit):
    """Runs the test.  Returns its exit status, output, CPU seconds and, if it was killed, a text that says why."""
    child = subprocess.Popen([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, pass_fds=(lock.fileno(),),
                             start_new_session=True)
    pipe, output, reading = child.stdout.fileno(), [], True
    counted, passed, stopped, killed, ended, before = 0.0, 0.0, False, '', None, time.monotonic()
    clock = cpu_clock(child.pid)
    try:
        while True:
            # Exit and EOF can arrive in either order. After wait4 has reaped the child, only drain its output.
            # 종료 상태와 출력의 끝은 어느 쪽이든 먼저 도착할 수 있다. 자식을 회수한 뒤에는 남은 출력만 읽는다.
            if ended is None:
                pid, status, usage = os.wait4(child.pid, os.WNOHANG | os.WUNTRACED | os.WCONTINUED)
                if pid and (os.WIFSTOPPED(status) or os.WIFCONTINUED(status)):
                    stopped = os.WIFSTOPPED(status)
                    continue
                if pid:
                    child.returncode, cpu = os.waitstatus_to_exitcode(status), usage.ru_utime + usage.ru_stime
                    ended = time.monotonic()
            # the end of the test closes the pipe, which ends the waiting step at once
            # 테스트가 끝나면 파이프가 닫혀 대기도 즉시 끝난다.
            wait = 0.05 if ended is not None or not reading else STEP
            if not reading and ended is None:
                time.sleep(wait)
            elif reading and select.select([pipe], [], [], wait)[0]:
                data = os.read(pipe, 65536)
                output.append(data)
                reading = bool(data)
            elif ended is not None:                     # a process that the test left behind holds the pipe
                                                        # 테스트가 남긴 프로세스가 파이프를 열어 두고 있다.
                kill_group(child.pid)
                reading = False
            if ended is not None and not reading:
                return child.returncode, b''.join(output).decode('utf-8', 'replace'), cpu, killed
            now = time.monotonic()
            if ended is not None or killed or now - before < STEP:          # output ends a waiting step early: not a step yet
                                                                # 출력이 들어오면 대기가 일찍 끝난다. 아직 한 단계로 세지 않는다.
                continue
            last, clock, step, before = clock, cpu_clock(child.pid), min(now - before, STEP_LIMIT), now
            if not stopped:
                passed += step
                counted += step if clock is None or clock != last else 0.0
            if counted >= limit:
                killed = f'no end after {limit:.0f} s (killed)'
            elif passed >= hard_limit:
                killed = f'no end after {hard_limit:.0f} s, of which it used CPU time in {counted:.0f} s (killed at the hard limit)'
            if killed:
                kill_group(child.pid)
    finally:
        if child.returncode is None:                    # interrupted or an error of this script
                                                        # 실행이 중단됐거나 이 스크립트에서 오류가 났다.
            kill_group(child.pid)
            child.wait()
        child.stdout.close()


def run(a):
    name = os.path.basename(a.exe)
    if not os.path.isfile(a.exe) or not os.access(a.exe, os.X_OK):
        print(f'kwtest: NOT RUN {name}: {a.exe} is not an executable file: build it first')
        return 2
    try:
        lock, waited = take_lock(a.lock, a.lock_timeout)
    except OSError as e:
        print(f'kwtest: NOT RUN {name}: cannot lock {a.lock} ({e.strerror}): choose another file with --lock')
        return 2
    if lock is None:
        print(f'kwtest: NOT RUN {name}: no host test lock after {waited:.0f} s: another test holds {a.lock}')
        return 2
    lock.seek(0)
    lock.truncate()
    lock.write(f'pid {os.getpid()} running {name}\n')
    lock.flush()
    load, start = os.getloadavg()[0], time.monotonic()
    try:
        status, output, cpu, killed = execute(a.exe, lock, a.timeout, a.hard_limit or HARD_LIMIT * a.timeout)
    except OSError as e:
        print(f'kwtest: NOT RUN {name}: {a.exe}: {e.strerror}: build it for this computer')
        return 2
    finally:
        lock.close()                            # the last descriptor: the child is gone
                                                # 마지막 디스크립터다. 자식 프로세스가 종료됐다.
    ran = time.monotonic() - start
    sys.stdout.write(output)
    problems, summary = judge(status, output, a.cores, a.expect, killed)
    expected = f' (expected: {a.expect})' if a.expect else ''
    print(f'kwtest: {"FAIL" if problems else "PASS"} {name}{expected}: {summary}; ran {ran:.1f} s, used {cpu:.1f} s of CPU, '
          f'waited {waited:.1f} s for the lock, load {load:.1f} -> {os.getloadavg()[0]:.1f}')
    for problem in problems:
        print(f'kwtest:   {problem}')
    return 1 if problems else 0


def seconds(text):
    value = float(text)
    if not 0 < value < 1e9:
        raise ValueError(text)
    return value


def end(number, _):
    """Ends like an exception, so that the test does not outlive a wrapper that is asked to stop."""
    sys.exit(128 + number)


def main():
    p = argparse.ArgumentParser(prog='kwtest.py', description=__doc__.split('\n')[0])
    s = p.add_subparsers(dest='cmd', required=True).add_parser('run')
    s.add_argument('--exe', required=True)
    s.add_argument('--cores', type=int, required=True)
    s.add_argument('--timeout', type=seconds, default=150.0)
    s.add_argument('--hard-limit', type=seconds)
    s.add_argument('--expect', choices=('fail', 'timeout'))
    s.add_argument('--lock-timeout', type=seconds, default=1500.0)
    s.add_argument('--lock', help='override the shared KW_TEST_LOCK file')
    a = p.parse_args()
    if a.lock is None:
        a.lock = default_lock()
        # A relative path would give tests in different working directories separate locks.
        # 상대 경로를 쓰면 작업 디렉터리마다 잠금 파일이 달라진다.
        if not os.path.isabs(a.lock):
            s.error('KW_TEST_LOCK must be an absolute path')
    for number in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
        if signal.getsignal(number) != signal.SIG_IGN:          # nohup stays in force
                                                                # nohup의 효과는 유지된다.
            signal.signal(number, end)
    sys.stdout.reconfigure(errors='replace')
    return run(a)


if __name__ == '__main__':
    sys.exit(main())
