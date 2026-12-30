"""The devices of tests/target/drv/devices.dtsi for a firmware on scripts/kwemu: their C models (tests/models) at the addresses
and lines that the build has written into devicetree_generated.h."""
import ctypes
import os
import re
import shutil
import subprocess

from kwrun import Image
from run_i2c import Levels

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
CPU_MHZ, INPUT_HZ = 6, 104_000_000                          # KW_CFG_CPU_HZ of the images; the oscillator of devices.dtsi
                                                            # 이미지의 KW_CFG_CPU_HZ와 devices.dtsi의 발진기
GATES, UART, WDT, TIMER = 0x10, 1, 4, 5                     # register of the gates and bits in it
                                                            # 게이트 레지스터와 그 안의 비트
ERASE_US, PAGE_US = 3000, 200                               # shorter than those of the data sheet: the simulator is slow
                                                            # 시뮬레이터가 느려 데이터시트보다 짧게 잡는다.
SOURCES = ('clk_reg_model.c', 'xuart_model.c', 'xspi_model.c', 'xqspi_model.c', 'nor_chip_model.c', 'spi_plain_model.c', 'xwdt_model.c',
           'xtimer_model.c', 'pl080_model.c', 'kw_regfile.c')


def compiler():
    """The compiler of this computer, or None."""
    return next((c for c in (os.environ.get('CC'), 'cc', 'gcc', 'clang') if c and shutil.which(c)), None)


def library(out):
    """The models as a shared library in the directory `out`, or None without a compiler."""
    cc = compiler()
    if not cc:
        return None
    os.makedirs(out, exist_ok=True)
    path = os.path.join(out, f'libdrv-{os.getpid()}.so')
    sources = [os.path.join(ROOT, 'tests', 'models', f) for f in SOURCES] + [os.path.join(ROOT, 'tests/emu/kernel/drv_hw.c')]
    include = ['-I' + os.path.join(ROOT, *d.split('/')) for d in ('include', 'arch/sim', 'tests/models')]
    subprocess.run([cc, '-shared', '-fPIC', '-O1', '-std=c11', '-DKW_CPU_KIND=KW_CPU_KIND_HOST', '-DKW_CFG_SIM_BUS=1',
                    '-DKW_CFG_NUM_CORES=1', *include, *sources, '-o', path], check=True, timeout=120)
    return path


class DrvHw:
    """The models on machine `m`, which runs the image. sim: their host; the names of the devices as in the devicetree."""

    def __init__(self, m, image, lib):
        with open(os.path.join(os.path.dirname(image.path), 'gen', 'devicetree_generated.h'), encoding='utf-8') as f:
            d = {n: int(v, 0) for n, v in re.findall(r'^#define KW_DT_(\w+)\s+(0x[0-9a-fA-F]+|\d+)', f.read(), re.M)}
        self.m, self.sim, self.irq = m, Levels(m, lib, cycles_per_us=CPU_MHZ), {}
        lib = self.lib = self.sim.lib
        for name, result, *args in (
                ('drv_hw_nor_peek', None, 'p', 'u', 'b', 'u'), ('drv_hw_nor_count', 'u', 'p', 'u'),
                ('drv_hw_nor_remove', None, 'p'), ('drv_hw_wdt_expired', 'u', 'p'), ('drv_hw_wdt_feeds', 'u', 'p'),
                ('drv_hw_timer_matches', 'u', 'p'), ('drv_hw_gate_bit', 'u', 'u', 'u'), ('xuart_model_feed', 'u', 'p', 'b', 'u'),
                ('pl080_model_get', 'u', 'p', 'u'), ('xuart_model_room', 'u', 'p'), ('xuart_model_take', 'u', 'p', 'b', 'u'), ('clk_reg_model_get', 'u', 'p', 'u')):
            kind = {'p': ctypes.c_void_p, 'u': ctypes.c_uint32, 'b': ctypes.c_char_p, None: None}
            getattr(lib, name).argtypes, getattr(lib, name).restype = [kind[a] for a in args], kind[result]

        def attach(model, name, params=(), link=()):
            irqs = [d[f'{name}_IRQ']] if f'{name}_IRQ' in d else []
            if irqs:
                self.irq[name] = irqs[0]
            return self.sim.attach(model, d[f'{name}_REG_BASE'], d[f'{name}_REG_SIZE'], irqs=irqs, params=params, link=link)

        self.clkc = attach('clk_reg', 'CLKC')
        self.uart = attach('xuart', 'UART0', [16, 0, lib.drv_hw_gate_bit(GATES, UART), INPUT_HZ], [self.clkc])
        self.nor = [self.sim.attach('board_nor', params=[0, ERASE_US, PAGE_US]) for _ in range(2)]
        # The request lines 4 and 5 (receive, transmit) and 6 of the DMA controller; a firmware without `dmas` leaves them low.
        # DMA 컨트롤러의 요청 라인 4와 5(수신, 송신), 6이다. dmas가 없는 펌웨어에서는 낮은 상태로 유지된다.
        attach('xspi', 'SPI0', [INPUT_HZ, 1, 0, 0, 2 * 4 + 1, 2 * 5 + 1], [self.nor[0], self.sim.attach('board_plain')])
        attach('xqspi', 'QSPI0', [INPUT_HZ, 4, 0, 0, 2 * 6 + 1, 2 * 6 + 1], [self.nor[1]])
        self.wdt = attach('xwdt', 'WDT0', [1, 0, GATES, WDT], [self.clkc])
        self.timer = attach('xtimer', 'TIM0', [0, INPUT_HZ, GATES, TIMER], [self.clkc])
        self.dma = attach('pl080', 'DMA0', [0x80, 0])
        self.output = b''

    def dma_units(self):
        """Units that the DMA controller has written since the start."""
        return self.lib.pl080_model_get(self.dma, 3)            # PL080_COUNT_UNITS
                                                                # PL080_COUNT_UNITS 값

    def feed(self, data):
        """Bytes that arrive at the UART. Returns how many it had room for."""
        n = min(len(data), self.lib.xuart_model_room(self.uart))
        return self.lib.xuart_model_feed(self.uart, bytes(data[:n]), n) if n else 0

    def text(self):
        """All that the UART has sent since the start of the run."""
        part = ctypes.create_string_buffer(4096)
        while n := self.lib.xuart_model_take(self.uart, part, len(part)):
            self.output += part.raw[:n]
        return self.output

    def flash(self, chip, off, n):
        part = ctypes.create_string_buffer(n)
        self.lib.drv_hw_nor_peek(self.nor[chip], off, part, n)
        return part.raw

    def gates(self):
        """The register with the gates of the clocks: bit n is clock n."""
        return self.lib.clk_reg_model_get(self.clkc, GATES)


__all__ = ['CPU_MHZ', 'DrvHw', 'Image', 'compiler', 'library']
