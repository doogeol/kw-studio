"""THE table of the commands of scripts/kw. The argument parser, "kw help" and doc/COMMANDS.md are made from it.

A handler is named as module:function in this package. A command whose module is not in the tree yet says so and ends
with status 2, and the overview, the help and doc/COMMANDS.md mark it: the row is here before the module."""
import argparse
import difflib
import importlib
import importlib.util
import keyword
import os
import signal
import sys

from .run import Context, Stop


def number(text):
    return int(text, 0)


def positive(text):
    if int(text) < 1:
        raise ValueError(text)
    return int(text)


def seconds(text):
    if not 0 < float(text) < 1e6:
        raise ValueError(text)
    return float(text)


class Arg:
    """names: '-x', '--long' of an option, or the one word of a positional argument. count: '' once, '?' may be left out,
    '*' any number, '+' at least one; for an option '*' means it may repeat. meta: its value; none: a switch.
    default: of a positional argument with '?'."""

    def __init__(self, names, text, meta=None, count='', kind=str, choices=None, required=False, default=None):
        self.names, self.text, self.count, self.kind, self.default = names.split(), text, count, kind, default
        self.option = names.startswith('-')
        self.meta = meta if self.option else names.upper()
        self.choices, self.required = choices, required
        self.dest = self.names[-1].lstrip('-').replace('-', '_')
        if keyword.iskeyword(self.dest):
            self.dest += '_'                        # a.from_, a.class_
                                                    # 인자는 a.from_, a.class_다.
        self.title = ', '.join(self.names) + (f' {meta}' if meta else '') if self.option else self.meta

    def usage(self):
        word = self.meta
        if not self.option:
            return {'': word, '?': f'[{word}]', '*': f'[{word}...]', '+': f'{word}...'}[self.count]
        word = self.names[0] + (f' {word}' if word else '')
        return word if self.required else f'[{word}]' + ('...' if self.count == '*' else '')

    def add(self, parser):
        if not self.option:
            parser.add_argument(self.dest, metavar=self.meta, type=self.kind, choices=self.choices,
                                **({'nargs': self.count} if self.count else {}),
                                **({'default': self.default} if self.default else {}))
        elif not self.meta:
            parser.add_argument(*self.names, dest=self.dest, action='store_true')
        else:
            many = {'action': 'append', 'default': []} if self.count == '*' else {}
            parser.add_argument(*self.names, dest=self.dest, metavar=self.meta, type=self.kind, choices=self.choices,
                                required=self.required, **many)


NOT_BUILT = ' (not built yet)'


class Command:
    """one_of: groups of arguments of which exactly one must be given. rest: name of the words after "--"; with a leading
    "!" they are mandatory. bad: what status 1 means."""

    def __init__(self, name, text, args=(), *, runs, writes='nothing', bad='', handler, one_of=(), rest=''):
        self.name, self.text, self.args, self.runs, self.writes, self.bad = name, text, args, runs, writes, bad
        self.handler, self.one_of, self.rest = handler, one_of, rest

    def function(self):
        """The handler; None while this tree does not have it."""
        module, _, function = self.handler.partition(':')
        if not importlib.util.find_spec(f'{__package__}.{module}'):
            return None
        return getattr(importlib.import_module(f'.{module}', __package__), function, None)

    def mark(self):
        return '' if self.function() else NOT_BUILT

    def usage(self):
        words, done = ['kw', self.name], set()
        for arg in self.args:
            group = next((g for g in self.one_of if arg.dest in g), None)
            if group and group not in done:
                done.add(group)
                words.append('(' + ' | '.join(b.usage().strip('[]') if b.option else b.usage().replace('[', '').replace(']', '')
                                              for b in self.args if b.dest in group) + ')')
            elif not group:
                words.append(arg.usage())
        if self.rest:
            words.append(f'-- {self.rest[1:]}...' if self.rest[0] == '!' else f'[-- {self.rest}...]')
        return ' '.join(words)


# ---- arguments that several commands have
# 여러 명령이 함께 쓰는 인자

DEFAULT_BOARD = 'ref_m3'                            # as KW_CROSS_BOARD of the host tree (cmake/nested.cmake)
                                                    # 호스트 트리의 KW_CROSS_BOARD와 같다(cmake/nested.cmake).
BOARD = Arg('board', 'board')
BOARDS = Arg('board', 'boards; none: all of them', count='*')
IMAGE = Arg('image', 'image; may be left out where the board has one', count='?')
OF_IMAGE = Arg('--image', 'this image or object set; default: the one that changes the fewest values of the board', 'NAME')
JSON = Arg('--json', 'for programs: JSON')
MAKE = Arg('--make', 'Unix Makefiles, even where Ninja is there')
JOBS = Arg('-j --jobs', 'parallel jobs; default: CMAKE_BUILD_PARALLEL_LEVEL, else one per CPU', 'N', kind=positive)
PORT = Arg('--port', 'serial device', 'DEVICE')
BAUD = Arg('--baud', 'its speed; default 115200', 'N', kind=positive)
RUNNER = (BOARD, IMAGE, PORT, BAUD, Arg('--log', 'copy the output to this file', 'FILE'))
LINK = (PORT, Arg('--cmd', 'a program whose standard input and output are the console', 'COMMAND'),
        Arg('--emu', 'the simulator with the image of this board', 'BOARD'), BAUD)
LINKS = ('port', 'cmd', 'emu')
ELF = Arg('--elf', 'image whose build id is looked for', 'FILE', count='*')
RELEASE = Arg('--release', 'release directory whose images are looked through', 'DIR', count='*')
DRY = Arg('--dry', 'print the names of the files, write nothing')
FROM = Arg('--from', 'derive from this one: only the differences are written', 'BASE')
CPU = Arg('--cpu', 'CPU kind of include/kw/cpu_kind.h', 'KIND')
CHIP_ID = Arg('--chip-id', 'chip id of the boot contract; default: the next free test number', 'N', kind=number)
SAME = Arg('--same-identity', 'a silicon revision: the chip, or the unchanged board that carries it, keeps the numbers of its base')
TEMPLATE = 'nothing: it fills templates of scripts/kwcli/templates/'
NEW_BAD = 'a file exists, the base is unknown, or the identity is taken'

GLOBAL = (
    Arg('-C', 'the kw-rtos tree; default: the one this script lies in', 'DIR'),
    Arg('--app', 'an application outside the tree (or environment variable KW_APP): its sources, its build/', 'DIR'),
    Arg('--root', 'a directory with further boards/, soc/, dts/bindings/ or drivers/', 'DIR', count='*'),
    Arg('-n', 'print the commands on standard output, run none'),
    Arg('-q', 'do not print the commands'),
)

COMMANDS = (
    Command('doctor', 'the tools of this computer, and what does not work without the missing ones',
            (JSON, Arg('--require', 'these boards must be buildable', 'BOARD,...')),
            runs='<tool> --version', bad='the host tests or a required board cannot be built', handler='doctor:doctor'),
    Command('list boards', 'the boards', (Arg('--tree', 'families, with SoC and CPU: a base, then what is derived from it'), JSON),
            runs='nothing', handler='boards:list_boards'),
    Command('list socs', 'the chips', runs='nothing', handler='boards:list_socs'),
    Command('list samples', 'the samples of the tree', runs='nothing', handler='boards:list_samples'),
    Command('list options', 'configuration options with type, default and meaning',
            (Arg('pattern', 'part of the name, or a pattern with * and ?', count='?'),),
            runs='nothing', bad='no option matches', handler='boards:list_options'),
    Command('list tests', 'the areas of the host tests; their tests are called <area>.<variant>',
            runs='nothing', handler='boards:list_tests'),
    Command('show board', 'every effective option, fact, device, budget, the identity and the runners, with the file each comes from',
            (Arg('name', f'board; default {DEFAULT_BOARD}', count='?', default=DEFAULT_BOARD), OF_IMAGE, JSON),
            runs='cmake (configure)', writes='build/<board>',
            bad='the board cannot be configured', handler='boards:show_board'),
    Command('diff board', 'the values in which two boards differ, with the files they come from',
            (Arg('a', 'board'), Arg('b', 'board'), JSON), runs='cmake (configure), once per board', writes='build/<board> of both',
            bad='they differ', handler='boards:diff_board'),
    Command('affected', 'the boards that changed files can reach, one per line',
            (Arg('--since', 'the files that differ from this git revision, new files included', 'REV'),
             Arg('file', 'these files', count='*')), one_of=(('since', 'file'),), runs='git diff, git ls-files (with --since)',
            handler='boards:affected'),
    Command('build', 'build boards and print one table',
            (BOARDS, Arg('--all', 'all of them, as without BOARD'), Arg('--since', 'those of "kw affected --since REV"', 'REV'),
             Arg('-t --target', 'CMake target, such as the name of an image; default all', 'TARGET', count='*'),
             Arg('-D --define', 'CMake variable or option (KW_CFG_X=v)', 'NAME=VALUE', count='*'), JOBS, MAKE,
             Arg('--keep-going', 'go on with the next board after a failure')),
            runs='kwbuild.py', writes='build/<board>, build/summary.json', bad='a board failed', handler='build:build'),
    Command('test', 'build and run the host tests; without -L and -R all of them, those of the tools and of the build included',
            (Arg('-L --label', 'tests with a label that matches: area-<area>, cores-<nn>, tickless, tool, emu', 'LABEL', count='*'),
             Arg('-R --regex', 'tests whose name matches', 'REGEX'), Arg('--list', 'print the names, run none'), MAKE),
            runs='cmake (configure, build), ctest', writes='build/host', bad='a test or the build failed, or no test matches',
            handler='build:test'),
    Command('check', 'everything that must pass before a change is done',
            (Arg('--quick', 'the host tests only'),), runs='cmake: target check-all of the host tree, with --quick: check',
            writes='build/', bad='something failed', handler='build:check'),
    Command('matrix', 'the boards with several versions of the Arm compiler, each in trees of its own; doc/BUILD.md has the supported ones',
            (Arg('dir', 'installations of the compiler: each holds arm-none-eabi-gcc, or bin/arm-none-eabi-gcc', count='+'),
             Arg('--board', 'this board; default: every one with an Arm CPU', 'BOARD', count='*'),
             Arg('--test', 'run the tests of the boards on the emulators, too'),
             Arg('--host', 'also the host tree with the tests that compile for a chip by themselves (labels emu, qemu, tool)'),
             Arg('-o --output', 'where the trees go; default: build/matrix', 'DIR'), JOBS, MAKE, JSON),
            runs='cmake (configure, build, targets check-emu, test-modules, check-qemu), ctest', writes='<output>/<version>/<board>',
            bad='a board fails, or a compiler or the linker warns', handler='matrix:matrix'),
    Command('run', 'run an image as the board says (KW_RUNNER_RUN); the exit status is that of the program',
            (BOARD, IMAGE, Arg('--timeout', 'end the program after this time (status 124); it has no keyboard then', 'SECONDS',
                               kind=seconds)), rest='ARGS', runs='the runner of the board', handler='runner:run'),
    Command('size', 'the size table of images that are built',
            (BOARDS, Arg('--all', 'all of them, as without BOARD'), Arg('--md', 'as Markdown'), Arg('-o --output', 'write to this file', 'FILE')),
            runs='kwsize.py report', writes='FILE of -o', handler='build:size'),
    Command('config', 'effective values of options, with range, layer and file',
            (BOARD, Arg('name', 'options; none: all of them', count='*'), OF_IMAGE, JSON), runs='cmake (configure)',
            writes='build/<board>', bad='no such option (the nearest name is printed)', handler='boards:config'),
    Command('compdb', 'the compile commands of a board for an editor',
            (Arg('board', f'board; default {DEFAULT_BOARD}', count='?', default=DEFAULT_BOARD),),
            runs='cmake -E copy; cmake (configure) where the tree has none', writes='compile_commands.json', handler='build:compdb'),
    Command('clean', 'remove build trees that were configured from this source directory',
            (Arg('board', 'boards', count='*'), Arg('--all', 'every tree below build/')), runs='cmake -E rm -rf', writes='removes build/<board>',
            bad='a tree is in use', handler='build:clean'),
    Command('flash', 'write an image to the chip (KW_RUNNER_FLASH)', RUNNER, runs='the runner of the board', writes='FILE of --log',
            handler='runner:flash'),
    Command('debug', 'start the debugger (KW_RUNNER_DEBUG)', RUNNER, runs='the runner of the board', writes='FILE of --log',
            handler='runner:debug'),
    Command('console', 'connect to the console (KW_RUNNER_CONSOLE)', RUNNER, runs='the runner of the board', writes='FILE of --log',
            handler='runner:console'),
    Command('new board', 'a new board, or one derived from another',
            (Arg('name', 'name of the board'), FROM, Arg('--soc', 'its chip', 'SOC'), CPU, CHIP_ID,
             Arg('--board-id', 'board id of the boot contract; default: the lowest free one of the chip', 'N', kind=number),
             SAME, DRY),
            runs=TEMPLATE, writes='boards/<name>/', bad=NEW_BAD, handler='new:board'),
    Command('new soc', 'a new chip, or one derived from another', (Arg('name', 'name of the chip'), FROM, CPU, CHIP_ID, SAME, DRY),
            runs=TEMPLATE, writes='soc/<name>/', bad=NEW_BAD, handler='new:soc'),
    Command('new driver', 'a driver of a class with binding, model and test',
            (Arg('name', 'name of the driver'), Arg('--class', 'class of dts/bindings/classes.json', 'CLASS', required=True),
             Arg('--compatible', 'devicetree name; default: made from the name', 'NAME'), DRY),
            runs=TEMPLATE, writes='drivers/, dts/bindings/, tests/', bad=NEW_BAD, handler='new:driver'),
    Command('new arch', 'the stubs of a port to another architecture', (Arg('name', 'name of the architecture'), DRY),
            runs=TEMPLATE, writes='arch/<name>/', bad=NEW_BAD, handler='new:arch'),
    Command('new app', 'an application outside the tree', (Arg('name', 'name of the application'), Arg('--dir', 'where; default: ./<name>', 'DIR'), DRY),
            runs=TEMPLATE, writes='DIR', bad=NEW_BAD, handler='new:app'),
    Command('new module', 'a loadable module outside the tree',
            (Arg('name', 'name of the module'), Arg('--dir', 'where; default: ./<name>', 'DIR'),
             Arg('--kind', 'driver: called by the firmware; app: a program with main()', 'KIND', choices=('driver', 'app')), DRY),
            runs=TEMPLATE, writes='DIR', bad=NEW_BAD, handler='new:module'),
    Command('port check', 'compare a port with the porting contract, one line per rule',
            (BOARD, Arg('--strict', 'a placeholder is a failure'), JSON), runs='cmake --build --target port_conf, kwcheck.py port',
            writes='build/<board>/port-check.json', bad='something is missing', handler='port:check'),
    Command('port report', 'how far every port got, from the logs of its conformance runs',
            (Arg('log', 'further logs', count='*'), Arg('-o --output', 'write to this file', 'FILE')), runs='nothing',
            writes='doc/porting/STATUS.md', bad='a log is damaged or claims an item that the contract does not know',
            handler='port:report'),
    Command('port doc', 'the porting contract as a document', (Arg('--check', 'compare only'),), runs='nothing',
            writes='doc/porting/CONTRACT.md', bad='the document is stale', handler='port:doc'),
    Command('version', 'the version of kw-rtos, or the identity of images',
            (Arg('file', 'ELF, .img or .bin files', count='*'),), runs='nothing', bad='a file holds no identity',
            handler='ident:version'),
    Command('release', 'build, test and pack the images of a release, twice, and compare the results',
            (Arg('board', 'boards', count='*'), Arg('--family', 'a board and all that are derived from it', 'BASE'),
             Arg('--image-version', 'version in the boot header', 'N', kind=number, required=True),
             Arg('--image', 'image, or module of an image that is named too; without it all of the application', 'NAME', count='*'),
             Arg('-o --output', 'the release directory; default: build/release/<board>-v<N>-kw<version>', 'DIR'), Arg('--notes', 'text for NOTES.md', 'FILE'),
             Arg('--allow-dirty', 'accept changes that are not committed'), Arg('--allow-placeholder', 'accept placeholder hardware'),
             Arg('--skip-tests', 'do not run the host tests'), Arg('--once', 'build once, compare nothing'),
             Arg('--sign-cmd', 'program that reads {signed} and writes the signature block to {sig}', 'COMMAND'),
             Arg('--sig-size', 'bytes of the signature block', 'N', kind=positive), JOBS, DRY),
            one_of=(('board', 'family'),), runs='git archive, kwbuild.py, the tests', writes='the release directory',
            bad='refused, or the two builds differ', handler='release:release'),
    Command('send', 'run a shell command of the device that takes a file', (*LINK, Arg('file', 'the file')), one_of=(LINKS,),
            rest='!COMMAND', runs='nothing', bad='the device refused it', handler='xfer:send'),
    Command('update', 'install an image in a slot of the device and see that it runs',
            (*LINK, Arg('image', 'image file (.img)'), Arg('--type', 'default: what its header says', 'TYPE', choices=('fw', 'bl1')),
             Arg('--downgrade', 'accept a version that is not higher than the one in use'),
             Arg('--force', 'although the firmware that runs is not confirmed: read doc/boot.md first'),
             Arg('--trial', 'watchdog of the trial start', 'SECONDS', kind=positive), Arg('--confirm', 'confirm the running trial'),
             Arg('--mirror', 'afterwards the same loader in the other slot'), Arg('--raw', 'without checked blocks')), one_of=(LINKS,),
            runs='nothing', bad='refused, or the old image came back', handler='xfer:update'),
    Command('log', 'the log of a device as text',
            (*LINK, Arg('--file', 'a captured console', 'FILE'), ELF, RELEASE, Arg('--history', 'the records that are still kept'), JSON),
            one_of=((*LINKS, 'file'),), runs='nothing', handler='logdec:log'),
    Command('status', 'threads, cores, devices and counters of a device',
            (*LINK, Arg('--watch', 'again and again, with the load in between', 'SECONDS', kind=seconds), ELF, JSON), one_of=(LINKS,),
            runs='nothing', handler='status:status'),
    Command('crash', 'decode the crash record of a device',
            (*LINK, Arg('--file', 'a captured console', 'FILE'), Arg('--area', 'a memory dump of the crash area', 'FILE'), ELF, RELEASE,
             Arg('--clear', 'remove the record from the device afterwards'), JSON), one_of=((*LINKS, 'file', 'area'),),
            runs='arm-none-eabi-addr2line', bad='no record, a damaged one, or no ELF with its build id', handler='crash:crash'),
    Command('doc', 'write the generated documents anew', (Arg('--check', 'compare only'),), runs='kwconf.py doc', writes='doc/',
            bad='with --check: a document is stale', handler='doc:doc'),
    Command('help', 'this list, or everything about one command', (Arg('command', 'command', count='*'),), runs='nothing',
            handler='commands:help_command'),
)


# ---- text
# 텍스트

GLOBAL_USAGE = 'kw ' + ' '.join(a.usage() for a in GLOBAL) + ' <command>'
STATUS = ('Exit status: 0 good; 1 the thing examined or built is wrong; 2 usage, or a tool or a part of kw-rtos is missing. '
          '130: interrupted.')


def help_text(c):
    rows = [(a.title, a.text) for a in c.args]
    if c.rest:
        rows.append((f'-- {c.rest.lstrip("!")}...', 'words for the program' if c.rest[0] != '!' else 'the shell command and its words'))
    out = [c.usage(), '', f'  {c.text}{c.mark()}', '']
    out += [f'  {name:<22} {text}' for name, text in rows] + ([''] if rows else [])
    out += [f'  runs     {c.runs}', f'  writes   {c.writes}'] + ([f'  status 1 {c.bad}'] if c.bad else [])
    return '\n'.join(out) + '\n'


def overview():
    out = [GLOBAL_USAGE, ''] + [f'  {a.title:<16} {a.text}' for a in GLOBAL] + ['']
    out += [f'  {c.name:<16} {c.text}{c.mark()}' for c in COMMANDS]
    return '\n'.join([*out, '', STATUS, '"kw help <command>": arguments, what it runs, which files it writes.']) + '\n'


def markdown():
    """doc/COMMANDS.md"""
    def cell(text):
        return text.replace('|', '\\|').replace('<', '&lt;')
    out = ['<!-- Generated from scripts/kwcli/commands.py: kw doc. Do not edit. -->', '# Commands of `scripts/kw`', '',
           '`kw` composes a command line of `kwbuild.py`, `cmake`, `ctest` or another script, prints it as `kw: $ <command>` on '
           'standard error and runs it. Everything it does for a build can be done without it.', '', '```', GLOBAL_USAGE, '```', '',
           '| Option | Meaning |', '|---|---|']
    out += [f'| `{a.title}` | {cell(a.text)} |' for a in GLOBAL]
    out += ['', f'{STATUS} A command marked "not built yet" is a plan: its part is not in this tree, and it ends with status 2.', '',
            '`build/<board>` stands for `build/<board>-make` where Ninja is missing; the tree of board `sim` is `build/host`. With '
            '`--app` they lie in the directory of the application.', '', '| Command | |', '|---|---|']
    out += [f'| [`{c.name}`](#kw-{c.name.replace(" ", "-")}) | {cell(c.text)}{c.mark()} |' for c in COMMANDS]
    for c in COMMANDS:
        out += ['', f'## kw {c.name}', '', '```', c.usage(), '```', '', f'{c.text[0].upper()}{c.text[1:]}.'.replace('<', '&lt;'), '']
        if c.mark():
            out += ['**Not built yet:** this tree has no code for it. What follows is what it is going to do.', '']
        if c.args:
            out += ['| Argument | Meaning |', '|---|---|']
            out += [f'| `{a.title}` | {cell(a.text)} |' for a in c.args]
            out.append('')
        out += [f'- Runs: {cell(c.runs)}', f'- Writes: {cell(c.writes)}'] + ([f'- Status 1: {cell(c.bad)}'] if c.bad else [])
    return '\n'.join(out) + '\n'


def help_command(ctx, a):
    name = ' '.join(a.command)
    if not name:
        print(overview(), end='')
        return 0
    chosen = [c for c in COMMANDS if c.name == name or c.name.startswith(name + ' ')]
    if not chosen:
        close = difflib.get_close_matches(name, [c.name for c in COMMANDS], 1)
        raise Stop(f'no command "{name}"' + (f' (did you mean "{close[0]}"?)' if close else ''))
    print('\n'.join(help_text(c) for c in chosen), end='')
    return 0


# ---- parser
# 파서

class Parser(argparse.ArgumentParser):
    def __init__(self, text='', **more):
        super().__init__(allow_abbrev=False, **more)
        self.text = text

    def format_help(self):
        return self.text


def make_parser():
    top = Parser(overview(), prog='kw', usage=GLOBAL_USAGE)
    for arg in GLOBAL:
        arg.add(top)
    first = top.add_subparsers(dest='word', metavar='<command>', required=True, parser_class=Parser)
    groups = {}
    for c in COMMANDS:
        word, _, second = c.name.partition(' ')
        if second and word not in groups:
            group = first.add_parser(word, prog=f'kw {word}', usage=f'kw {word} <{"|".join(d.name.split()[1] for d in COMMANDS if d.name.startswith(word + " "))}>',
                                     text='\n'.join(help_text(d) for d in COMMANDS if d.name.startswith(word + ' ')))
            groups[word] = group.add_subparsers(dest='second', metavar='<command>', required=True, parser_class=Parser)
        parser = (groups[word] if second else first).add_parser(second or word, prog=f'kw {c.name}', usage=c.usage(), text=help_text(c))
        for arg in c.args:
            arg.add(parser)
        parser.set_defaults(chosen=c, parser=parser)
    return top


def parse(argv):
    """The parsed arguments; .chosen is the row of the table, .rest the words after "--"."""
    top = make_parser()
    head, rest = argv, []
    if '--' in argv:
        head, rest = argv[:argv.index('--')], argv[argv.index('--') + 1:]
    a = top.parse_args(head)
    c = a.chosen
    if rest and not c.rest:
        a, rest = top.parse_args(argv), []          # "--" as argparse knows it: no more options
                                                    # argparse의 "--"로 옵션이 더 없다는 뜻이다.
    if c.rest[:1] == '!' and not rest:
        a.parser.error(f'the words after "--" are missing: {c.rest[1:]}')
    for group in c.one_of:
        if sum(getattr(a, name) not in (None, []) for name in group) != 1:
            shown = [b.usage().replace('[', '').replace(']', '') for b in c.args if b.dest in group]
            a.parser.error(f'give exactly one of {" | ".join(shown)}')
    a.rest = rest
    return a


def handler_of(c):
    found = c.function()
    if not found:
        module, _, function = c.handler.partition(':')
        raise Stop(f'{c.name}: not built yet: this tree has no scripts/kwcli/{module}.py with {function}()')
    return found


def directory(path, what, *files):
    path = os.path.abspath(path)
    if not all(os.path.exists(os.path.join(path, f)) for f in files or ('.',)):
        raise Stop(f'{path} is not {what}')
    return path


def context(a):
    tree = a.C or os.path.dirname(os.path.dirname(os.path.dirname(os.path.realpath(__file__))))
    app = a.app or os.environ.get('KW_APP')
    return Context(directory(tree, 'a kw-rtos tree', 'scripts/kwbuild.py', 'boards'),
                   directory(app, 'the directory of an application', 'CMakeLists.txt') if app else None,
                   [directory(r, 'a directory') for r in a.root], dry=a.n, quiet=a.q)


def on_signal(number, _):
    raise SystemExit(128 + number)                  # what kw has started ends on the way out
                                                    # kw가 시작한 작업은 종료 과정에서 끝낸다.


def main(argv):
    for sig in (signal.SIGTERM, signal.SIGHUP):
        signal.signal(sig, on_signal)
    try:
        a = parse(argv)
        return handler_of(a.chosen)(context(a), a)
    except Stop as e:
        print(f'kw: error: {e}', file=sys.stderr)
        return e.status
    except KeyboardInterrupt:
        print('kw: interrupted', file=sys.stderr)
        return 130
    except BrokenPipeError:                         # "kw ... | head"
                                                    # "kw ... | head"로 실행한 경우
        os.dup2(os.open(os.devnull, os.O_WRONLY), sys.stdout.fileno())
        return 141
    except OSError as e:
        print(f'kw: error: {e}', file=sys.stderr)
        return 2
