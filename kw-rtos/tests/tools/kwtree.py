"""For the tests of scripts/kw: a small tree with boards of its own, and stand-ins for programs."""
import os
import shutil
import subprocess
import sys

from tooltest import ROOT, SCRIPTS, ToolTest

KW = os.path.join(SCRIPTS, 'kw')
DROP = ('MAKEFLAGS', 'MFLAGS', 'MAKELEVEL', 'KW_APP', 'CMAKE_GENERATOR', 'CFLAGS', 'LDFLAGS')      # of a surrounding build
    # 상위 빌드의 값
LIMIT = 1800                                        # seconds for one command; `kw check` of a small tree needs minutes on a busy machine
                                                    # 명령 하나의 제한 시간(초)이다. 바쁜 머신에서는 작은 트리의 kw check에도 몇
                                                    # 분이 걸린다.


def environment(**more):
    return {**{k: v for k, v in os.environ.items() if k not in DROP}, **more}


def kw(*args, cwd=None, env=None, limit=LIMIT, stdin=None):
    """Runs scripts/kw of this tree, or the one below cwd/scripts if there is one."""
    own = os.path.join(cwd, 'scripts', 'kw') if cwd else ''
    with subprocess.Popen([sys.executable, '-B', own if os.path.exists(own) else KW, *map(str, args)], cwd=cwd, stdin=stdin or subprocess.DEVNULL,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env or environment(),
                          start_new_session=True) as child:
        try:
            out, err = child.communicate(timeout=limit)
        except BaseException:
            child.terminate()                       # kw ends what it has started
                                                    # kw가 자신이 시작한 것을 종료한다.
            raise
    return subprocess.CompletedProcess(args, child.returncode, out, err)


class SmallTree(ToolTest):
    """boards: base (soc one), child (derived from base, soc two derived from one), other (soc one, cortex-m3),
    riscy (soc three), sim."""

    def setUp(self):
        super().setUp()
        self.dir.cleanup()
        os.makedirs(self.dir.name)
        self.tree = os.path.realpath(self.dir.name)
        for name in ('cmake/kw_cpu.cmake', 'cmake/toolchain/riscv.cmake', 'scripts/kwbuild.py', 'include/kw/kw_err.h',
                     'include/kw/kw_config.h'):
            os.makedirs(os.path.dirname(self.path(name)), exist_ok=True)
            shutil.copy(os.path.join(ROOT, name), self.path(name))
        self.board('base', 'set(KW_SOC one) # one chip\nset(KW_CPU_DEFAULT cortex-m0)\n')
        self.board('child', 'set(KW_BOARD_BASE base)\nset(KW_SOC two)\n')
        self.board('other', 'set(KW_SOC one)\nset(KW_CPU_DEFAULT cortex-m3)\n')
        self.board('riscy', 'set(KW_SOC three)\nset(KW_CPU_DEFAULT rv32imc)\nset(KW_BOARD_NOT_IN_ALL "not ready")\n')
        self.board('sim', 'set(KW_SOC sim)\nset(KW_CPU_DEFAULT host)\n')
        for name, text in (('one', ''), ('two', 'set(KW_SOC_BASE one)\n'), ('three', ''), ('sim', '')):
            self.write(f'soc/{name}/soc.cmake', text)

    def board(self, name, text):
        self.write(f'boards/{name}/board.cmake', text)

    def image(self, board, name='app', files=('elf', 'bin')):
        """What a build with Make leaves of an image. Returns its directory. The cache tells kw, where Ninja is there, that
        this tree is the one in use."""
        self.write(f'build/{board}-make/CMakeCache.txt', '')
        folder = f'build/{board}-make/images/{name}'
        for ending in files:
            self.write(f'{folder}/{name}.{ending}', '')
        self.write(f'{folder}/gen/devicetree_generated.json', '{}')
        return os.path.join(self.tree, folder)

    def program(self, name, text):
        """A Python program that is found in PATH before every other one of its name."""
        path = self.write(f'bin/{name}', f'#!{sys.executable}\n{text}')
        os.chmod(path, 0o755)
        return path

    def kw(self, *args, **more):
        env = environment(PATH=self.path('bin') + os.pathsep + os.environ['PATH'])
        return kw('-C', self.tree, *args, cwd=self.tree, env=env, **more)

    def lines(self, r):
        """The commands that kw -n printed."""
        self.expect(r, 0)
        return [line.removeprefix('kw: $ ') for line in r.stdout.split('\n') if line.startswith('kw: $ ')]
