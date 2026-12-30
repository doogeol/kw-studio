"""kw run, flash, debug and console: the command templates of a board (KW_RUNNER_* in board.cmake). The simulator scripts/kwemu is built in.
For a QEMU runner, use the local build when available."""
import glob
import os
from pathlib import Path
import re
import shlex
import shutil
import sys
import tempfile

from . import boards
from .run import Stop

FILES = {'elf': '.elf', 'bin': '.bin', 'img': '.img', 'map': '.map'}
BUILT_IN = 'kwemu'


def image_folder(ctx, board, image):
    """(name, directory) of a linked image of the board."""
    tree = ctx.tree(board)
    built = {os.path.basename(f)[:-4]: os.path.dirname(f)
             for f in glob.glob(os.path.join(glob.escape(tree), 'images', '*', '*.elf'))}
    if image is None and len(built) == 1:
        image = next(iter(built))
    if image in built:
        return image, built[image]
    if not built:
        raise Stop(f'{ctx.path(tree)} holds no image, build it first: kw build {board}')
    raise Stop((f'no image "{image}" in {ctx.path(tree)}' if image else f'name the image: {ctx.path(tree)} has several')
               + f'. There are: {" ".join(sorted(built))}')


def fill(ctx, template, board, name, folder, a):
    """The words of a template with every {placeholder} replaced. The split comes first: a path may hold blanks."""
    known = {key: os.path.join(folder, name + ending) for key, ending in FILES.items()}
    known.update(dt=os.path.join(folder, 'gen', 'devicetree_generated.json'), image=name, board=board, build=ctx.tree(board),
                 root=ctx.root, port=getattr(a, 'port', None), baud=str(getattr(a, 'baud', None) or 115200), python=sys.executable)

    def value(m):
        key = m.group(1)
        if key not in known:
            raise Stop(f'the runner uses {{{key}}}. There are: {" ".join("{" + k + "}" for k in known)}', 1)
        if known[key] is None:
            raise Stop('this runner needs --port DEVICE')
        if key in (*FILES, 'dt') and not os.path.exists(known[key]):
            raise Stop(f'{ctx.path(known[key])} is missing, build the image first: kw build {board} -t {name}')
        return known[key]
    try:
        words = shlex.split(template)
    except ValueError as e:
        raise Stop(f'the runner "{template}" cannot be split into words: {e}', 1) from None
    return [re.sub(r'\{([^{}]*)\}', value, word) for word in words]


def command(ctx, kind, a):
    """The command line of one runner of the board."""
    board = boards.find(ctx, a.board)
    if board.arch == 'sim':
        raise Stop(f'board {board.name} is this computer: its programs are the host tests, see "kw help test"')
    template, file, words = board.values.get('KW_RUNNER_' + kind, ('', '', 0))
    if not template:
        raise Stop(f'board {board.name} has no runner for this: set KW_RUNNER_{kind} in its board.cmake '
                   '(doc/BUILD.md, "kw")')
    if words > 1 or '${' in template:               # a CMake list or variable: what CMake makes of it is not known here
                                                    # CMake 목록 또는 변수다. CMake가 어떻게 해석할지 여기서는 알 수 없다.
        raise Stop(f'{file}: write KW_RUNNER_{kind} as one string in quotes, without ${{...}}', 1)
    simulator = kind == 'RUN' and template == BUILT_IN
    if simulator and not os.path.exists(os.path.join(ctx.root, 'scripts', 'kwemu', '__main__.py')):
        raise Stop('run: not built yet: this tree has no scripts/kwemu/__main__.py')
    name, folder = image_folder(ctx, board.name, a.image)
    if simulator:
        return ctx.python('kwemu', *fill(ctx, '{elf} --dt {dt}', board.name, name, folder, a))
    return fill(ctx, template, board.name, name, folder, a)


def stage_qemu_modules(manifest, folder):
    """Copy only the semihosting inputs of this image. Paths are relative to its directory."""
    # <tree>/images/<image>/qemu-modules.txt
    tree = manifest.parents[2].resolve()
    for line in manifest.read_text(encoding='utf-8').splitlines():
        source = (manifest.parent / line).resolve()
        target = Path(folder) / Path(line).name
        if (Path(line).is_absolute() or not source.is_relative_to(tree) or target.suffix != '.kwm'
                or target.exists() or not source.is_file()):
            raise Stop(f'{manifest}: invalid or missing QEMU module {line!r}', 1)
        shutil.copyfile(source, target)


def run(ctx, a):
    cmd = command(ctx, 'RUN', a)
    if cmd[0] == 'qemu-system-arm' and not ctx.dry:
        import kwqemu_build
        cmd[0] = kwqemu_build.resolve(smp=False)
        _, image = image_folder(ctx, a.board, a.image)
        manifest = Path(image) / 'qemu-modules.txt'
        if manifest.is_file():
            with tempfile.TemporaryDirectory(prefix='kwqemu-') as folder:
                stage_qemu_modules(manifest, folder)
                return ctx.run([*cmd, *a.rest], limit=a.timeout, terminal=True, cwd=folder)
    return ctx.run([*cmd, *a.rest], limit=a.timeout, terminal=True)


def flash(ctx, a):
    return ctx.run(command(ctx, 'FLASH', a), terminal=True, log=a.log)


def debug(ctx, a):
    return ctx.run(command(ctx, 'DEBUG', a), terminal=True, log=a.log)


def console(ctx, a):
    return ctx.run(command(ctx, 'CONSOLE', a), terminal=True, log=a.log)
