"""Shared by test_posix_abi.py and test_posix_sdk.py: how the compiler is called for the headers of the POSIX layer."""
import os
import re
import shutil

from test_build_system import run
from tooltest import ROOT

GCC = shutil.which('arm-none-eabi-gcc')
HOST_CC = next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang') if c and shutil.which(c)), None)
HEADERS = ('lib/posix/include', 'lib/libc/include')
OPTIONS = ('TIER2', 'THREADS', 'DIR')
# The refusal of an option that has no code yet. Once the calls exist it is gone, and nothing here has to change.
REFUSAL = re.compile(r'#if KW_CFG_POSIX\n#error "KW_CFG_POSIX=1: [^\n]*not implemented yet"\n#endif\n')


def text_of(*names):
    with open(os.path.join(ROOT, *names), encoding='utf-8') as f:
        return f.read()


def cpu_rows():
    """{CPU kind: its compiler flags}, the Arm rows of cmake/kw_cpu.cmake"""
    rows = re.findall(r'kw_cpu_row\((cortex-\w+)\s.*?FLAGS (.*?)\s+(?:ATTRS|\n)', text_of('cmake/kw_cpu.cmake'), re.S)
    return {kind: flags.split() for kind, flags in rows}


def kind_macro(kind):
    """cortex-m4f -> KW_CPU_KIND_CM4F: the row of kw/cpu_kind.h whose comment starts with this name"""
    return re.search(rf'#define (KW_CPU_KIND_\w+)\s+\w+\s+/\* {re.escape(kind)}\s', text_of('include/kw/cpu_kind.h'))[1]


def image_flags():
    """The flags that cmake/kw_image.cmake gives every C source of a target image."""
    text, out = text_of('cmake/kw_image.cmake'), ['-Os']
    for name in ('KW_ALL_FLAGS', 'KW_TARGET_FLAGS', 'KW_C_FLAGS'):
        out += re.search(rf'(?m)^set\({name}\s+(.*?)\)', text)[1].split()
    return out


def module_flags():
    """What cmake/module.cmake adds for an Arm module."""
    text = text_of('cmake/module.cmake')
    return ('-DKW_MODULE_BUILD=1 ' + re.search(r'set\(compile -DKW_MODULE_BUILD=1 (.*?)\)', text, re.S)[1] + ' ' +
            re.search(r'list\(APPEND compile (-mlong-calls.*?)\)', text)[1]).split()


def options_on(folder, on=OPTIONS, files=2):
    """Flags for a source that is compiled with the POSIX layer on. folder: where a copy of the option table may lie."""
    path = os.path.join(folder, 'config', 'kw', 'kw_config.h')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        f.write(REFUSAL.sub('', text_of('include/kw/kw_config.h')))
    return ['-I' + os.path.join(folder, 'config'), '-DKW_CFG_POSIX=1', '-DKW_CFG_FS=1', f'-DKW_CFG_POSIX_FILES={files}', '-DKW_CFG_NUM_CORES=1',
            *(f'-DKW_CFG_POSIX_{name}={int(name in on)}' for name in OPTIONS)]


def includes(*folders):
    return ['-I' + (f if os.path.isabs(f) else os.path.join(ROOT, f)) for f in folders]


def compile_files(cc, flags, sources, folder):
    """Compile the sources, each to an object in `folder` -> (exit status, messages)"""
    r = run([cc, *flags, '-c', *sources], cwd=folder)
    return r.status, r.text
