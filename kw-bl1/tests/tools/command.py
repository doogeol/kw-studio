"""Runs a program for a test.  One that takes too long is ended together with everything it has started."""
import os
import signal
import subprocess

SECONDS = 1800                          # wall clock, so far above what a step needs: the machine may be busy with other work
                                        # 머신이 다른 작업으로 바쁠 수 있고 실제 경과 시간을 재므로 한 단계에 필요한 시간보다 훨씬
                                        # 길게 잡는다.


def run(command, **more):
    """(exit code, output) of a list of arguments; more: for subprocess.Popen()."""
    more = dict({'stderr': subprocess.STDOUT, 'errors': 'replace'}, **more)
    p = subprocess.Popen(command, stdout=subprocess.PIPE, text=True, start_new_session=True, **more)
    try:
        output = p.communicate(timeout=SECONDS)[0]
    except BaseException:
        os.killpg(p.pid, signal.SIGKILL)
        p.wait()
        raise
    return p.returncode, output
