"""kw release: the finished files of firmware images, built from the sources of one commit and from nothing else.

The commit is written into two directories whose names differ in length, both are built, and the results have to be the same
byte for byte. That proves that no directory, time or left-over file of this computer is in an image. The release directory
holds the files, manifest.json (what they are and where they come from) and SHA256SUMS. Nothing here knows how a boot loader
is made, and nothing is signed: --sign-cmd calls the program of whoever holds the key."""
import contextlib
import gzip
import hashlib
import io
import json
import os
import re
import shlex
import shutil
import sys
import tarfile
import tempfile

import kwimg

from . import boards, build, ident
from .run import Context, Stop, capture

COPIES = ('a', 'a-second-with-a-longer-name')       # the second build must not depend on the length of a path either
                                                    # 두 번째 빌드도 경로 길이에 의존하면 안 된다.
CATEGORIES = ('code', 'rodata', 'data', 'bss', 'stacks', 'noinit')
SIGN_LIMIT = 600                                    # seconds for the program of --sign-cmd
                                                    # --sign-cmd 프로그램의 제한 시간(초)
SHOWN = 10                                          # changed files that a refusal names
                                                    # 거부할 때 표시할 변경 파일


# ---- the sources
# 소스

class Source:
    """A directory that goes into the release: the tree, the application or an extra root. folder: its name in a copy."""

    def __init__(self, path, folder):
        self.path, self.folder = path, folder
        if not shutil.which('git'):
            raise Stop('git is missing: a release is made from a commit')
        if self.git('rev-parse', '--verify', 'HEAD:./', check=False) is None:
            raise Stop(f'{path} is in no commit of a git repository: there is nothing to release', 1)
        self.commit = self.git('rev-parse', '--verify', 'HEAD').strip()
        self.epoch = int(self.git('show', '-s', '--format=%ct', self.commit))
        self.describe = self.git('describe', '--tags', '--always', '--abbrev=12', self.commit).strip()
        lines = [x for x in self.git('--no-optional-locks', 'status', '--porcelain', '--', '.').split('\n') if x]
        self.changes = lines
        self.untracked = [x[3:] for x in lines if x.startswith('??')]

    def git(self, *args, check=True):
        status, text = capture(['git', '-C', self.path, *args], 300)
        if status and check or status is None:
            raise Stop(f'git {args[0]} in {self.path}: {text.strip()[-300:]}', 1)
        return None if status else text

    def export(self, target):
        """The files of the commit or, when there are changes, the tracked files as they are now."""
        os.makedirs(target)
        if not self.changes:
            archive = os.path.join(os.path.dirname(target), f'.{self.folder}.tar')
            self.git('archive', '--format=tar', '-o', archive, self.commit)      # of the directory it runs in
                # 실행 디렉터리 기준
            with tarfile.open(archive) as tar:
                # Python 3.11.0 to 3.11.3 have no filters. The archive is the one that git has just written here.
                # Python 3.11.0~3.11.3에는 필터가 없다. 이 아카이브는 방금 git이 여기에 쓴 것이다.
                tar.extractall(target, **({'filter': 'tar'} if hasattr(tarfile, 'tar_filter') else {}))
            os.unlink(archive)
            return
        for name in self.git('ls-files', '-z').split('\0'):
            here = os.path.join(self.path, name)
            if name and os.path.lexists(here) and not os.path.isdir(here):  # a removed file, a submodule
                # 삭제한 파일 또는 서브모듈
                os.makedirs(os.path.dirname(os.path.join(target, name)), exist_ok=True)
                shutil.copy2(here, os.path.join(target, name), follow_symlinks=False)

    def notes(self):
        """The subjects of the commits since the last release tag, newest first."""
        tag = self.git('describe', '--tags', '--abbrev=0', '--match', 'kw-rtos-*', self.commit, check=False)
        since = [f'{tag.strip()}..{self.commit}'] if tag else [self.commit]
        text = self.git('log', '--no-merges', '--format=- %s', *since, '--', '.')
        return (f'Changes since {tag.strip()}:\n\n' if tag else 'Changes:\n\n') + (text or '- none\n')


def sources(ctx, a):
    """The sources of the release, the tree first; refuses changes that are in no commit."""
    found = [Source(ctx.root, 'kw-rtos')]
    if ctx.app:
        found.append(Source(ctx.app, 'app'))
    found += [Source(root, f'root{n}') for n, root in enumerate(ctx.roots)]
    changes = [f'{os.path.basename(s.path)}: {line}' for s in found for line in s.changes]
    if changes and not a.allow_dirty:
        more = [f'and {len(changes) - SHOWN} more'] if len(changes) > SHOWN else []
        raise Stop('\n  '.join(['changes that are in no commit (--allow-dirty takes them along):', *changes[:SHOWN], *more]), 1)
    left_out = [name for s in found for name in s.untracked]
    if left_out:
        ctx.say(f'not part of the release, because git does not know them: {" ".join(left_out[:SHOWN])}'
                f'{" ..." if len(left_out) > SHOWN else ""}')
    return found


class Copy:
    """One export of all sources, and the trees that are built in it."""

    def __init__(self, ctx, found, top):
        self.top = top
        for source in found:
            if not ctx.dry:
                source.export(os.path.join(top, source.folder))
        at = {s.path: os.path.join(top, s.folder) for s in found}
        self.ctx = Context(at[ctx.root], at.get(ctx.app), [at[r] for r in ctx.roots], ctx.dry, ctx.quiet)
        if ctx.dry:
            self.ctx.need_app_support = lambda: None        # nothing is exported; the original was asked
                                                            # 내보낸 내용이 없다. 원본을 요청했다.

    def kwbuild(self, a, names, targets):
        cmd = self.ctx.kwbuild('--boards', ','.join(names), '--require-all')
        for target in targets:
            cmd += ['--target', target]
        cmd += ['-D', f'KW_CFG_BOOT_VERSION={a.image_version}', '-D', 'KW_CFG_IMAGE_INFO=1']
        if not a.allow_placeholder:
            cmd += ['-D', 'KW_ALLOW_PLACEHOLDER=OFF']
        if a.jobs:
            cmd += ['-j', str(a.jobs)]
        if self.ctx.run(cmd):
            raise Stop('the build failed: nothing is released', 1)


@contextlib.contextmanager
def surroundings(found, dirty, jobs):
    """What the environment says to every program of the release: no language, time zone or time of this computer."""
    values = {'LC_ALL': 'C', 'TZ': 'UTC', 'SOURCE_DATE_EPOCH': str(max(s.epoch for s in found)),
              'KW_SOURCE_ID': found[0].commit, 'KW_SOURCE_FLAGS': str(ident.DIRTY if dirty else 0)}
    if jobs:                                        # for the programs that take the number from here
                                                    # 여기서 번호를 가져가는 프로그램용
        values['CMAKE_BUILD_PARALLEL_LEVEL'] = str(jobs)
    before = {k: os.environ.get(k) for k in [*values, 'KW_APP']}
    os.environ.update(values)
    os.environ.pop('KW_APP', None)                  # it names the application itself, not its copy
                                                    # 사본 대신 애플리케이션 자체를 가리킨다.
    try:
        yield values
    finally:
        for name, value in before.items():
            os.environ.pop(name, None)
            if value is not None:
                os.environ[name] = value


# ---- what a build left
# 빌드 결과

def read(path):
    try:
        with open(path, 'rb') as f:
            return f.read()
    except OSError as e:
        raise Stop(f'the build left no {os.path.basename(path)}: {e.strerror}', 1) from None


def packed(folder, name, epoch):
    """A directory as .tar.gz whose bytes depend on names and contents only."""
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode='w', format=tarfile.PAX_FORMAT) as tar:
        for here, dirs, files in os.walk(folder):
            dirs.sort()
            for file in sorted(files):
                path = os.path.join(here, file)
                data = read(path)
                entry = tarfile.TarInfo(f'{name}/{os.path.relpath(path, folder)}')
                entry.size, entry.mtime, entry.mode = len(data), epoch, 0o755 if os.access(path, os.X_OK) else 0o644
                tar.addfile(entry, io.BytesIO(data))
    out = io.BytesIO()
    with gzip.GzipFile(filename='', mode='wb', fileobj=out, mtime=0) as f:
        f.write(raw.getvalue())
    return out.getvalue()


def cache_value(tree, name):
    m = re.search(rf'^{name}:\w+=(.+)$', read(os.path.join(tree, 'CMakeCache.txt')).decode(errors='replace'), re.M)
    if not m:
        raise Stop(f'{tree}: its CMakeCache.txt does not name {name}', 1)
    return m.group(1)


def first_line(cmd):
    status, text = capture(cmd)
    if status:
        raise Stop(f'{cmd[0]}: {text.strip()[-200:]}')
    return text.split('\n', 1)[0].strip()


def toolchain(compiler):
    proper, linker = (first_line([compiler, f'-print-prog-name={name}']) for name in ('cc1', 'ld'))
    proper = proper if os.path.isfile(proper) else shutil.which(proper) or compiler         # clang has no program of its own
        # clang에는 자체 프로그램이 없다.
    return {'cc': first_line([compiler, '--version']), 'cc_sha256': hashlib.sha256(read(proper)).hexdigest(),
            'ld': first_line([linker, '--version']), 'cmake': re.sub(r'^\D*', '', first_line(['cmake', '--version'])),
            'python': '.'.join(map(str, sys.version_info[:3]))}


def portable_map(data, copy, compiler):
    """A map file names input files by their paths: those of the copy and of the compiler lose what belongs to this computer."""
    at_compiler = os.path.dirname(os.path.dirname(os.path.realpath(compiler)))
    for path, name in ((copy.top, '<sources>'), (at_compiler, '<toolchain>'), (os.path.dirname(os.path.dirname(compiler)), '<toolchain>')):
        data = data.replace(path.encode() + b'/', name.encode() + b'/')
    return data


def check_identity(path, a, found, dirty, data):
    """(header, build id as text) of an .img file with the contents `data`. A loader has to take it, and the identity in it must
    be that of this release."""
    header = kwimg.Header(data) if len(data) >= kwimg.PAYLOAD_AT else None
    verdict = kwimg.verify(data, *(header.ids[0] if header else (0,)))
    if verdict.code or verdict.extra:
        raise Stop(f'{path}: no loader would take it: {verdict.reason or f"{verdict.extra} bytes behind the image"}', 1)
    who = ident.in_bytes(data[kwimg.PAYLOAD_AT:kwimg.PAYLOAD_AT + header.payload_size])
    if not who:
        raise Stop(f'{path}: holds no identity. A released image needs the component diag in its list COMPONENTS', 1)
    want = (a.image_version, int(found[0].commit[:8], 16), ident.DIRTY if dirty else 0)
    if (who.image_version, who.source_id, who.flags & (ident.DIRTY | ident.NO_SOURCE)) != want or header.version != who.image_version:
        raise Stop(f'{os.path.basename(path)}: the image says version {who.image_version}, source {who.source_id:08x}, flags '
                   f'{who.flags:#x}: not what is released', 1)
    return header, who.build_id.hex()


class Files:
    """The files of the release: {path in the directory: contents}."""

    def __init__(self):
        self.data, self.by_content = {}, {}

    def add(self, board, name, data):
        """Returns the path. The same file of an earlier board is stored once."""
        path = self.by_content.setdefault((name, data), f'{board}/{name}')
        self.data[path] = data
        return path


def collect(copy, a, names, targets, found, dirty):
    """(Files, the "boards" of the manifest, [size.json], compiler) of one build."""
    epoch, files, table, sizes, compiler = max(s.epoch for s in found), Files(), [], [], None
    known = boards.load(copy.ctx)
    for board in names:
        tree = copy.ctx.tree(board)
        top = os.path.join(tree, 'images')
        measured = {i: os.path.join(top, i, 'size.json') for i in sorted(os.listdir(top) if os.path.isdir(top) else [])}
        images = {i: path for i, path in measured.items() if os.path.exists(path)}
        modules = {}                                # name: (image, its size.json)
        for image in measured:
            folder = os.path.join(top, image, 'modules')
            for file in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
                if file.endswith('.size.json'):
                    modules[file[:-10]] = image, os.path.join(folder, file)
        for name in targets:
            if name not in images and name not in modules:
                raise Stop(f'{board}: "{name}" is neither an image nor a module of an image', 1)
        if targets:
            images = {i: images[i] for i in images if i in targets}
            modules = {m: modules[m] for m in modules if m in targets}
        for name, (image, _) in modules.items():
            if image not in images:
                raise Stop(f'module {name} is for the firmware {image}: release both (--image {image})', 1)
        if not images:
            raise Stop(f'{board}: no image was built', 1)
        compiler = cache_value(tree, 'CMAKE_C_COMPILER')
        row = {'board': board, 'chain': known[board].chain, 'soc_chain': known[board].soc_chain, 'images': [], 'modules': []}
        for image, path in images.items():
            size = json.loads(read(path))
            row.update(cpu=size['cpu'], placeholder=size['placeholder'])
            at = os.path.join(top, image)
            img = os.path.join(at, f'{image}.img')
            data = read(img)
            header, build_id = check_identity(img, a, found, dirty, data)
            store = {
                'img': (f'{image}.img', data),
                'bin': (f'{image}.bin', read(os.path.join(at, f'{image}.bin'))),
                'elf': (f'{image}.elf', read(os.path.join(at, f'{image}.elf'))),
                'map': (f'{image}.map', portable_map(read(os.path.join(at, f'{image}.map')), copy, compiler)),
                'config': (f'{image}.autoconf.h', read(os.path.join(at, 'kw_autoconf.h'))),
                'devicetree': (f'{image}.devicetree.json', read(os.path.join(at, 'gen', 'devicetree_generated.json')))}
            sdk = os.path.join(at, 'sdk')
            if os.path.exists(os.path.join(sdk, 'exports.keys')):
                check_paths({f'{image}-sdk/{os.path.relpath(os.path.join(here, f), sdk)}': read(os.path.join(here, f))
                             for here, _, inside in os.walk(sdk) for f in inside}, copy.top)
                store['sdk'] = f'{image}-sdk.tar.gz', packed(sdk, f'{image}-sdk', epoch)
            row['images'].append({
                'name': image, 'version': header.version, 'build_id': build_id,
                'cpu_kind': header.cpu, 'min_bl1': header.min_bl1, 'min_rom': header.min_rom,
                'runs_on': [{'chip': f'0x{chip:04x}', 'board': f'0x{number:04x}'} for chip, number in header.ids[:header.n_ids]],
                'load': {'addr': f'0x{header.load_addr:08x}', 'bytes': header.payload_size},
                'sizes': {k: size['sizes'][k] for k in CATEGORIES},
                'files': {role: files.add(board, name, data) for role, (name, data) in store.items()}})
            sizes.append(path)
        for name, (_, path) in modules.items():
            found_at = [os.path.join(here, f'{name}.kwm') for here, _, inside in os.walk(tree) if f'{name}.kwm' in inside]
            if len(found_at) != 1:
                raise Stop(f'{board}: {len(found_at)} files {name}.kwm in the build tree', 1)
            row['modules'].append({'name': name, 'file': files.add(board, f'modules/{name}.kwm', read(found_at[0])),
                                   'cpu_kind': json.loads(read(path))['cpu_kind']})
            sizes.append(path)
        table.append(row)
    return files, table, sizes, compiler


def difference(one, two):
    """The first place where two builds differ, as text; None: nowhere. {name: contents}."""
    for name in sorted(one.keys() | two.keys()):
        a, b = one.get(name), two.get(name)
        if a is None or b is None:
            return f'{name} exists in one build only'
        if a != b:
            at = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))
            return f'{name} differs from byte {at} ({at:#x}) on, {len(a)} and {len(b)} bytes'
    return None


def compared(copy, files, sizes):
    """Everything that two builds must agree in: the files of the release and the reports of the sizes."""
    return {**files.data, **{os.path.relpath(path, copy.ctx.source): read(path) for path in sizes}}


def check_paths(data, top):
    """Refuses a file that names a temporary directory, or a text file that names the home directory."""
    places = {top}
    home = {p for p in (os.path.expanduser('~'), os.path.realpath(os.path.expanduser('~'))) if os.path.isabs(p) and p != '/'}
    for name, contents in sorted(data.items()):
        for path in sorted(places | (home if b'\0' not in contents else set())):
            if re.search(re.escape(path.encode()) + rb'(?![\w.-])', contents):
                raise Stop(f'{name} holds a path of this computer: {path}', 1)


# ---- checks, signature, documents
# 검사, 서명, 문서

def host_tests(ctx, a, log):
    """Runs the host tests of the first copy. Returns "passed N of N"."""
    own = Context(ctx.root, None, ctx.roots, ctx.dry, ctx.quiet)            # an application has no host tests
        # 애플리케이션에는 호스트 테스트가 없다.
    tree = own.configure('sim')
    jobs = ['-j', str(a.jobs)] if a.jobs else []
    status = own.run(['cmake', '--build', own.path(tree), '--target', 'check', *jobs], log=log)
    if own.dry:
        return 'skipped'
    m = re.search(r'(\d+) tests? failed out of (\d+)', read(log).decode(errors='replace'))
    if status or not m or int(m.group(1)):
        raise Stop('the host tests failed: nothing is released', 1)
    return f'passed {m.group(2)} of {m.group(2)}'


def port_check(copy, board, files):
    """Compares the port with the contract. Returns the counts as text. Last of all: it may configure the tree anew."""
    ctx = copy.ctx
    cmd = [*ctx.python('kw'), *(['--app', ctx.app] if ctx.app else []), *(w for r in ctx.roots for w in ('--root', r)),
           'port', 'check', board]
    ctx.must(cmd)
    data = read(os.path.join(ctx.tree(board), 'port-check.json')).replace(copy.top.encode() + b'/', b'')
    files.data[f'{board}/port-check.json'] = data
    counts = json.loads(data)['counts']
    return ', '.join(f'{k} {counts[k]}' for k in ('DONE', 'PLACEHOLDER', 'SKIP', 'MISSING') if counts.get(k))


def sign(copy, a, files, table, scratch):
    """Packs every image again, with the signature that the program of --sign-cmd makes."""
    done = set()
    for row in table:
        for image in row['images']:
            path = image['files']['img']
            if path in done:
                continue
            done.add(path)
            at = os.path.join(copy.ctx.tree(row['board']), 'images', image['name'])
            facts = {k: v['value'].rstrip('uU') for k, v in boards.facts_of(at, {}).items()}
            header = kwimg.Header(files.data[path])
            signed, sig, out = (os.path.join(scratch, name) for name in ('signed', 'sig', 'image'))
            for old in (signed, sig):
                with contextlib.suppress(FileNotFoundError):
                    os.unlink(old)
            pack = copy.ctx.python('kwimg.py', 'pack', os.path.join(at, f'{image["name"]}.elf'), '-o', out, '--cpu', row['cpu'],
                                   *(w for chip, board in header.ids[:header.n_ids] for w in ('--id', f'{chip}:{board}')),
                                   '--version', str(header.version), '--min-bl1', str(header.min_bl1),
                                   '--min-rom', str(header.min_rom), '--rollback', str(header.rollback), '--stamp', str(header.stamp),
                                   '--code-ram', f'{facts["KW_DT_CODE_RAM_BASE"]}:{facts["KW_DT_CODE_RAM_SIZE"]}',
                                   '--loader-size', facts['KW_DT_LOADER_RAM_SIZE'],
                                   '--data-ram', f'{facts["KW_DT_DATA_RAM_BASE"]}:{facts["KW_DT_DATA_RAM_SIZE"]}',
                                   '--sig-size', str(a.sig_size))
            copy.ctx.must([*pack, '--to-sign', signed])
            copy.ctx.must([word.replace('{signed}', signed).replace('{sig}', sig) for word in shlex.split(a.sign_cmd)],
                          limit=SIGN_LIMIT)
            size = os.path.getsize(sig) if os.path.exists(sig) else 0
            if size != a.sig_size:
                raise Stop(f'{path}: --sign-cmd wrote a signature of {size} bytes, --sig-size says {a.sig_size}', 1)
            copy.ctx.must([*pack, '--sig', sig])
            files.data[path] = read(out)


def command_text(ctx, a, names):
    """The command for the manifest: what decides about the result, without a path of this computer."""
    words = ['kw', *(['--app', '.'] if ctx.app else []), *(w for n, _ in enumerate(ctx.roots) for w in ('--root', f'root{n}')), 'release']
    words += ['--family', a.family] if a.family else names
    words += ['--image-version', str(a.image_version), *(w for i in a.image for w in ('--image', i))]
    words += [f'--{key.replace("_", "-")}' for key in ('allow_dirty', 'allow_placeholder', 'skip_tests', 'once') if getattr(a, key)]
    if a.sign_cmd:
        words += ['--sign-cmd', '...', '--sig-size', str(a.sig_size)]
    return shlex.join(words)


def version_text(root):
    text = read(os.path.join(root, 'include', 'kw', 'kw_version.h')).decode()
    found = dict(re.findall(r'^#define KW_VERSION_(MAJOR|MINOR|PATCH|EXTRA)\s+"?([^"\s]*)', text, re.M))
    return '{MAJOR}.{MINOR}.{PATCH}{EXTRA}'.format(**{'EXTRA': '', **found})


def described(source, dirty):
    return {'commit': source.commit, 'describe': source.describe, 'dirty': dirty, 'epoch': source.epoch}


def sums(data):
    return ''.join(f'{hashlib.sha256(contents).hexdigest()}  {name}\n' for name, contents in sorted(data.items())).encode()


def write_all(out, data):
    """The whole directory or nothing: it gets its name when it is complete."""
    parent = os.path.dirname(out)
    os.makedirs(parent, exist_ok=True)
    staging = tempfile.mkdtemp(prefix='.kw-release-', dir=parent)
    try:
        for name, contents in data.items():
            path = os.path.join(staging, name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'wb') as f:
                f.write(contents)
        os.chmod(staging, 0o755)
        os.rename(staging, out)
    except BaseException:
        shutil.rmtree(staging, ignore_errors=True)
        raise


# ---- the command
# 명령

def check_arguments(ctx, a):
    """What can be refused without looking at the sources. Returns the boards."""
    if not a.image and not ctx.app:
        raise Stop('name the images: --image NAME. Only an application (--app) is released with all it has')
    if not 0 < a.image_version < 1 << 32:
        raise Stop('--image-version: 1 to 4294967295')
    if bool(a.sign_cmd) != bool(a.sig_size):
        raise Stop('--sign-cmd and --sig-size belong together')
    if a.sign_cmd and ('{signed}' not in a.sign_cmd or '{sig}' not in a.sign_cmd):
        raise Stop('--sign-cmd needs {signed}, the file that it reads, and {sig}, the file that it writes')
    if a.sig_size and a.sig_size > kwimg.MAX_SIGNATURE:
        raise Stop(f'--sig-size: at most {kwimg.MAX_SIGNATURE}')
    for name in a.image:
        if not re.fullmatch(r'[A-Za-z0-9_][\w.+-]*', name):
            raise Stop(f'"{name}" is not the name of an image')
    if a.family:
        boards.find(ctx, a.family)
        return build.named(ctx, sorted((n for n, b in boards.load(ctx).items() if a.family in b.chain), key=lambda n: (n != a.family, n)))
    return build.named(ctx, a.board)


def release(ctx, a):
    names = check_arguments(ctx, a)
    ctx.need_app_support()
    targets = list(dict.fromkeys(a.image))
    found = sources(ctx, a)
    dirty = any(s.changes for s in found)
    kw_version = version_text(ctx.root)
    title = f'{a.family or "+".join(names)}-v{a.image_version}-kw{kw_version}{"-dirty" if dirty else ""}'
    out = os.path.abspath(a.output or os.path.join(ctx.source, 'build', 'release', title))
    if os.path.lexists(out):
        raise Stop(f'{out} exists: a release is never replaced', 1)
    notes = read_notes(a.notes) if a.notes else found[1 if ctx.app else 0].notes()
    if a.dry:
        ctx = Context(ctx.root, ctx.app, ctx.roots, True, ctx.quiet)
    with tempfile.TemporaryDirectory(prefix='kw-release-') as scratch, surroundings(found, dirty, a.jobs):
        top = os.path.realpath(scratch)             # the compiler replaces the path by which CMake knows a directory, not a link to it
                                                    # 컴파일러는 디렉터리를 가리키는 링크가 아니라 CMake가 인식한 경로를 치환한다.
        copies = [Copy(ctx, found, os.path.join(top, name)) for name in COPIES[:1 if a.once else 2]]
        built = []
        for copy in copies:
            copy.kwbuild(a, names, targets)
            if not ctx.dry:
                built.append(collect(copy, a, names, targets, found, dirty))
        if ctx.dry:
            if not a.skip_tests:
                host_tests(copies[0].ctx, a, None)
            print(f'would write {ctx.path(out)}')
            return 0
        files, table, sizes, compiler = built[0]
        if len(built) > 1:
            place = difference(compared(copies[0], files, sizes), compared(copies[1], built[1][0], built[1][2]))
            if place:
                raise Stop(f'two builds of the same sources are not the same: {place}', 1)
        checks = {'reproducible': None if a.once else True}
        report = os.path.join(top, 'SIZES.md')
        copies[0].ctx.must(copies[0].ctx.python('kwsize.py', 'report', '--md', '-o', report, *sizes), hide=True)
        files.data['SIZES.md'] = read(report)
        files.data['NOTES.md'] = notes.encode()
        if a.sign_cmd:
            sign(copies[0], a, files, table, top)
        tools = toolchain(compiler)
        checks['port_check'] = {board: port_check(copies[0], board, files) for board in names}
        checks['host_tests'] = 'skipped' if a.skip_tests else host_tests(copies[0].ctx, a, os.path.join(top, 'tests.log'))
        source = described(found[0], dirty)
        manifest = {'format': 1, 'project': 'kw-rtos', 'kw_version': kw_version, 'command': command_text(ctx, a, names), 'source': source,
                    'toolchain': tools, 'checks': checks, 'boards': table,
                    'files': {n: {'sha256': hashlib.sha256(d).hexdigest(), 'bytes': len(d)} for n, d in files.data.items()}}
        if len(found) > 1:                          # the application and the extra roots may have repositories of their own
                                                    # 애플리케이션과 추가 루트가 자체 저장소를 가질 수 있다.
            manifest['more_sources'] = {s.folder: described(s, bool(s.changes)) for s in found[1:]}
        files.data['manifest.json'] = (json.dumps(manifest, sort_keys=True, indent=1, ensure_ascii=False) + '\n').encode()
        check_paths(files.data, top)
        files.data['SHA256SUMS'] = sums(files.data)
        write_all(out, files.data)
    print(f'{ctx.path(out)}: {sum(len(r["images"]) for r in table)} images of {len(table)} boards, '
          f'{"built once" if a.once else "two builds are the same"}, host tests {checks["host_tests"]}')
    return 0


def read_notes(path):
    try:
        with open(path, encoding='utf-8') as f:
            return f.read()
    except (OSError, ValueError) as e:
        raise Stop(f'--notes {path}: {e}') from None
