"""kw doctor: which tools this computer has, and what does not work without the missing ones. It installs nothing."""
import json
import os
import re
import shutil
import subprocess

import kwbuild

from . import boards
from .run import Stop, capture, version

# tool: (least version, what needs it)
# 도구별 (최소 버전, 필요한 곳)
TOOLS = {
    'python3': ((3, 11), 'every build and every command'),
    'cmake': ((3, 21), 'every build'),
    'ninja': (None, 'faster builds; without it: Unix Makefiles, trees build/<board>-make'),
    'make': (None, 'every build where Ninja is missing'),
    'cc': (None, 'host tests (board sim)'),
    'arm-none-eabi-gcc': ((10, 3), 'boards with a cortex-* CPU'),
    'arm-none-eabi-addr2line': (None, 'source lines in "kw crash"'),
    'qemu-system-arm': (None, '"kw run" and the tests on the boards qemu_*; nothing else needs it'),
    'RISC-V GCC': (None, 'boards with an rv32* CPU'),
    'clang': (None, 'syntax check of the RISC-V sources where there is no RISC-V GCC'),
    'git': (None, 'commit in the identity of an image, "kw affected --since", "kw release"'),
}


def riscv_names(root):
    """The compilers that the toolchain file looks for."""
    with open(os.path.join(root, 'cmake', 'toolchain', 'riscv.cmake'), encoding='utf-8') as f:
        m = re.search(r'find_program\(CMAKE_C_COMPILER NAMES ([^)]+)\)', f.read())
    return m.group(1).split() if m else []


def probe(names, least):
    """What is known of the first program of these names that answers to --version."""
    row = {'path': None, 'version': None, 'ok': False, 'problem': 'not found'}
    for name in names:
        path = shutil.which(name)
        if not path:
            continue
        status, text = capture([path, '--version'], 20)
        line = text.strip().split('\n', 1)[0]
        row = {'path': path, 'version': None if status else line, 'ok': status == 0, 'problem': ''}
        if status != 0:
            row['problem'] = f'does not run: {line[:100]}'
        elif least and (version(line) or (0, 0)) < least:
            row.update(ok=False, problem='too old: needs {}.{}'.format(*least))
        if row['ok']:
            break
    return row


def examine(ctx):
    """{'tools': {name: row}, 'host': reason or '', 'boards': {name: (state, reason)}}"""
    tools = {name: probe(riscv_names(ctx.root) if name == 'RISC-V GCC' else [name], least) for name, (least, _) in TOOLS.items()}
    missing = [name for name in ('python3', 'cmake') if not tools[name]['ok']]
    if not (tools['ninja']['ok'] or tools['make']['ok']):
        missing.append('ninja or make')
    states = {}
    for board in boards.load(ctx).values():
        need, state = list(missing), 'OK'
        if board.arch == 'sim':
            continue
        if board.arch == 'arm' and not tools['arm-none-eabi-gcc']['ok']:
            need.append('arm-none-eabi-gcc')
        if board.arch == 'riscv' and not tools['RISC-V GCC']['ok']:
            if not need and tools['clang']['ok'] and kwbuild.host_clang_parses_riscv():
                state = 'FRONT END ONLY'
            need.append('RISC-V GCC')
        states[board.name] = ('NOT BUILT' if need and state == 'OK' else state, 'no ' + ', '.join(need) if need else '')
    # A supplied emulator bypasses the on-demand build. Probe it without fetching any sources.
    # 지정한 실행 파일을 사용하면 자동 빌드를 건너뛴다. 소스 다운로드 없이 기능을 확인한다.
    override = os.environ.get('KW_QEMU_SMP')
    if override and states.get('qemu_m3_c16', (None,))[0] == 'OK':
        import kwqemu_build
        try:
            kwqemu_build.check_machine(override)
        except (OSError, ValueError, subprocess.SubprocessError) as error:
            states['qemu_m3_c16'] = ('RUNNER ERROR', f'KW_QEMU_SMP: {error}')
    host = missing + ([] if tools['cc']['ok'] else ['cc'])
    return {'tools': tools, 'host': 'no ' + ', '.join(host) if host else '', 'boards': states}


def doctor(ctx, a):
    required = [b for b in (a.require or '').split(',') if b]
    for name in required:
        boards.find(ctx, name)
    found = examine(ctx)
    bad = [b for b in required if b != 'sim' and found['boards'][b][0] != 'OK']
    if a.json:
        print(json.dumps({'format': 1, 'tools': {n: {**r, 'needed_for': TOOLS[n][1]} for n, r in found['tools'].items()},
                          'host_tests': {'ok': not found['host'], 'reason': found['host']},
                          'boards': {b: {'state': s, 'reason': r} for b, (s, r) in found['boards'].items()}}, indent=1))
    else:
        for name, r in found['tools'].items():
            number = re.search(r'\d+\.[\d.]*\d', r['version'] or '')
            print(f'{name:<24} {number.group() if r["ok"] and number else r["problem"] or "?":<12} {r["path"] or "-"}'
                  f'\n{"":<24} for {TOOLS[name][1]}')
        print()
        for board, (state, reason) in found['boards'].items():
            print(f'{board:<24} {state}{": " + reason if reason else ""}')
        print(f'{"host tests":<24} {"NOT BUILT: " + found["host"] if found["host"] else "OK"}')
    if found['host']:
        raise Stop('the host tests cannot be built here', 1)
    if bad:
        raise Stop(f'required boards that cannot be built here: {" ".join(bad)}', 1)
    return 0
