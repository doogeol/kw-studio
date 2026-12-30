"""Where a command of scripts/kw works (Context) and how it runs programs: printed first, never through a shell,
in a process group that ends as a whole at a time limit or at Ctrl-C."""
import contextlib
import os
import re
import shlex
import shutil
import signal
import subprocess
import sys

MAKE, NINJA = 'Unix Makefiles', 'Ninja'
LIMIT_REACHED = 124                                 # exit status, as timeout(1) has it
                                                    # timeout(1)과 같은 종료 상태
GRACE = 2                                           # seconds between SIGTERM and SIGKILL
                                                    # SIGTERM과 SIGKILL 사이의 시간(초)


class Stop(Exception):
    """Ends the command with a message. Status 1: the thing examined or built is wrong; 2: usage, or a tool is missing."""

    def __init__(self, text, status=2):
        super().__init__(text)
        self.status = status


def end_group(child):
    """Ends every process of a child that leads a group of its own."""
    for sig in (signal.SIGTERM, signal.SIGKILL):
        with contextlib.suppress(ProcessLookupError, PermissionError):      # PermissionError: macOS, only zombies left
            # PermissionError는 macOS에서 좀비 프로세스만 남은 경우다.
            os.killpg(child.pid, sig)
        with contextlib.suppress(subprocess.TimeoutExpired):
            child.wait(GRACE)


def start(cmd, **more):
    try:
        return subprocess.Popen(cmd, **more)
    except OSError as e:
        raise Stop(f'cannot run {cmd[0]}: {e.strerror}. "kw doctor" lists the tools') from None


def capture(cmd, limit=60):
    """(exit status, output with the error output) of a short command that is not shown; status None: it did not run
    or did not end within limit seconds."""
    try:
        child = start(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                      errors='replace', start_new_session=True)
    except Stop as e:
        return None, str(e)
    with child.stdout:
        try:
            text, _ = child.communicate(timeout=limit)
        except subprocess.TimeoutExpired:
            end_group(child)
            return None, f'{cmd[0]}: no answer within {limit} s'
        except BaseException:
            end_group(child)
            raise
    return child.returncode, text


class Context:
    """root: the kw-rtos tree. app: directory of an application outside the tree, or None. roots: extra roots.
    source: what CMake configures. All of them absolute."""

    def __init__(self, root, app=None, roots=(), dry=False, quiet=False):
        self.root, self.app, self.roots, self.dry, self.quiet = root, app, list(roots), dry, quiet
        self.source = app or root
        self.output = ''                            # what the last command with hide=True printed
                                                    # hide=True로 실행한 마지막 명령의 출력

    # ---- names
    # 이름

    def path(self, path):
        """As short as it can be written for somebody in the current directory."""
        here, path = os.getcwd(), os.path.abspath(path)
        return os.path.relpath(path, here) if os.path.commonpath([here, path]) == here else path

    def python(self, script, *args):
        """Command line of a script below scripts/ of the tree."""
        found = shutil.which('python3')
        same = found and os.path.realpath(found) == os.path.realpath(sys.executable)
        return ['python3' if same else sys.executable, '-B', self.path(os.path.join(self.root, 'scripts', script)), *args]

    def search_roots(self):
        """Every directory that may hold boards/ and soc/; the first is the tree itself."""
        app = self.app and any(os.path.isdir(os.path.join(self.app, *d))
                               for d in (['boards'], ['soc'], ['dts', 'bindings'], ['drivers']))
        return [self.root, *self.roots, *([self.app] if app else [])]

    def generator(self, make=False):
        return MAKE if make or not shutil.which('ninja') else NINJA

    def tree(self, board, make=False):
        """The build tree of a board: that of the generator in use or, if only the other one is there, that one."""
        name = 'host' if board == 'sim' else board
        plain = os.path.join(self.source, 'build', name)
        first, second = (plain + '-make', plain) if self.generator(make) == MAKE else (plain, plain + '-make')
        cache = 'CMakeCache.txt'
        other = not make and os.path.exists(os.path.join(second, cache)) and not os.path.exists(os.path.join(first, cache))
        return second if other else first

    def need_app_support(self):
        if self.app and not os.path.exists(os.path.join(self.root, 'cmake', 'KwRtosConfig.cmake')):
            raise Stop('--app: not built yet: this tree has no cmake/KwRtosConfig.cmake')

    # ---- programs
    # 프로그램

    def say(self, text):
        """A line for the person at the terminal; standard output holds the result of the command only."""
        print(f'kw: {text}', file=sys.stderr, flush=True)

    def show(self, cmd):
        if self.dry:
            print('kw: $ ' + shlex.join(cmd), flush=True)
        elif not self.quiet:
            self.say('$ ' + shlex.join(cmd))

    def run(self, cmd, limit=None, terminal=False, log=None, hide=False, cwd=None):
        """Shows and runs a command; returns its exit status, 128 + n if signal n ended it, LIMIT_REACHED after limit
        seconds. With -n it only shows it (0).
        terminal: the program may read the keyboard. It then shares the process group of kw, so that Ctrl-C and Ctrl-Z
        reach both; with a time limit it has a group of its own and no keyboard.
        log: file that gets a copy of the output. hide: the output appears only if the command fails."""
        self.show(cmd)
        if self.dry:
            return 0
        shared = terminal and limit is None
        keyboard = None if terminal and (shared or not sys.stdin.isatty()) else subprocess.DEVNULL
        pipe = {'stdout': subprocess.PIPE, 'stderr': subprocess.STDOUT} if log or hide else {}
        with (open(log, 'wb') if log else contextlib.nullcontext()) as copy:
            child = start(cmd, stdin=keyboard, start_new_session=not shared, cwd=cwd, **pipe)
            before = signal.signal(signal.SIGINT, signal.SIG_IGN) if shared else None
            try:
                kept = b''
                while pipe and (data := os.read(child.stdout.fileno(), 65536)):
                    if hide:
                        kept += data
                    if log:
                        copy.write(data)
                        copy.flush()
                        sys.stdout.buffer.write(data)
                        sys.stdout.flush()
                status = child.wait(limit)
            except subprocess.TimeoutExpired:
                end_group(child)
                self.say(f'{cmd[0]}: ended at the limit of {limit:g} s')
                return LIMIT_REACHED
            except BaseException:
                if shared:
                    child.terminate()
                    child.wait()
                else:
                    end_group(child)
                raise
            finally:
                if shared:
                    signal.signal(signal.SIGINT, before)
                if pipe:
                    child.stdout.close()
        self.output = kept.decode(errors='replace')
        if status and hide:
            sys.stderr.write(self.output)
        return status if status >= 0 else 128 - status

    def must(self, cmd, **more):
        """run(), and a failure ends the command with status 1."""
        status = self.run(cmd, **more)
        if status:
            raise Stop(f'{cmd[0]} ended with status {status}', 1)

    # ---- build trees
    # 빌드 트리

    def configure(self, board, make=False, extra=()):
        """Configures the tree of a board, quietly; returns its directory."""
        self.need_app_support()
        tree = self.tree(board, make)
        cmd = ['cmake', '-S', self.path(self.source), '-B', self.path(tree), '-G', MAKE if tree.endswith('-make') else NINJA,
               f'-DKW_BOARD={board}']
        if self.app:
            cmd.append('-DKwRtos_DIR=' + os.path.join(self.root, 'cmake'))
        if self.roots:
            cmd.append('-DKW_EXTRA_ROOTS=' + ';'.join(self.roots))
        if self.run([*cmd, *extra], hide=True):
            missing = re.search(r'KW_NOT_BUILT: *(.*)', self.output)        # said by the toolchain files
                # 툴체인 파일이 지정한 값
            raise Stop(f'{board}: {missing.group(1)}' if missing else f'{board}: the configure step failed', 2 if missing else 1)
        return tree

    def kwbuild(self, *args):
        """Command line of kwbuild.py for the source and the roots of this context."""
        self.need_app_support()
        cmd = self.python('kwbuild.py')
        if self.app:
            cmd += ['--source', self.path(self.app)]
        for root in self.roots:
            cmd += ['--root', self.path(root)]
        return [*cmd, *args]


def version(text):
    """(major, minor) of the first line of a --version output, or None. What a packager wrote in brackets does not count."""
    m = re.search(r'(\d+)\.(\d+)', re.sub(r'\((?:[^()]|\([^()]*\))*\)', '', text.split('\n', 1)[0]))
    return (int(m.group(1)), int(m.group(2))) if m else None
