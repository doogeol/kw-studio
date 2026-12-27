#!/usr/bin/env python3
"""Does tests/target/drv find a defect in the drivers that it runs? Each row plants one in one source file, compiles that with the
exact command line of the image drv_1, links the image again and runs it as run_drv.py does: the run has to fail.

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

# what is wrong, image, file, text, text in its place, -
# 잘못된 점, 이미지, 파일, 원문, 대체문, - 순이다.
DEFECTS = [
    ('a clock is never switched off', 'drv_1', 'drivers/clock/clk_reg.c', 'if (r->gate_reg != CLK_REG_NO_REG)\n',
     'if (r->gate_reg != CLK_REG_NO_REG && on != 0u)\n', None),
    ('the UART takes bytes for which its FIFO has no room', 'drv_1', 'drivers/serial/xuart.c',
     'n < len && (kw_reg_read32(base + XUART_STATUS) & XUART_ST_TXNF) != 0u; n++', 'n < len; n++', None),
    ('suspend leaves the clock of the UART on', 'drv_1', 'drivers/serial/xuart.c', '    (void)kw_clk_disable(&cfg->res.clk);\n',
     '    (void)cfg;\n', None),
    ('a program command goes over the border of a page', 'drv_1', 'drivers/flash/spi_nor.c',
     '            n = NOR_PAGE - (off & (NOR_PAGE - 1u));\n            if (n > piece)', '            n = NOR_PAGE;\n            if (n > piece)', None),
    ('the chip select stays on behind a transfer', 'drv_1', 'drivers/spi/xspi.c',
     '    kw_reg_write32(base + XSPI_CTRL, ctrl);\n    return r;', '    kw_reg_write32(base + XSPI_CTRL, ctrl | XSPI_CTRL_CSON);\n    return r;', None),
    ('bytes are stored as a word wherever the buffer begins', 'drv_1', 'drivers/spi/xspi.c',
     '            while (k-- != 0u)\n                *rx++ = (uint8_t)kw_reg_read32(base + XSPI_DATA);',
     '            while (k-- != 0u) {\n                *(volatile uint32_t *)(uintptr_t)rx = kw_reg_read32(base + XSPI_DATA);\n                rx++;\n            }', None),
    ('the bus API takes the chip select of a flash', 'drv_1', 'drivers/spi/spi_core.c', '    if (!KW_GUARD_CHECK(SPI_ENTRY, ',
     '    if (cfg->hz == 1u && !KW_GUARD_CHECK(SPI_ENTRY, ', None),
    ('the controller takes a caller that does not hold the bus', 'drv_1', 'drivers/spi/spi_core.c', '    if (KW_GUARD_CHECK(SPI_HELD, 0))',
     '    if (KW_GUARD_CHECK(SPI_HELD, bus != NULL))', None),
    ('the controller lets anybody start it anew', 'drv_1', 'drivers/spi/spi_core.c', 'SPI_LIFE, kw_dt_spi_flash_cs(bus) != 0u && (',
     'SPI_LIFE, kw_dt_spi_flash_cs(bus) != 0u || (', None),
    ('the controller asks nobody before it selects a flash', 'drv_1', 'drivers/spi/spi_core.c', '    if (KW_GUARD_CHECK(SPI_ISSUE, open))',
     '    if (KW_GUARD_CHECK(SPI_ISSUE, open || cs == 0u))', None),
    ('the interrupt of the timer is not cleared', 'drv_1', 'drivers/timer/xtimer.c',
     '    wr(base, XTIMER_STATUS, XTIMER_STATUS_MATCH);\n    cb = d->cb;', '    cb = d->cb;', None),
    ('the watchdog is fed with a wrong value', 'drv_1', 'drivers/watchdog/xwdt.c', '    if (r == KW_OK)\n        wr(base_of(dev), XWDT_FEED, XWDT_FEED_VALUE);\n    kw',
     '    if (r == KW_OK)\n        wr(base_of(dev), XWDT_FEED, XWDT_FEED_VALUE + 1u);\n    kw', None),
    ('a copy by DMA leaves out its last word', 'drv_1', 'drivers/dma/pl080.c', '    uint32_t units = x->len >> wl;', '    uint32_t units = (x->len >> wl) - 1u;', None),
    ('the driver of the DMA controller starts a transfer for anybody', 'drv_1', 'drivers/dma/dma_core.c', 'DMA_PASS, owner != 0u || pass == open)',
     'DMA_PASS, owner <= 1u || pass == open)', None),
    ('a transfer may end at a register of a controller with a flash', 'drv_1', 'drivers/dma/dma_core.c',
     '#define DMA_CLOSED  1u ', '#define DMA_CLOSED  0u ', None),
    ('anybody may start a flash anew', 'drv_1', 'drivers/spi/spi_core.c', 'SPI_LIFE, mine && (', 'SPI_LIFE, mine || (', None),
    ('anybody may start the DMA controller anew', 'drv_1', 'drivers/dma/dma_core.c', 'DMA_LIFE, i < KW_DT_NUM_DEVICES && (', 'DMA_LIFE, i < KW_DT_NUM_DEVICES || (', None),
    ('a stop takes any number for a channel', 'drv_1', 'drivers/dma/pl080.c', 
     '    if (KW_DMA_SLOT(PL080_ANY_CLOSED, dev, chan, PL080_SLOTS) != KW_OK)\n        return KW_EGUARD;\n', '', None),
    ('the door of the SPI controllers opens another register', 'drv_dma', 'drivers/dma/dma_core.c', 'g->reg == reg && ', 'g->reg != reg && ', None),
]


def main(args):
    if len(args) < 3:
        print(__doc__)
        return 2
    stub, tree, compiler, only = args[0], os.path.abspath(args[1]), args[2], [int(n) for n in args[3:]]
    missed = 0
    for i, row in enumerate(DEFECTS):
        if only and i not in only:
            continue
        with tempfile.TemporaryDirectory(prefix='kwplant-') as out:
            elf = planted.plant(tree, compiler, row, False, out)
            r = subprocess.run([sys.executable, '-B', os.path.join(HERE, 'run_drv.py'), stub, elf, '--out', out, '--cc', compiler], capture_output=True,
                               text=True)
        if r.returncode == 77:
            print(r.stdout.strip())
            return 77
        found = r.returncode == 1 and 'FAILED' in r.stdout                      # by the test, not by an accident of the runner
            # 실행기의 우연한 오류가 아니라 테스트에서 잡아야 한다.
        missed += not found
        lines = (r.stdout if found else r.stdout + r.stderr[-600:]).strip().split('\n')
        print(f'{"noticed" if found else "MISSED "} {i} {row[0]}: {lines[0].strip()[:140]}', flush=True)
    return 1 if missed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
