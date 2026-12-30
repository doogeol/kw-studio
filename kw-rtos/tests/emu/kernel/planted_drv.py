#!/usr/bin/env python3
"""Does tests/target/drv find a defect in the drivers that it runs? Each row plants one in one source file, compiles that with the
exact command line of the image, links the image again and runs run_drv.py. Check a clean link of each image first.
The defect has to produce the expected functional failure. A stack overrun or a timeout alone does not count.

  planted_drv.py STUB BUILD-TREE COMPILER [ROW...]        ROW: numbers of the rows to run; default: all

Nothing in the build tree changes. Exit status: 0 every defect was noticed, 1 one was not, 2 a row does not fit the source any
more, 77 no host compiler for the models."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'qemu'))
import planted                                                                  # noqa: E402

# what is wrong, image, file, text, text in its place, expected diagnostic
# 잘못된 점, 이미지, 파일, 원문, 대체문, 예상 오류 메시지 순이다.
EXIT = 'kwemu: exit code 0x'
DEFECTS = [
    ('a clock is never switched off', 'drv_1', 'drivers/clock/clk_reg.c', 'if (r->gate_reg != CLK_REG_NO_REG)\n',
     'if (r->gate_reg != CLK_REG_NO_REG && on != 0u)\n', 'gates 0x'),
    ('the UART takes bytes for which its FIFO has no room', 'drv_1', 'drivers/serial/xuart.c',
     'n < len && (kw_reg_read32(base + XUART_STATUS) & XUART_ST_TXNF) != 0u; n++', 'n < len; n++', 'lines on the UART:'),
    ('suspend leaves the clock of the UART on', 'drv_1', 'drivers/serial/xuart.c', '    (void)kw_clk_disable(&cfg->res.clk);\n',
     '    (void)cfg;\n', 'gates 0x'),
    ('a program command goes over the border of a page', 'drv_1', 'drivers/flash/spi_nor.c',
     '            n = NOR_PAGE - (off & (NOR_PAGE - 1u));\n            if (n > piece)', '            n = NOR_PAGE;\n            if (n > piece)', EXIT),
    ('the chip select stays on behind a transfer', 'drv_1', 'drivers/spi/xspi.c',
     '    kw_reg_write32(base + XSPI_CTRL, ctrl);\n    return r;', '    kw_reg_write32(base + XSPI_CTRL, ctrl | XSPI_CTRL_CSON);\n    return r;', EXIT),
    ('bytes are stored as a word wherever the buffer begins', 'drv_1', 'drivers/spi/xspi.c',
     '            while (k-- != 0u)\n                *rx++ = (uint8_t)kw_reg_read32(base + XSPI_DATA);',
     '            while (k-- != 0u) {\n                *(volatile uint32_t *)(uintptr_t)rx = kw_reg_read32(base + XSPI_DATA);\n                rx++;\n            }', EXIT),
    ('the bus API takes the chip select of a flash', 'drv_1', 'drivers/spi/spi_core.c', '    if (!KW_GUARD_CHECK(SPI_ENTRY, ',
     '    if (cfg->hz == 1u && !KW_GUARD_CHECK(SPI_ENTRY, ', EXIT),
    ('the controller takes a caller that does not hold the bus', 'drv_1', 'drivers/spi/spi_core.c', '    if (KW_GUARD_CHECK(SPI_HELD, 0))',
     '    if (KW_GUARD_CHECK(SPI_HELD, bus != NULL))', EXIT),
    ('the controller lets anybody start it anew', 'drv_1', 'drivers/spi/spi_core.c', 'SPI_LIFE, kw_dt_spi_flash_cs(bus) != 0u && (',
     'SPI_LIFE, kw_dt_spi_flash_cs(bus) != 0u || (', EXIT),
    ('the controller asks nobody before it selects a flash', 'drv_1', 'drivers/spi/spi_core.c', '    if (KW_GUARD_CHECK(SPI_ISSUE, open))',
     '    if (KW_GUARD_CHECK(SPI_ISSUE, open || cs == 0u))', EXIT),
    ('the interrupt of the timer is not cleared', 'drv_1', 'drivers/timer/xtimer.c',
     '    wr(base, XTIMER_STATUS, XTIMER_STATUS_MATCH);\n    cb = d->cb;', '    cb = d->cb;', 'kwemu: TIM0 callbacks '),
    ('the watchdog is fed with a wrong value', 'drv_1', 'drivers/watchdog/xwdt.c', '    if (r == KW_OK)\n        wr(base_of(dev), XWDT_FEED, XWDT_FEED_VALUE);\n    kw',
     '    if (r == KW_OK)\n        wr(base_of(dev), XWDT_FEED, XWDT_FEED_VALUE + 1u);\n    kw', EXIT),
    ('a copy by DMA leaves out its last word', 'drv_1', 'drivers/dma/pl080.c', '    uint32_t units = x->len >> wl;', '    uint32_t units = (x->len >> wl) - 1u;', EXIT),
    ('the driver of the DMA controller starts a transfer for anybody', 'drv_1', 'drivers/dma/dma_core.c', 'DMA_PASS, owner != 0u || pass == open)',
     'DMA_PASS, owner <= 1u || pass == open)', EXIT),
    ('a transfer may end at a register of a controller with a flash', 'drv_1', 'drivers/dma/dma_core.c',
     '#define DMA_CLOSED  1u ', '#define DMA_CLOSED  0u ', EXIT),
    ('anybody may start a flash anew', 'drv_1', 'drivers/spi/spi_core.c', 'SPI_LIFE, mine && (', 'SPI_LIFE, mine || (', EXIT),
    ('anybody may start the DMA controller anew', 'drv_1', 'drivers/dma/dma_core.c', 'DMA_LIFE, i < KW_DT_NUM_DEVICES && (', 'DMA_LIFE, i < KW_DT_NUM_DEVICES || (', EXIT),
    ('a stop takes any number for a channel', 'drv_1', 'drivers/dma/pl080.c',
     '    if (KW_DMA_SLOT(PL080_ANY_CLOSED, dev, chan, PL080_SLOTS) != KW_OK)\n        return KW_EGUARD;\n', '', EXIT),
    ('the door of the SPI controllers opens another register', 'drv_dma', 'drivers/dma/dma_core.c', 'g->reg == reg && ', 'g->reg != reg && ', EXIT),
]


def main(args):
    if len(args) < 3:
        print(__doc__)
        return 2
    stub, tree, compiler, only = args[0], os.path.abspath(args[1]), args[2], [int(n) for n in args[3:]]
    if any(i < 0 or i >= len(DEFECTS) for i in only):
        print('unknown defect number')
        return 2

    def run(row):
        with tempfile.TemporaryDirectory(prefix='kwplant-') as out:
            elf = planted.plant(tree, compiler, row, False, out)
            return subprocess.run([sys.executable, '-B', os.path.join(HERE, 'run_drv.py'), stub, elf, '--out', out, '--cc', compiler],
                                  capture_output=True, text=True)

    missed, checked = 0, set()
    for i, row in enumerate(DEFECTS):
        if only and i not in only:
            continue
        if row[1] not in checked:
            # Same compilation and link as the defect, with the original text left in place.
            # 결함을 넣을 때와 같은 방식으로 원문 그대로 컴파일하고 링크한다.
            clean = run((*row[:4], row[3], None))
            if clean.returncode:
                print(f'control {row[1]} failed: {clean.stdout}{clean.stderr[-600:]}')
                return 77 if clean.returncode == 77 else 1
            print(f'control {row[1]} passed', flush=True)
            checked.add(row[1])
        r = run(row)
        if r.returncode == 77:
            print(r.stdout.strip())
            return 77
        found = r.returncode == 1 and 'FAILED' in r.stdout and row[5] in r.stdout
        missed += not found
        lines = (r.stdout if found else r.stdout + r.stderr[-600:]).strip().split('\n')
        print(f'{"noticed" if found else "MISSED "} {i} {row[0]}: {lines[0].strip()[:140]}', flush=True)
    return 1 if missed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
