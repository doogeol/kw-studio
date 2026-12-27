"""The chip of soc/emu_m0, or of one derived from it, with an image in code RAM: what `python3 scripts/kwemu` runs. The memory
map, the devices and the kind of CPU follow from the files that the build leaves beside the image."""
import json
import os
import re
import struct

from . import bootstub, devices
from .errors import EmuError
from .machine import Machine

FILL = 0xA5                                             # of RAM before the first start: shows who reads what nobody wrote
                                                        # 첫 기동 전의 RAM 값으로 아무도 쓰지 않은 곳을 누가 읽는지 확인한다.
VECTORS = 48                                            # words of an ARMv6-M vector table
                                                        # ARMv6-M 벡터 테이블의 워드


def build_facts(dt):
    """(facts, options, console) of the image whose gen/devicetree_generated.json is `dt`: numbers KW_DT_*; options without
    KW_CFG_, as numbers where they are some; address of the console, None if the chip has none. The console need not be a
    device of the image: test firmware writes its registers without a driver."""
    with open(dt, encoding='utf-8') as f:
        tree = json.load(f)
    paths = [d['path'] for d in tree['devices'] + tree['hardware']] + [path for path, _ in tree['left_out']]
    console = next((int(m.group(1), 16) for m in (re.search(r'/console@([0-9a-f]+)$', p) for p in paths) if m), None)
    folder = os.path.dirname(os.path.abspath(dt))
    with open(os.path.join(folder, 'devicetree_facts.h'), encoding='utf-8') as f:
        facts = {n: int(v, 0) for n, v in re.findall(r'^#define (KW_DT_\w+)\s+(0x[0-9a-fA-F]+|\d+)', f.read(), re.M)}
    with open(os.path.join(folder, '..', 'kw_autoconf.cmake'), encoding='utf-8') as f:
        text = dict(re.findall(r'set\(CFG_(\w+) "([^"]*)"\)', f.read()))
    return facts, {n: int(v.rstrip('u')) if re.fullmatch(r'-?\d+u?', v) else v for n, v in text.items()}, console


def cpu_of(facts, options):
    """The arguments of Machine() that describe the CPU: that of the devicetree, with what the image was built for. An ARMv6-M
    interrupt controller has 2 priority bits, one of ARMv7-M at least 3."""
    if facts['KW_DT_IRQ_PRIO_BITS'] == 2:
        return {'mpu': bool(options['MPU_STACK_GUARD']), 'vtor': options['VECTOR_MODE'] == 'KW_VECTOR_VTOR'}
    return {'cpu': 'cortex-m3', 'irqs': facts['KW_DT_IRQ_LINES'], 'prio_bits': facts['KW_DT_IRQ_PRIO_BITS'], 'mpu': True,
            'ici': True,                                                        # the frame of a faulting STM says so
                # 결함을 일으킨 STM의 프레임이 이를 나타낸다.
            # Only for an image that needs it: with every other lock the image works on a bus without.
            # 필요한 이미지에만 쓴다. 다른 잠금을 쓰면 이 기능이 없는 버스에서도 이미지가 동작한다.
            'global_monitor': options['ATOMIC_BACKEND'] == 'KW_ATOMIC_NATIVE' and options['NUM_CORES'] > 1}


def relay_rom(share):
    """What the boot contract wants at address 0 of a chip whose CPU cannot move its vector table: every exception goes to
    the handler that the table at the relay word, the first of the shared block, names. Before there is one: BKPT 0xFE."""
    code = struct.pack('<10HI', 0xF3EF, 0x8005,         # mrs  r0, ipsr
                                                        # mrs r0, ipsr 명령
                       0x0080,                          # lsls r0, r0, #2
                                                        # lsls r0, r0, #2 명령
                       0x4903,                          # ldr  r1, =share
                                                        # ldr r1, =share로 share 주소를 읽는다.
                       0x6809,                          # ldr  r1, [r1]
                                                        # ldr r1, [r1] 명령
                       0x2900,                          # cmp  r1, #0
                                                        # cmp r1, #0 명령
                       0xD001,                          # beq  1f
                                                        # beq 1f로 같으면 앞쪽 레이블 1로 분기한다.
                       0x5808,                          # ldr  r0, [r1, r0]
                                                        # ldr r0, [r1, r0]로 r1에 r0을 더한 주소에서 읽는다.
                       0x4700,                          # bx   r0
                                                        # bx r0으로 r0이 가리키는 곳으로 분기한다.
                       0xBEFE, share)                   # 1: bkpt 0xFE
                                                        # 레이블 1에서 bkpt 0xFE를 실행한다.
    return struct.pack(f'<{VECTORS}I', share + 0x100, *[4 * VECTORS | 1] * (VECTORS - 1)) + code


class Chip(Machine):
    """The machine, ready to run from its first start.

    cores: of the chip, default those of the devicetree. fill: byte that RAM holds at first. chip_id: what the information
    block says. bootinfo=False: nothing has run before the firmware, RAM holds the fill where the block would be."""

    def __init__(self, elf, dt, cores=None, fill=FILL, chip_id=0x4B7F, bootinfo=True):
        facts, options, console = build_facts(dt)
        if console is None or 'KW_DT_ROM_BASE' not in facts:
            raise EmuError(f'{elf}: built for a chip without the console of this simulator: only the emu_ boards run here')
        super().__init__(cores or facts['KW_DT_NUM_CPUS'], **cpu_of(facts, options))
        self.facts, self.options, self.chip_id, self.bootinfo = facts, options, chip_id, bootinfo
        share = facts['KW_DT_DATA_RAM_BASE']
        rom = relay_rom(share)
        self.map_rom(facts['KW_DT_ROM_BASE'], rom + b'\xFF' * (facts['KW_DT_ROM_SIZE'] - len(rom)))
        self.map_ram(facts['KW_DT_CODE_RAM_BASE'], facts['KW_DT_CODE_RAM_SIZE'], fill=fill)
        self.map_ram(share, facts['KW_DT_DATA_RAM_SIZE'], fill=fill)
        self.console = devices.Console(console).attach(self)
        devices.Smp(facts['KW_DT_IPI_REG_BASE'], irq=facts['KW_DT_IPI_IRQ']).attach(self)
        self.firmware = self.load_elf(elf)
        if self.firmware.symbol('kw_vectors') is None:
            raise EmuError(f'{elf}: no vector table kw_vectors: this is no image of kw-rtos')
        self.start(bootstub.POWER_ON)

    def start(self, reason):
        """Every core leaves reset; RAM stays. A core that is not core 0 waits in the image until the firmware releases it."""
        self.reset(vector_table=self.firmware.symbol('kw_vectors'))
        if self.bootinfo:
            bootstub.prepare(self, len(self.cores), reason, chip_id=self.chip_id)
