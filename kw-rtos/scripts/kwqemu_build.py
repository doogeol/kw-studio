#!/usr/bin/env python3
"""Prepare kw-emu-m3 for kw run and check-qemu. The first build fetches a pinned QEMU from Git.

  kwqemu_build.py [--jobs N] [--dir DIR] [--tarball FILE] [--legacy | --frame-irq | --vblank]

The default tree is build/kwqemu. With --dir, also install under DIR/install for standalone use.
--tarball accepts the original QEMU release archive for an offline source tree. See doc/qemu-smp.md.
"""
import argparse
import fcntl
import hashlib
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
DEFAULT = ROOT / 'build' / 'kwqemu'
CUSTOM = ROOT / 'third_party' / 'qemu-kw-emu-m3'
PATCH = CUSTOM / '0001-hw-arm-kw-emu-m3.patch'
VERSION = '11.2.0'
NAME = 'qemu-' + VERSION
JOBS = max(1, (os.cpu_count() or 2) // 2)
URL = 'https://gitlab.com/qemu-project/qemu.git'
REVISION = '88504569ca0b866453260fbc01f7990bbbf40b47'
SHA256 = 'baae6eac4a6dbeffaff194e23f0fe7f72514480071bb2d0f0e9b70c3b4aaded5'
MACHINE = 'kw-emu-m3'
OPTIONS = ['--target-list=arm-softmmu', '--without-default-devices', '--with-devices-arm=kw', '--disable-docs', '--disable-tools',
           '--disable-guest-agent', '--disable-cocoa', '--disable-sdl', '--disable-gtk', '--disable-vnc', '--disable-slirp']


def run(folder, *args):
    subprocess.run(args, cwd=folder, stdin=subprocess.DEVNULL, stdout=sys.stderr, check=True)


def revision(source):
    return subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=source, text=True).strip()


def prepare_source(top, archive):
    parent = top / 'src'
    parent.mkdir(exist_ok=True)
    source = parent / NAME
    if not source.exists():
        # Publish only a complete checkout. An interrupted fetch can be retried.
        # 가져오기가 끝난 소스만 공개한다. 중간에 끊기면 다음 실행에서 다시 받는다.
        with tempfile.TemporaryDirectory(dir=parent) as folder:
            fresh = Path(folder) / NAME
            if archive:
                with archive.open('rb') as f:
                    if hashlib.file_digest(f, 'sha256').hexdigest() != SHA256:
                        raise ValueError(f'{archive}: wrong SHA-256 for {NAME}')
                run(parent, 'tar', '-xf', archive, '-C', folder)
                (fresh / 'kw-archive.sha256').write_text(SHA256)
            else:
                print(f'kwqemu: fetching {NAME} from {URL}', file=sys.stderr, flush=True)
                run(parent, 'git', '-c', 'advice.detachedHead=false', 'clone', '--depth=1', '--branch', 'v' + VERSION,
                    '--single-branch', URL, fresh)
                if revision(fresh) != REVISION:
                    raise ValueError(f'{NAME}: expected Git commit {REVISION}')
            fresh.rename(source)
    if (source / '.git').exists():
        if revision(source) != REVISION:
            raise ValueError(f'{source}: expected Git commit {REVISION}. Keep local changes and use a fresh build directory')
    elif not (source / 'kw-archive.sha256').exists():
        # A tree unpacked by the previous builder already has its patch receipt.
        # 이전 빌드 스크립트가 풀어 둔 트리에는 적용한 패치가 남아 있다.
        if not (archive and (source / 'kw-applied.patch').exists()):
            raise ValueError(f'{source}: missing Git checkout or verified release archive')
    elif (source / 'kw-archive.sha256').read_text() != SHA256:
        raise ValueError(f'{source}: expected archive SHA-256 {SHA256}')
    if (source / 'VERSION').read_text().strip() != VERSION:
        raise ValueError(f'{source}: expected {NAME}')
    return source


def customize(source):
    applied = source / 'kw-applied.patch'
    if not applied.exists() or applied.read_bytes() != PATCH.read_bytes():
        patch = ['patch', '-p1', '--batch']
        if applied.exists():
            run(source, *patch, '-R', '--dry-run', '-i', applied)
            run(source, *patch, '-R', '-i', applied)
            applied.unlink()
        run(source, *patch, '--forward', '--dry-run', '-i', PATCH)
        run(source, *patch, '--forward', '-i', PATCH)
        shutil.copyfile(PATCH, applied)

    # The actual C files live in this repository. Ninja sees an edit through the link.
    # C 파일은 이 저장소에서 관리한다. Ninja가 링크를 통해 수정을 감지한다.
    files = CUSTOM / 'files'
    for path in files.rglob('*'):
        if path.is_file():
            dest = source / path.relative_to(files)
            dest.parent.mkdir(parents=True, exist_ok=True)
            if not dest.is_symlink():
                dest.symlink_to(path)
            elif dest.resolve() != path.resolve():
                raise ValueError(f'{dest}: unexpected link to {dest.resolve()}')


def check_machine(executable, *, packet=True, frame=False, vblank=False):
    machines = subprocess.check_output([executable, '-M', 'help'], text=True, timeout=60)
    if not re.search(rf'^{MACHINE}\s', machines, re.M):
        raise ValueError(f'{executable} does not support {MACHINE}')
    props = subprocess.check_output([executable, '-M', f'{MACHINE},help'], text=True, timeout=60)
    supported = set(re.findall(r'^\s*([\w-]+)=<bool>(?=\s|$)', props, re.M))
    required = ['ipi-ack']
    if packet or frame or vblank:
        required.append('ipi-packet')
    if frame or vblank:
        required.append('frame-irq')
    if vblank:
        required.append('vblank')
    for name in required:
        if name not in supported:
            raise ValueError(f'{executable}: {MACHINE} lacks {name}. Unset KW_QEMU_SMP to build the in-tree machine')
    return str(executable)


def configure(out, source, prefix):
    """Keep the full configure output, including the failing mkvenv subprocess and its stderr."""
    # kw itself runs on 3.11. QEMU 11.2 needs >= 3.12 and searches versioned
    # interpreters too. Never force a 3.11 kw launcher on its configure script.
    # kw는 3.11에서도 동작한다. QEMU는 3.12 이상이 필요하므로 이때는 자체 검색을 허용한다.
    python = os.environ.get('PYTHON') or (sys.executable if sys.version_info >= (3, 12) else None)
    log = out / 'kw-configure.log'
    cmd = [source / 'configure', f'--prefix={prefix}', *OPTIONS]
    if python:
        python = shutil.which(python) or python
        cmd.append(f'--python={python}')
    with log.open('wb') as f:
        result = subprocess.run(cmd, cwd=out, stdin=subprocess.DEVNULL, stdout=f, stderr=subprocess.STDOUT)
    details = log.read_text(errors='replace')
    print(details, file=sys.stderr, end='')
    if result.returncode:
        if 'venv creation' in details.lower() or 'ensurepip' in details.lower() or "No module named 'venv'" in details:
            selected = re.search(r"^python determined to be '(.+)'$", details, re.M)
            python = selected[1] if selected else python or 'python3.12'
            probe = shlex.join([python, '-B', str(source / 'python/scripts/mkvenv.py'), 'create'])
            print(f'kwqemu: Python {python}. Test venv creation in a fresh directory with:\n'
                  f'  {probe} "$(mktemp -d)/pyvenv"\n'
                  'Check venv and ensurepip for this interpreter (python3-venv on Debian/Ubuntu). '
                  'Set PYTHON to select another interpreter.', file=sys.stderr)
            raise ValueError(f'mkvenv.py failed with {python}. See {log}')
        raise ValueError(f'configure exited with {result.returncode}. See {log}')


def build(top, jobs, archive=None, install=False, *, packet=True, frame=False, vblank=False):
    top.mkdir(parents=True, exist_ok=True)
    with (top / 'build.lock').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        source = prepare_source(top, archive)
        customize(source)
        out, prefix = top / 'build', top / 'install'
        out.mkdir(exist_ok=True)
        if not (out / 'build.ninja').exists():
            configure(out, source, prefix)
        run(out, 'ninja', '--quiet', f'-j{jobs}', 'install' if install else 'qemu-system-arm')
        return check_machine((prefix / 'bin' if install else out) / 'qemu-system-arm', packet=packet, frame=frame, vblank=vblank)


def resolve(top=DEFAULT, jobs=None, archive=None, install=False, *, smp=True, packet=True, frame=False, vblank=False):
    try:
        if not smp and not (top / 'build' / 'qemu-system-arm').exists():
            system = shutil.which('qemu-system-arm')
            if system:
                return system
        override = os.environ.get('KW_QEMU_SMP') if smp else None
        if override and not install and not archive:
            return check_machine(override, packet=packet, frame=frame, vblank=vblank)
        # A first run can build QEMU as well. Keep the configured job limit for this nested build.
        # 첫 실행 시 QEMU도 빌드할 수 있으므로, 이때도 사용자가 지정한 병렬 작업 수를 넘지 않는다.
        if jobs is None:
            limit = os.environ.get('CMAKE_BUILD_PARALLEL_LEVEL')
            jobs = min(JOBS, int(limit)) if limit else JOBS
        if jobs < 1:
            raise ValueError('QEMU build jobs must be positive (check CMAKE_BUILD_PARALLEL_LEVEL or --jobs)')
        return build(top, jobs, archive, install, packet=packet, frame=frame, vblank=vblank)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f'kwqemu: {error} (see doc/qemu-smp.md)', file=sys.stderr)
        sys.exit(1)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--dir', type=Path)
    parser.add_argument('--tarball', type=Path)
    parser.add_argument('--jobs', type=int, help='override the default of half the CPUs capped by CMAKE_BUILD_PARALLEL_LEVEL')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--legacy', action='store_true', help='require only the original 32-line interrupt interface')
    mode.add_argument('--frame-irq', action='store_true', help='also require the frame timers and VSYNC latch')
    mode.add_argument('--vblank', action='store_true', help='also require the timed display register bank')
    args = parser.parse_args()
    if args.jobs is not None and args.jobs < 1:
        parser.error('--jobs must be positive')
    top = args.dir.resolve() if args.dir else DEFAULT
    archive = args.tarball
    cached = top / (NAME + '.tar.xz')
    if args.dir and not archive and cached.exists():
        archive = cached
    print(resolve(top, args.jobs, archive.resolve() if archive else None, bool(args.dir),
                  packet=not args.legacy, frame=args.frame_irq, vblank=args.vblank))


if __name__ == '__main__':
    main()
