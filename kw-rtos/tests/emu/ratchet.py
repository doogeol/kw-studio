"""Limits that were measured: bytes, cycles and stack of code that GCC 13.3 made, with little above them, so that a growth of the
source shows. They say nothing about what another compiler makes of the same source: for one, limit() leaves 15 % more, at least 4,
which still finds a function that has gone wrong. With GCC 13.3 every limit is the number that stands in the test."""
import functools
import subprocess

MEASURED_WITH = '13.3.'
MORE = 0.15


@functools.cache
def same_compiler(cc='arm-none-eabi-gcc'):
    r = subprocess.run([cc, '-dumpfullversion'], capture_output=True, text=True, timeout=60)
    return r.stdout.startswith(MEASURED_WITH)


def pick(measured, stated, cc='arm-none-eabi-gcc'):
    """For a figure that the documents state for every compiler: with GCC 13.3 the smaller one that was measured."""
    return measured if same_compiler(cc) else stated


def limit(measured, cc='arm-none-eabi-gcc'):
    return measured if same_compiler(cc) else measured + max(4, int(measured * MORE))
