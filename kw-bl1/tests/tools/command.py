"""Runs a program for a test.  One that takes too long is ended together with everything it has started."""
import os
import signal
import subprocess

SECONDS = 1800                          # wall clock, so far above what a step needs: the machine may be busy with other work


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
