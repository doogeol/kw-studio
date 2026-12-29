#!/usr/bin/env python3
"""Check the actual bytes loaded by QEMU. Usage: check_smp_vectors.py build/qemu_m3_c16/images"""
from collections import Counter
from pathlib import Path
import struct
import sys

from run_qemu import Image


def check(image, raw):
    """Match the Cortex-M external vector table with the board and the linked handlers."""
    facts, elf = image.facts, image.elf
    ipi = elf.symbol('kw_arm_ipi_isr')
    irq = elf.symbol('kw_arm_irq_entry')
    if image.options['NUM_CORES'] == 1:
        mode, first, count = 'single', facts['KW_DT_NUM_IRQS'], 0
        if ipi is not None:
            raise ValueError(f'{image.name}: IPI handler in a single-core image')
    else:
        mode, first, count = ('packet', 224, 16) if 'KW_DT_IPI_IRQ_COUNT' in facts else ('legacy', 31, 1)
        if facts.get('KW_DT_IRQ_LINES') != first + count or facts.get('KW_DT_IPI_IRQ_COUNT', 1) != count:
            raise ValueError(f'{image.name}: expected {first + count} external IRQs, including {count} IPI lines')
        for cpu in range(count):
            key = 'KW_DT_IPI_IRQ' if cpu == 0 else f'KW_DT_IPI_IRQ_{cpu}'
            if facts.get(key) != first + cpu:
                raise ValueError(f'{image.name}: expected IPI IRQ {first + cpu} for CPU {cpu}')

    lines = first + count
    size = (16 + lines) * 4
    align = max(256, 1 << (size - 1).bit_length())
    addr = elf.symbol('kw_vectors')
    if addr is None or addr % align:
        raise ValueError(f'{image.name}: kw_vectors needs {align}-byte alignment')
    if elf.sizes.get('kw_vectors') != size or len(raw) < size:
        raise ValueError(f'{image.name}: wrong vector size or short binary, need {size} bytes')
    for line, word in enumerate(struct.unpack_from(f'<{lines}I', raw, 64)):
        handler = irq if line < first else ipi
        if handler is None or word != (handler | 1):
            name = 'kw_arm_irq_entry' if line < first else 'kw_arm_ipi_isr'
            raise ValueError(f'{image.name}: IRQ {line} has {word:#010x}, expected Thumb address of {name}')
    return mode, lines


def main(folder):
    seen, total = Counter(), 0
    for path in sorted(folder.glob('*/*.bin')):
        mode, lines = check(Image(str(path.with_suffix('.elf'))), path.read_bytes())
        seen[mode] += 1
        total += lines
    for mode in ('packet', 'legacy', 'single'):
        if not seen[mode]:
            raise ValueError(f'{folder}: no {mode} images, build the complete qemu_m3_c16 board first')
    print(f'{total} external vectors match the linked handlers in {sum(seen.values())} images: {dict(seen)}')


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    try:
        main(Path(sys.argv[1]))
    except (OSError, KeyError, ValueError) as error:
        sys.exit(f'kwqemu: {error}')
