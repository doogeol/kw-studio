#!/usr/bin/env python3
"""kwtest: run one host test executable, one at a time on this machine, bounded in time, result checked.

  kwtest.py run --exe PATH --cores N [--timeout 150] [--lock-timeout 1500] [--lock FILE]

The host tests depend on timing: two of them must never run at the same time, whichever build tree, terminal or
agent starts them.  The wrapper holds an exclusive flock() on one file per user.  The test process inherits the
lock, so a wrapper that is killed does not free it while its test still runs.  A failed test is never repeated.

--timeout counts only time in which the test could run: it is added up in steps of half a second, at most 2 s per
step, and not while the test is stopped (SIGSTOP).  A job that is stopped from outside or a sleeping computer does
not use it up; a deadlock does, although it needs no CPU time.  At the limit the whole process group of the test is
killed.  Exit status: 0 pass, 1 the test failed, 2 it was not run (no lock in time, no executable).
"""
import argparse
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
SUMMARY = re.compile(r'^(\d+) cores, (\d+) checks, (\d+) failures$')


def default_lock():
    # /tmp, not $TMPDIR: two terminals with different settings must meet at the same file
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
            same = os.fstat(f.fileno()).st_ino == os.stat(path).st_ino
        except FileNotFoundError:
            same = False
        if same:
            return f, time.monotonic() - start
        f.close()


def judge(status, output, cores):
    """The problems of a finished run: exit status 0, summary with the expected cores, checks > 0, no failure."""
    lines = [line for line in output.split('\n') if line.strip()]
    problems = [] if status == 0 else [f'exit status {status}']
    m = SUMMARY.match(lines[-1]) if lines else None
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
        pass


def execute(exe, lock, limit):
    """Runs the test.  Returns its exit status, output, CPU seconds and whether it was killed at the limit."""
    child = subprocess.Popen([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, pass_fds=(lock.fileno(),),
                             start_new_session=True)
    pipe, output, reading = child.stdout.fileno(), [], True
    counted, stopped, late, ended, before = 0.0, False, False, None, time.monotonic()
    try:
        while True:
            pid, status, usage = os.wait4(child.pid, os.WNOHANG | os.WUNTRACED | os.WCONTINUED)
            if pid and (os.WIFSTOPPED(status) or os.WIFCONTINUED(status)):
                stopped = os.WIFSTOPPED(status)
                continue
            if pid:
                child.returncode, cpu = os.waitstatus_to_exitcode(status), usage.ru_utime + usage.ru_stime
                ended = time.monotonic()
            # the end of the test closes the pipe, which ends the waiting step at once
            wait = 0.05 if ended or not reading else STEP
            if not reading and not ended:
                time.sleep(wait)
            elif reading and select.select([pipe], [], [], wait)[0]:
                data = os.read(pipe, 65536)
                output.append(data)
                reading = bool(data)
            elif ended:                                 # a process that the test left behind holds the pipe
                kill_group(child.pid)
                reading = False
            if ended and not reading:
                return child.returncode, b''.join(output).decode('utf-8', 'replace'), cpu, late
            now = time.monotonic()
            counted += 0.0 if stopped else min(now - before, STEP_LIMIT)
            before = now
            if counted >= limit and not late:
                late = True
                kill_group(child.pid)
    finally:
        if child.returncode is None:                    # interrupted or an error of this script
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
        status, output, cpu, late = execute(a.exe, lock, a.timeout)
    except OSError as e:
        print(f'kwtest: NOT RUN {name}: {a.exe}: {e.strerror}: build it for this computer')
        return 2
    finally:
        lock.close()                            # the last descriptor: the child is gone
    ran = time.monotonic() - start
    sys.stdout.write(output)
    problems, summary = judge(status, output, a.cores)
    if late:
        problems[:1] = [f'no end after {a.timeout:.0f} s (killed)']
    print(f'kwtest: {"FAIL" if problems else "PASS"} {name}: {summary}; ran {ran:.1f} s, used {cpu:.1f} s of CPU, '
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
    s.add_argument('--lock-timeout', type=seconds, default=1500.0)
    s.add_argument('--lock', default=default_lock())
    a = p.parse_args()
    for number in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
        if signal.getsignal(number) != signal.SIG_IGN:          # nohup stays in force
            signal.signal(number, end)
    sys.stdout.reconfigure(errors='replace')
    return run(a)


if __name__ == '__main__':
    sys.exit(main())
