"""kw-rom: runs the programs that freeze.py and check_alone.py need (cmake, compiler, ctest) so that none of them outlives
its time: each gets a process group of its own, and the whole group is killed at a time-out or when Python is stopped.
The limits are wall clock and only there for a program that hangs: a busy or paused computer must not make a test fail, so
they are far above the seconds that the commands take."""
import os
import shutil
import signal
import subprocess
import sys

JOBS = 2                                # never more than two processes at a time
                                        # 동시에 실행하는 프로세스는 최대 두 개


class Failed(Exception):
    """A command did not succeed; the text holds the command and the end of its output."""


def run(command, cwd, seconds=1800, env=None):
    """Output of the command (standard output and error together); Failed when it fails or takes too long."""
    try:
        process = subprocess.Popen(command, cwd=cwd, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, text=True, errors='replace', start_new_session=True)
    except OSError as error:
        raise Failed('%s: %s' % (command[0], error)) from None
    try:
        output, _ = process.communicate(timeout=seconds)
    except BaseException as error:              # time-out, Ctrl-C, SIGTERM (see stop_on_sigterm)
                                                # 시간 초과, Ctrl-C, SIGTERM 처리(stop_on_sigterm 참고)
        os.killpg(process.pid, signal.SIGKILL)
        process.communicate()
        if isinstance(error, subprocess.TimeoutExpired):
            raise Failed('%s\nstopped after %d s' % (' '.join(command), seconds)) from None
        raise
    if process.returncode:
        end = '\n'.join(output.splitlines()[-40:])
        raise Failed('%s\nended with %d:\n%s' % (' '.join(command), process.returncode, end))
    return output


def stop_on_sigterm():
    """SIGTERM ends this program like Ctrl-C, so that run() can take its children with it."""
    signal.signal(signal.SIGTERM, lambda number, frame: sys.exit('stopped by a signal'))


def copy_project(root, destination):
    """The folder without what is made in it: build directories, frozen ROMs, git data, caches."""
    def ignore(folder, names):
        top = os.path.samefile(folder, root)
        made = ('.git', '__pycache__') + (('build', 'release') if top else ())
        return [n for n in names if n in made or n.endswith('.pyc')]
    shutil.copytree(root, destination, ignore=ignore, symlinks=True)
