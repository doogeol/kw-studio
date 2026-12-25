#!/usr/bin/env python3
"""Builds and tests BL1 for every board with several releases of arm-none-eabi-gcc.

usage: toolchains.py [--work DIR] [--board NAME] [--no-tests] [--host] [--jobs N] TOOLCHAIN ...

A TOOLCHAIN is a directory with bin/arm-none-eabi-gcc. For each one, and for each board that has a preset for a Cortex-M, the
program configures and builds a directory of its own, <DIR>/<version>/<board>, and runs its tests. It prints a line for each: bytes
of the image, the first digits of the SHA-256 of bl1.bin, how the tests ended. A warning is a failure, also one of CMake or the
assembler, which stop no build.

--work      where the build directories go; they stay there. Default: a temporary directory that is removed at the end
--board     only this board; may be repeated
--no-tests  build only; the build itself checks sizes and instructions
--host      also the test of the preset "host" that builds BL1 with the cross compiler (tools.variants)
--jobs      processes at a time, default 2

Exit code 0 only when every combination was built and passed. The output of a failed step is in <DIR>/<version>/<board>.log."""
import argparse
import hashlib
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GCC = 'arm-none-eabi-gcc'
HOST_TESTS = r'^tools\.variants$'


class Failed(Exception):
    """A combination did not pass."""


def run(command, seconds, env):
    """Output of the command; one that fails or takes too long is ended with everything it has started."""
    p = subprocess.Popen(command, cwd=ROOT, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         text=True, errors='replace', start_new_session=True)
    try:
        output = p.communicate(timeout=seconds)[0]
    except BaseException as e:
        os.killpg(p.pid, signal.SIGKILL)
        p.wait()
        if isinstance(e, subprocess.TimeoutExpired):
            raise Failed('%s\nno end after %d s' % (' '.join(command), seconds)) from None
        raise
    if p.returncode:
        raise Failed('%s\nended with %d:\n%s' % (' '.join(command), p.returncode, output))
    return output


def boards():
    with open(os.path.join(ROOT, 'CMakePresets.json'), encoding='utf-8') as f:
        presets = json.load(f)['configurePresets']
    return [p['name'] for p in presets if p.get('toolchainFile', '').endswith('/arm-none-eabi.cmake') and
            not p['name'].endswith('-make')]


class Combination:
    """One toolchain and one preset: its build directory and its log."""

    def __init__(self, work, toolchain, version, preset, jobs):
        self.build = os.path.join(work, version, preset)
        self.bin = os.path.join(os.path.realpath(toolchain), 'bin')
        self.env = dict(os.environ, PATH=self.bin + os.pathsep + os.environ.get('PATH', ''))
        self.preset, self.jobs = preset if shutil.which('ninja') else preset + '-make', str(jobs)
        os.makedirs(os.path.dirname(self.build), exist_ok=True)
        shutil.rmtree(self.build, ignore_errors=True)

    def step(self, *command, seconds=7200):
        """Output of the command; the log holds that of all steps."""
        try:
            output = run(command, seconds, self.env)
        except Failed as error:
            with open(self.build + '.log', 'a', encoding='utf-8') as f:
                f.write(str(error))
            raise
        with open(self.build + '.log', 'a', encoding='utf-8') as f:
            f.write(output)
        return output

    def configure(self):
        output = self.step('cmake', '--preset', self.preset, '-B', self.build)
        self.no_warning(output)

    def no_warning(self, output):
        found = [line for line in output.splitlines() if re.search(r'\bwarning\b', line, re.I)]
        if found:
            raise Failed('a warning: ' + found[0])

    def compiler(self):
        """Not the one that another PATH or an old cache names."""
        folder = os.path.join(self.build, 'CMakeFiles')
        for name in os.listdir(folder):
            path = os.path.join(folder, name, 'CMakeCCompiler.cmake')
            if os.path.exists(path):
                with open(path, encoding='utf-8') as f:
                    used = re.search(r'set\(CMAKE_C_COMPILER "([^"]*)"\)', f.read())[1]
                if os.path.realpath(shutil.which(used, path=self.env['PATH'])) != os.path.realpath(os.path.join(self.bin, GCC)):
                    raise Failed('the build uses ' + used)

    def tests(self, *choice):
        output = self.step('ctest', '--test-dir', self.build, '--output-on-failure', '--no-tests=error', '-j', self.jobs, *choice,
                           seconds=14400)
        skipped = len(re.findall(r'\*\*\*Skipped', output))
        return re.search(r'\d+% tests passed.*', output)[0] + (', %d SKIPPED' % skipped if skipped else '')

    def bl1(self, with_tests):
        self.configure()
        self.compiler()
        output = self.step('cmake', '--build', self.build, '-j', self.jobs)
        self.no_warning(output)
        used = re.search(r'^image +(\d+),', output, re.M)[1]
        with open(os.path.join(self.build, 'bl1.bin'), 'rb') as f:
            digest = hashlib.sha256(f.read()).hexdigest()[:12]
        return '%5s bytes  %s  %s' % (used, digest, self.tests() if with_tests else 'not tested')

    def host(self):
        self.configure()
        return self.tests('-R', HOST_TESTS)


def main():
    p = argparse.ArgumentParser(description='Builds and tests BL1 for every board with several toolchains.')
    p.add_argument('--work', metavar='DIR')
    p.add_argument('--board', action='append', metavar='NAME', choices=boards())
    p.add_argument('--no-tests', action='store_true')
    p.add_argument('--host', action='store_true')
    p.add_argument('--jobs', type=int, default=2)
    p.add_argument('toolchain', nargs='+')
    a = p.parse_args()
    signal.signal(signal.SIGTERM, lambda number, frame: sys.exit('stopped by a signal'))
    for toolchain in a.toolchain:
        if not os.access(os.path.join(toolchain, 'bin', GCC), os.X_OK):
            sys.exit('toolchains.py: no bin/%s in %s' % (GCC, toolchain))
    work = os.path.abspath(a.work) if a.work else tempfile.mkdtemp(prefix='toolchains-')
    failed = 0
    try:
        for toolchain in a.toolchain:
            version = subprocess.run([os.path.join(toolchain, 'bin', GCC), '-dumpfullversion'], check=True, capture_output=True,
                                     text=True).stdout.strip()
            for name in (a.board or boards()) + (['host'] if a.host else []):
                one = Combination(work, toolchain, version, name, a.jobs)
                if os.path.exists(one.build + '.log'):
                    os.remove(one.build + '.log')
                try:
                    result = one.host() if name == 'host' else one.bl1(not a.no_tests)
                except Failed as error:
                    failed += 1
                    result = 'FAILED: ' + (str(error) if not a.work else str(error).splitlines()[0] + ': see ' + one.build + '.log')
                print('%-8s %-10s %s' % (version, name, result), flush=True)
    finally:
        if not a.work:
            shutil.rmtree(work, ignore_errors=True)
    if failed:
        sys.exit('toolchains.py: %d combinations failed' % failed)


if __name__ == '__main__':
    main()
