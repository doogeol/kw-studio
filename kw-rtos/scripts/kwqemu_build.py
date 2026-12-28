#!/usr/bin/env python3
"""Builds the QEMU that has machine kw-emu-m3: unpacks the source, applies third_party/qemu-kw-emu-m3 and installs.

  kwqemu_build.py --dir DIR [--tarball FILE] [--jobs N]

DIR gets everything, about 1.8 GB: src/ (source), build/ and install/. No other QEMU of the computer is touched. The archive is
FILE or DIR/qemu-11.2.0.tar.xz; this script downloads nothing. Again with the same DIR it builds only what has changed, also
after a change of the patch. Needs ninja, pkg-config, a C compiler and the headers of glib and pixman (doc/qemu-smp.md).

Exit status: 0 built, 1 a step failed, 2 usage: the archive is missing or another one than the patch is for."""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATCH = os.path.join(ROOT, 'third_party', 'qemu-kw-emu-m3', '0001-hw-arm-kw-emu-m3.patch')
NAME = 'qemu-11.2.0'
SHA256 = 'baae6eac4a6dbeffaff194e23f0fe7f72514480071bb2d0f0e9b70c3b4aaded5'
URL = f'https://download.qemu.org/{NAME}.tar.xz'
MACHINE = 'kw-emu-m3'
OPTIONS = ['--target-list=arm-softmmu', '--without-default-devices', '--with-devices-arm=kw', '--disable-docs', '--disable-tools',
           '--disable-guest-agent', '--disable-cocoa', '--disable-sdl', '--disable-gtk', '--disable-vnc', '--disable-slirp']


def run(command, folder):
    print('$ ' + ' '.join(command), flush=True)
    if subprocess.run(command, cwd=folder, stdin=subprocess.DEVNULL).returncode:
        sys.exit(1)


def sha256(path):
    with open(path, 'rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def read(path):
    try:
        with open(path, 'rb') as f:
            return f.read()
    except FileNotFoundError:
        return None


def patched_source(top, archive):
    """The directory of the source with the patch of today."""
    source = os.path.join(top, 'src', NAME)
    if not os.path.isdir(source):
        if not os.path.exists(archive):
            print(f'{archive} is missing. Get it first:\n  curl -fL -o {archive} {URL}')
            sys.exit(2)
        if sha256(archive) != SHA256:
            print(f'{archive}: its SHA-256 is not that of {NAME}, for which the patch is made: {SHA256}')
            sys.exit(2)
        fresh = os.path.join(top, 'src', 'unpacking')                           # a half unpacked tree never has the final name
        # 풀다가 만 트리는 최종 이름을 갖지 않는다.
        os.makedirs(fresh, exist_ok=True)
        run(['tar', '-xf', archive, '-C', fresh], top)
        os.rename(os.path.join(fresh, NAME), source)
        os.rmdir(fresh)
    version = (read(os.path.join(source, 'VERSION')) or b'').decode().strip()
    if f'qemu-{version}' != NAME:
        print(f'{source} is version {version or "unknown"}, not {NAME}')
        sys.exit(2)
    applied, patch = os.path.join(source, 'kw-applied.patch'), ['patch', '-p1', '--batch', '-i']
    if read(applied) != read(PATCH):
        if os.path.exists(applied):
            run([*patch, applied, '-R'], source)
            os.remove(applied)
        run([*patch, PATCH, '--forward', '--dry-run'], source)
        run([*patch, PATCH, '--forward'], source)
        shutil.copyfile(PATCH, applied)
    return source


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--dir', required=True)
    parser.add_argument('--tarball')
    parser.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2))
    args = parser.parse_args()
    top = os.path.abspath(args.dir)
    missing = [tool for tool in ('ninja', 'pkg-config', 'patch') if not shutil.which(tool)]
    if missing:
        print(f'not installed: {" ".join(missing)} (doc/qemu-smp.md)')
        return 2
    source = patched_source(top, os.path.abspath(args.tarball or os.path.join(top, NAME + '.tar.xz')))
    build, install = os.path.join(top, 'build'), os.path.join(top, 'install')
    os.makedirs(build, exist_ok=True)
    if not os.path.exists(os.path.join(build, 'build.ninja')):
        run([os.path.join(source, 'configure'), f'--prefix={install}', *OPTIONS], build)
    run(['ninja', f'-j{args.jobs}'], build)
    run(['ninja', 'install'], build)
    qemu = os.path.join(install, 'bin', 'qemu-system-arm')
    said = subprocess.run([qemu, '-M', 'help'], capture_output=True, text=True)
    if MACHINE not in said.stdout:
        print(f'{qemu} does not know the machine {MACHINE}: {said.stderr.strip()}')
        return 1
    print(f'\nbuilt. Let the tests and "kw run" find it:\n  export KW_QEMU_SMP={qemu}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
