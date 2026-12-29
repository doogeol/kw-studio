"""From tree + bindings to the devices, tables and facts of one image."""
import difflib
import json
import re

from . import DtError
from .binding import ARRAY_TYPES, DMA_DATA_DIRS, FLASH_CS, INT_TYPES, near
from .stdprops import (cpu_address, index_of, interrupt_list, interrupt_parent, names_for, reg_entries,
                       specifier_list, status, why_disabled)
from .tree import Ref

# Nodes without a binding, and every property that they may have: this file reads them, so nothing else has an effect.
# 바인딩이 없는 노드와 허용하는 모든 속성이다. 이 파일에서 읽으므로 그 밖의 속성은 효과가 없다.
STRUCTURAL = {
    'simple-bus':       ('compatible', 'status', 'reg', '#address-cells', '#size-cells', 'ranges', 'interrupt-parent'),
    'fixed-clock':      ('compatible', 'status', '#clock-cells', 'clock-frequency'),
    'fixed-partitions': ('compatible', 'status', '#address-cells', '#size-cells'),
    'mmc-card':         ('compatible', 'status', 'reg', '#address-cells', '#size-cells'),
}
CPUS_PROPS = ('#address-cells', '#size-cells')
CPU_PROPS = ('compatible', 'status', 'reg', 'device_type')
ROOT_PROPS = ('#address-cells', '#size-cells', 'model', 'compatible', 'interrupt-parent', 'kw,placeholder')
# The interrupt controllers of a CPU: compatible -> (property with the number of priorities, lowest value, highest value,
# levels from that value, lines that such a controller can have at most). In a devicetree level 0 is the most urgent one on
# every architecture.
# CPU의 인터럽트 컨트롤러다. compatible마다 (우선순위 개수 속성, 최솟값, 최댓값, 값에서 얻은 단계 수, 컨트롤러의 최대 라인 수)를
# 둔다. 모든 아키텍처에서 devicetree의 수준 0이 가장 긴급하다.
ARM_BITS = 'arm,num-irq-priority-bits'
CONTROLLERS = {
    'arm,v6m-nvic':       (ARM_BITS, 2, 2, lambda bits: 1 << bits, 32),     # two bits, fixed by the architecture
        # 아키텍처가 2비트로 고정한다.
    'arm,v7m-nvic':       (ARM_BITS, 3, 8, lambda bits: 1 << bits, 240),
    'riscv,plic0':        ('riscv,max-priority', 1, 255, lambda top: top, 1024),    # its 0 means "never": no level
        # 값 0은 ‘절대 안 함’이라 수준이 아니다.
    'sifive,plic-1.0.0':  ('riscv,max-priority', 1, 255, lambda top: top, 1024),
    'kw,sim-intc':        (ARM_BITS, 1, 8, lambda bits: 1 << bits, 240),    # arch/sim/kw_sim_bus.c
        # arch/sim/kw_sim_bus.c 참조
}
CONTROLLER_PROPS = ('compatible', 'reg', 'interrupt-controller', '#interrupt-cells', 'riscv,ndev', 'status')
PLACEHOLDER = 'kw,placeholder-'     # compatible of hardware that is not known yet: only on a board that says so
                                    # 아직 알려지지 않은 하드웨어의 compatible은 이를 명시한 보드에서만 쓴다.
TEST_CLASS = 'test'                 # a synthetic device of the host tests may stand where a class is wanted
                                    # 클래스가 필요한 자리에 호스트 테스트의 가상 장치가 올 수 있다.
ALWAYS_OK = frozenset([
    'compatible', 'status', 'reg', 'reg-names', 'interrupts', 'interrupt-names', 'interrupt-parent',
    '#address-cells', '#size-cells', 'ranges', 'clocks', 'clock-names', 'dmas', 'dma-names',
    'interrupt-controller', 'kw,always-on',
])
MEM_REGIONS = ('kw,rom', 'kw,code-ram', 'kw,data-ram', 'kw,shared-ram')
RAM_REGIONS = ('CODE_RAM', 'DATA_RAM', 'SHARED_RAM')    # what an image or its loader writes: no device may lie inside
                                                        # 이미지나 로더가 쓰는 영역 안에는 장치가 있으면 안 된다.
# How a memory node takes part in the system heap (scripts/kwheap.py): in or out whatever else it says, parts that stay out,
# and what keeps it out unless it says "on": a limit -> flag KW_HEAP_PIECE_... of kw/kw.h.
# 메모리 노드가 시스템 힙에 참여하는 방식이다(scripts/kwheap.py). 다른 설정과 관계없이 포함하거나 제외하는 항목, 제외할 부분,
# "on"을 지정해야만 포함되는 조건을 구분한다. 제약은 kw/kw.h의 KW_HEAP_PIECE_... 플래그에 대응한다.
RAM_LIMITS = {'kw,no-dma': 'NO_DMA', 'kw,one-core': 'ONE_CORE', 'kw,lost-in-sleep': 'SLEEP'}
RAM_PROPS = ('kw,heap', 'kw,heap-keep-out') + tuple(RAM_LIMITS)
CHOSEN_NUMBERS = ('kw,loader-ram-size', 'kw,irq-lines')
CHOSEN_DEVICES = ('stdout-path', 'kw,system-timer')
MAX_DEVICES = 254           # device numbers are bytes; 0xFF means "none"
                            # 장치 번호는 한 바이트이며 0xFF는 없다는 뜻이다.
MAX_ROWS = 65535            # a "count" member is a uint16_t
                            # "count" 멤버는 uint16_t다.
PARTITION_PROPS = ('reg', 'label', 'read-only', 'kw,index', 'kw,guarded')
MAX_SPI_CS = 8              # chip selects of an SPI controller: a mask of them is a byte
                            # SPI 컨트롤러의 칩 선택 마스크는 한 바이트다.
MAX_GUARDS = 16             # a bit and its complement in one word, lib/guard/kw_guard_area.c
                            # 한 워드에 비트와 그 보수를 둔다(lib/guard/kw_guard_area.c).


def c_ident(text):
    return re.sub(r'[^A-Za-z0-9_]', '_', text)


def node_ident(node):
    return c_ident(node.labels[0] if node.labels else node.name)


class Device:
    def __init__(self, node, binding, compat, index):
        self.node, self.binding, self.compat, self.src_index = node, binding, compat, index
        self.ident = node_ident(node)
        self.values = {}        # member name -> (C text, comment or None)
                                # 멤버 이름별 (C 텍스트, 주석 또는 None)
        self.tables = []        # C text of the arrays and rows its configuration points to
                                # 설정이 가리키는 배열과 행의 C 텍스트
        self.rows = {}          # name of a children member -> rows of its table
                                # 자식 멤버 이름별 테이블 행
        self.deps = []          # devices that must be ready first
                                # 먼저 준비돼야 하는 장치
        self.used = set()       # DT properties the binding consumed
                                # 바인딩이 사용한 DT 속성
        self.irqs = []          # [(line, priority or None)]
                                # [(라인, 우선순위 또는 None)]
        self.regs = []          # [(cpu address, size)] of memory-mapped entries
                                # 메모리 매핑된 항목의 [(CPU 주소, 크기)]
        self.is_module = False  # driver is a loadable module: bound at run time
                                # 드라이버가 로드 가능한 모듈이라 실행 중에 연결한다.
        self.names = []         # aliases: names for kw_dev_find()
                                # 별칭은 kw_dev_find()용 이름이다.
        self.early = False
        self.awake = False      # kw,always-on, or needed by such a device
                                # kw,always-on이거나 그런 장치에 필요한 항목

    @property
    def sym(self):
        return 'kw_dev_' + self.ident


class Scope:
    """Where a member takes its value from: the node of a device, or one child node of it (a table row)."""

    def __init__(self, dev, node, used):
        self.dev, self.node, self.used = dev, node, used
        self.clocks = set()     # numbers of the 'clocks' entries that a member has taken
                                # 멤버가 사용한 'clocks' 항목의 번호


class Generator:
    def __init__(self, root, bindings, classes, modules=(), irq_prio_default=None, image='firmware'):
        self.root, self.bindings, self.classes = root, bindings, classes
        self.image = image
        self.modules = set(modules)
        self.irq_prio_default = irq_prio_default
        self.devices, self.by_node, self.skipped, self.notes = [], {}, [], []
        self.hardware = []      # enabled nodes whose binding has "driver": null
                                # 바인딩에 "driver": null이 있는 활성 노드
        self.partitions = []    # of all storage devices
                                # 모든 저장 장치의 값
        self.guards = []        # areas that are closed for writing: rows of kw_guards[]
                                # 쓰기를 막은 영역은 kw_guards[]의 행이다.
        self.spi_flash = []     # chip selects that belong to a flash: {'bus': Device, 'cs': n, 'owner': Device or None, 'node': node}
                                # 플래시에 속한 칩 선택은 {'bus': Device, 'cs': n, 'owner': Device 또는 None, 'node': node}다.
        self.dma_closed = []    # register blocks that no DMA transfer may touch: [(address, size, [nodes])], sorted and merged
                                # 어떤 DMA 전송도 접근하면 안 되는 레지스터 블록을 [(주소, 크기, [노드])]로 정렬하고 병합한다.
        self.dma_grants = []    # the exceptions: {'owner': Device, 'dma': Device, 'chan': n, 'dir': mask, 'reg': address, 'entry': name}
                                # 예외는 {'owner': Device, 'dma': Device, 'chan': n, 'dir': mask, 'reg': address, 'entry': name}
                                # 형식이다.
        self.more_ram = []      # enabled memory nodes that /chosen does not name
                                # /chosen이 지정하지 않은 활성 메모리 노드
        self.ctrl = None        # the interrupt controller of the CPU, and its number of priority levels
                                # CPU의 인터럽트 컨트롤러와 우선순위 단계 수
        self.levels = None
        self.max_lines = None   # lines that it has at most, and why
                                # 최대 라인 수와 그 이유
        self.irq_bits = None    # implemented priority bits, Arm only
                                # 구현된 우선순위 비트 수로 Arm 전용이다.
        self.packet_ipi = None
        self.dma_slots = 0      # highest DMA channel that a node names + 1
                                # 노드가 지정한 가장 큰 DMA 채널 번호 + 1
        known = set(b['driver'] for b in bindings.values() if b['driver'])
        for m in self.modules:
            if m not in known:
                raise DtError('--modules %s: no binding names a driver "%s"%s' % (m, m, near(m, known)))

    # -- selection ----------------------------------------------------------
    # 선택
    def select(self):
        structural = set(n for n in (self.root.children.get(x) for x in ('aliases', 'chosen', 'cpus')) if n is not None)
        structural.add(self.root)
        structural.update(n for n in map(self.chosen_node, MEM_REGIONS) if n is not None)
        for node in self.root.walk():
            cp = node.props.get('compatible')
            if cp is None:
                if node in structural or self.is_part_of_parent(node):
                    continue
                off = why_disabled(node)
                if off:
                    self.skipped.append((node, off))
                    continue
                if 'device_type' in node.props and node.props['device_type'].string() == 'memory':
                    self.more_ram.append(node)
                    continue
                like = difflib.get_close_matches('compatible', list(node.props), 1)
                hint = (" (it has '%s': did you mean 'compatible'?)" % like[0] if like else
                        ' (a memory needs none if /chosen names it: %s)' % ', '.join(MEM_REGIONS) if node.base_name == 'memory' else '')
                raise DtError("%s is enabled but has no 'compatible' property%s" % (node.path(), hint), node.loc)
            compats = cp.strings()
            for c in compats:
                if not re.fullmatch(r'[a-z0-9][a-z0-9,.+-]*', c):
                    raise DtError("compatible \"%s\" in %s: use lowercase letters, digits, '-' and one "
                                  "',' after the vendor prefix" % (c, node.path()), cp.loc)
            known = [c for c in compats if c in self.bindings]
            binding = self.bindings[known[0]] if known else None    # the most specific string that has a binding
                # 바인딩이 있는 가장 구체적인 문자열
            if not known and (any(c in STRUCTURAL or c in CONTROLLERS for c in compats) or node.parent is None
                              or (node.parent.name == 'cpus' and node.parent.parent is self.root)):
                continue                     # structure of the tree: needs no device
                                             # 트리 구조에는 장치가 필요 없다.
            off = why_disabled(node)
            if off:
                if status(node) == 'okay' and 'status' in node.props:
                    raise DtError('%s says status = "okay", but %s: enable the parent as well, or remove '
                                  'the status line' % (node.path(), off), node.props['status'].loc)
                self.skipped.append((node, off))
                continue
            if not known:
                raise DtError('%s is enabled, but none of its compatible strings (%s) has a binding: add '
                              'dts/bindings/<class>/<driver>.json (with "driver": null if the node needs no '
                              'driver), or set status = "disabled"'
                              % (node.path(), ', '.join('"%s"' % c for c in compats)), cp.loc)
            if known[0].startswith(PLACEHOLDER) and 'kw,placeholder' not in self.root.props:
                raise DtError("%s uses \"%s\", a stand-in for hardware that is not known, but the root node does not have "
                              "'kw,placeholder;': describe the real hardware, or mark the whole board as a placeholder"
                              % (node.path(), known[0]), cp.loc)
            if binding['driver'] is None:
                self.hardware.append(node)  # described hardware that needs no driver object
                                            # 기술돼 있지만 드라이버 객체가 필요 없는 하드웨어
                continue
            dev = Device(node, binding, known[0], len(self.devices))
            dev.is_module = binding['driver'] in self.modules
            self.devices.append(dev)
            self.by_node[node] = dev
        seen = {}
        for node in [d.node for d in self.devices] + self.hardware:
            ident = node_ident(node)
            other = seen.setdefault(ident.upper(), node)        # the macros are upper case
                                                                # 매크로 이름은 대문자다.
            if other is node:
                continue
            if node_ident(other) == ident:
                raise DtError("%s and %s would both be called '%s' in C: give one of them a label"
                              % (other.path(), node.path(), ident), node.loc)
            raise DtError("labels '%s' (%s) and '%s' (%s) give the same C names (KW_DT_%s_*): rename one"
                          % (node_ident(other), other.path(), ident, node.path(), ident.upper()), node.loc)

    def is_part_of_parent(self, node):
        """A partition, or a row of a table that the driver of the parent reads: such nodes need no 'compatible'."""
        cp = node.parent.props.get('compatible')
        if cp is None:
            return False
        compats = cp.strings()
        binding = next((self.bindings[c] for c in compats if c in self.bindings), None)
        return ('fixed-partitions' in compats or binding is not None
                and any(m['_kind'] == 'children' for m in binding.get('_members', ())))

    # -- chip selects that belong to a flash ----------------------------------
    # 플래시에 속하는 칩 선택
    def collect_spi_flash(self):
        """The chip selects that the bus API refuses (kw/drivers/spi.h): those of every node of class "flash" on an enabled SPI
        controller. A disabled node counts, too: the chip is on the board, only nobody drives it. One row for each line."""
        rows = {}
        for node in self.root.walk():
            bus = self.by_node.get(node.parent)
            if bus is None or bus.binding.get('bus') != 'spi' or 'compatible' not in node.props:
                continue
            b = next((self.bindings[c] for c in node.props['compatible'].strings() if c in self.bindings), None)
            if b is None or b['class'] != 'flash' or b.get('on-bus') != 'spi':
                continue
            entries, owner = reg_entries(node), self.by_node.get(node)
            if not entries:
                raise DtError("%s is a flash on an SPI bus and has no 'reg': its chip select cannot be kept from others" % node.path(),
                              node.loc)
            if len(entries) != 1:
                raise DtError("%s has %d chip selects in 'reg': the driver of a flash uses one, and the others would stay open to everybody. "
                              "Give each chip a node of its own, disabled if nobody drives it" % (node.path(), len(entries)), node.props['reg'].loc)
            cs, count = entries[0][0], self.chip_selects(bus)
            if cs >= count:
                raise DtError("%s has the chip select %d, but %s has only 0..%d (num-cs)"
                              % (node.path(), cs, bus.node.path(), count - 1), node.props['reg'].loc)
            gpios = next((p for name, p in bus.node.props.items() if re.fullmatch(r'cs-gpios?', name)), None)
            if gpios is not None:
                raise DtError("'%s' of %s: a chip select of the flash %s would be a pin that anybody can drive: only chip selects of the "
                              "controller itself are possible on this bus" % (gpios.name, bus.node.path(), node.path()), gpios.loc)
            if bus.is_module:
                raise DtError("%s is a flash on the bus of %s, whose driver \"%s\" is a loadable module: only a built-in controller "
                              "driver can keep others from its chip select"
                              % (node.path(), bus.node.path(), bus.binding['driver']), node.loc)
            if owner is not None and owner.is_module:
                raise DtError("the driver \"%s\" of %s is a loadable module: only a built-in driver can send commands to a flash on an "
                              "SPI bus" % (owner.binding['driver'], node.path()), node.loc)
            row = rows.setdefault((bus, cs), {'bus': bus, 'cs': cs, 'owner': owner, 'node': node})
            if row['owner'] is None and owner is not None:      # of two descriptions of one chip the enabled one has the driver
                                                                # 같은 칩의 두 설명 중 활성화된 쪽에 드라이버가 있다.
                row['owner'], row['node'] = owner, node
        for node in [d.node for d in self.devices] + self.hardware:
            entries = reg_entries(node) if self.by_node.get(node.parent) else []
            row = rows.get((self.by_node[node.parent], entries[0][0])) if entries else None
            if row is not None and row['owner'] is None:
                raise DtError("%s has the chip select %d of %s, which belongs to the disabled flash %s: delete the flash node "
                              "(/delete-node/) if the chip is not fitted"
                              % (node.path(), row['cs'], row['bus'].node.path(), row['node'].path()), node.loc)
        self.spi_flash = sorted(rows.values(), key=lambda r: (r['bus'].src_index, r['cs']))

    def chip_selects(self, bus):
        """Chip selects of an SPI controller: its property num-cs, or what the binding says without it."""
        most = MAX_SPI_CS
        for m in bus.binding['_members']:
            if m.get('prop') == 'num-cs':
                p = bus.node.props.get('num-cs')
                most = p.u32() if p is not None else m.get('default', most)
        return min(most, MAX_SPI_CS)

    def flash_cs(self, bus):
        """Mask of the chip selects of a controller that belong to a flash."""
        return sum(1 << r['cs'] for r in self.spi_flash if r['bus'] is bus)
    # -- eMMC hosts -----------------------------------------------------------
    # eMMC 호스트
    def mmc_hosts(self):
        """The enabled devices of class "mmc". There is an eMMC behind each of them, and nobody but its subsystem sends it a command."""
        return [d for d in self.devices if d.binding['class'] == 'mmc']

    def collect_mmc(self):
        """What the guard of the eMMC commands (drivers/mmc/mmc_owner.h) needs to know at build time."""
        for d in self.mmc_hosts():
            if d.is_module:
                raise DtError("the driver \"%s\" of the eMMC host %s is a loadable module: the check before a command reaches the "
                              "device has to be a part of the firmware" % (d.binding['driver'], d.node.path()), d.node.loc)
            for child in d.node.children.values():
                cp = child.props.get('compatible')
                if cp is not None and not why_disabled(child) and set(cp.strings()) - {'mmc-card', 'fixed-partitions'}:
                    raise DtError("%s (\"%s\") is a child of the eMMC host %s: only an eMMC, compatible = \"mmc-card\", can be behind it"
                                  % (child.path(), cp.strings()[0], d.node.path()), cp.loc)

    # -- register blocks that are closed to DMA ---------------------------------
    # DMA 접근이 막힌 레지스터 블록
    def binding_of(self, node):
        compats = node.props['compatible'].strings() if 'compatible' in node.props else []
        return next((self.bindings[c] for c in compats if c in self.bindings), None)

    def carries_flash(self, node):
        """An SPI controller with a flash on its bus, whether they are enabled or not."""
        b = self.binding_of(node)
        return b is not None and b.get('bus') == 'spi' and any(
            (self.binding_of(c) or {}).get('class') == 'flash' for c in node.children.values())

    def collect_dma_closed(self):
        """What no DMA transfer may read or write, whoever starts it (kw/drivers/dma.h): the registers of every eMMC host, of every SPI
        controller with a flash, and of every DMA controller, because a transfer into a channel programs a second transfer. The
        controller of a disabled node may reach the same device, so it counts, too. Nothing is closed in an image without a DMA
        controller, or on a board without one of the first two; two descriptions of the registers of an eMMC host are a mistake there,
        too, if one is in use."""
        engines, blocks, storage = [d for d in self.devices if d.binding['class'] == 'dma'], [], False
        for node in self.root.walk() if engines or self.mmc_hosts() else ():
            kind = (self.binding_of(node) or {}).get('class')
            guarded = kind == 'mmc' or self.carries_flash(node)
            if not guarded and kind != 'dma':
                continue
            for addr, size in reg_entries(node):
                cpu = cpu_address(node, addr)
                if cpu is not None and size and cpu < 1 << 32:
                    blocks.append((cpu, min(size, (1 << 32) - cpu), node))
                    storage |= guarded
        if not storage:
            return
        closed = set(n for _, _, n in blocks)
        for a0, s0, n0 in blocks:
            for n1, a1, s1 in self.regs:
                if n1 not in closed and a0 < a1 + s1 and a1 < a0 + s0:
                    raise DtError("the registers of %s lie in those of the disabled node %s, which are closed to DMA: delete that "
                                  "node (/delete-node/)" % (n1.path(), n0.path()), n1.loc)
            for ram in self.chosen_info['ram']:
                if a0 < ram['base'] + ram['size'] and ram['base'] < a0 + s0:
                    raise DtError("the registers 0x%08x..0x%08x of %s, which are closed to DMA, lie in the memory %s"
                                  % (a0, a0 + s0 - 1, n0.path(), ram['path']), n0.loc)
        if not engines:
            return
        for d in engines:
            if d.is_module:
                raise DtError("the driver \"%s\" of the DMA controller %s is a loadable module: this board has an eMMC host or a flash on "
                              "an SPI bus, and the check that keeps a transfer from their registers has to be a part of the firmware"
                              % (d.binding['driver'], d.node.path()), d.node.loc)
        for addr, size, node in sorted(blocks, key=lambda b: b[:2]):
            if self.dma_closed and addr <= self.dma_closed[-1][0] + self.dma_closed[-1][1]:
                a, s, nodes = self.dma_closed[-1]
                self.dma_closed[-1] = a, max(s, addr + size - a), nodes + [node] * (node not in nodes)
            else:
                self.dma_closed.append((addr, size, [node]))
        for d in self.devices:
            if self.carries_flash(d.node) and 'dmas' in d.node.props:
                self.grant_dma(d)

    def grant_dma(self, d):
        """The one way into a closed block: an SPI controller with a flash moves its data by the channels that its node names, through
        its data register and in the direction that the name of the entry says."""
        node, data, regs = d.node, d.binding.get('dma-data', {}), self.registers(d.node)
        names = node.props['dma-names'].strings() if 'dma-names' in node.props else []
        for i, (provider, cells) in enumerate(specifier_list(node, 'dmas')):
            dma = self.by_node.get(provider)
            if dma is None or dma.binding['class'] != 'dma':
                continue                                    # it runs without DMA
                                                            # DMA 없이 실행한다.
            name = names[i] if i < len(names) else None
            if name not in data or not cells:
                raise DtError("%s has a flash and moves its data by DMA (entry %s of 'dmas'), but the binding of driver \"%s\" does not say "
                              "through which register: it needs \"dma-data\": {\"%s\": <offset of the data register>} (binding: %s)"
                              % (node.path(), json.dumps(i if name is None else name), d.binding['driver'], name or 'rx', d.binding['_file']),
                              node.props['dmas'].loc)
            if not regs or data[name] + 4 > regs[0][1]:
                raise DtError("the data register at offset 0x%x (\"dma-data\" of %s) lies outside of the first register block of %s"
                              % (data[name], d.binding['_file'], node.path()), node.props['reg'].loc if 'reg' in node.props else node.loc)
            self.dma_grants.append({'owner': d, 'dma': dma, 'chan': cells[0], 'dir': DMA_DATA_DIRS[name], 'reg': regs[0][0] + data[name],
                                    'entry': name})

    # -- the interrupt controller of the CPU ----------------------------------
    # CPU의 인터럽트 컨트롤러
    def find_controller(self):
        for node in self.root.walk():
            cp = node.props.get('compatible')
            kind = next((c for c in cp.strings() if c in CONTROLLERS), None) if cp is not None else None
            if kind is None or why_disabled(node):
                continue
            if self.ctrl is not None:
                raise DtError('%s and %s are both an interrupt controller of the CPU: only one can be enabled'
                              % (self.ctrl.path(), node.path()), node.loc)
            self.ctrl = node
            prop, low, high, levels, lines = CONTROLLERS[kind]
            for name, p in node.props.items():
                if name not in CONTROLLER_PROPS and name != prop:
                    raise DtError("property '%s' is not known in the interrupt controller \"%s\"%s"
                                  % (name, kind, near(name, CONTROLLER_PROPS + (prop,))), p.loc)
            p = node.props.get(prop)
            if p is None and low == high:
                value = low
            elif p is None:
                raise DtError("%s (\"%s\") needs '%s' (%d to %d): it is a fact of the chip, set it in soc.dtsi"
                              % (node.path(), kind, prop, low, high), node.loc)
            else:
                value = p.u32()
            if not low <= value <= high:
                raise DtError("'%s' of an \"%s\" is %s, not %d"
                              % (prop, kind, low if low == high else '%d to %d' % (low, high), value), p.loc)
            cells = node.props.get('#interrupt-cells')
            if 'interrupt-controller' not in node.props or cells is None or cells.u32() not in (1, 2):
                raise DtError("%s (\"%s\") needs 'interrupt-controller;' and '#interrupt-cells = <2>' (line, priority) or "
                              "<1> (line)" % (node.path(), kind), node.loc)
            self.levels = levels(value)
            self.irq_bits = value if kind.startswith('arm,') else None
            self.irq_limit = '%s = <%d>' % (prop, value)
            self.max_lines = lines, '"%s"' % kind
            ndev = node.props.get('riscv,ndev')             # without line 0, which no device has
                                                            # 어떤 장치에도 없는 라인 0은 제외한다.
            if ndev is not None:
                if not 1 <= ndev.u32() < lines:
                    raise DtError("'riscv,ndev' of an \"%s\" is 1 to %d, not %d" % (kind, lines - 1, ndev.u32()), ndev.loc)
                self.max_lines = ndev.u32() + 1, 'riscv,ndev = <%d>' % ndev.u32()
        lines = self.chosen_number('kw,irq-lines')
        if lines is not None and self.ctrl is not None and lines > self.max_lines[0]:
            raise DtError("chosen 'kw,irq-lines' = %d, but %s has at most %d lines (%s)"
                          % (lines, self.ctrl.path(), *self.max_lines), self.chosen_prop('kw,irq-lines').loc)
        default = self.irq_prio_default
        if default is not None and self.ctrl is not None and not 0 <= default < self.levels:
            raise DtError('--irq-prio-default %d is outside 0..%d (%s has %s)'
                          % (default, self.levels - 1, self.ctrl.path(), self.irq_limit))

    # -- field evaluation ----------------------------------------------------
    # 필드 평가
    def where(self, at, m):
        return "field '%s' of %s (binding %s)" % (m['name'], at.node.path(), at.dev.binding['_file'])

    def need_device(self, dev, node, what, want_class=None):
        """The device made from `node`; dev depends on it."""
        other = self.by_node.get(node)
        if other is None:
            reason = why_disabled(node) or 'it has no driver'
            raise DtError("%s needs %s (%s), but that node is not a device: %s"
                          % (dev.node.path(), node.path(), what, reason), dev.node.loc)
        if want_class is not None and other.binding['class'] != want_class:
            raise DtError("%s: %s must be a device of class '%s', but %s (driver \"%s\") is of class '%s'"
                          % (dev.node.path(), what, want_class, node.path(), other.binding['driver'],
                             other.binding['class']), dev.node.loc)
        if other is not dev and other not in dev.deps:
            dev.deps.append(other)
        return other

    def number(self, at, m, v, scale=1, typ=None):
        v = v * scale
        ctype, rank, lo, hi = INT_TYPES[typ or m['type']]
        if (typ or m['type']).startswith('i') and hi < v <= 0xFFFFFFFF:
            v -= 1 << 32                     # a negative number written as <(-n)>
                                             # <(-n)>으로 쓴 음수
        if not lo <= v <= hi:
            raise DtError('%s: value %d does not fit in %s' % (self.where(at, m), v, ctype), at.node.loc)
        if 'enum' in m and v not in m['enum']:
            raise DtError('%s: value %d is not one of %s' % (self.where(at, m), v, m['enum']), at.node.loc)
        if v < m.get('min', v) or v > m.get('max', v):
            raise DtError('%s: value %d is outside %s..%s' % (self.where(at, m), v, m.get('min', lo), m.get('max', hi)),
                          at.node.loc)
        if m.get('hex') and v >= 0:
            return '0x%0*xu' % ({1: 8, 2: 4, 3: 2}[rank], v)
        return '%du' % v if v >= 0 else '%d' % v

    def dma_is_off(self, at, m, provider):
        """An optional use of DMA whose controller is no device of this image: the consumer moves its data itself."""
        if m['phandles'] != 'dmas' or self.by_node.get(provider) is not None or not any(
                x['_kind'] == 'dev' and x.get('phandles') == 'dmas' and x.get('optional') for x in at.dev.binding['_members']):
            return False
        note = "%s: runs without DMA, because %s is not a device: %s" % (
            at.node.path(), provider.path(), why_disabled(provider) or 'it has no driver')
        if note not in self.notes:
            self.notes.append(note)
        return True

    def absent(self, at, m, what):
        if 'default' in m:
            return self.number(at, m, m['default'])
        raise DtError("%s needs %s, and the binding gives no default" % (self.where(at, m), what), at.node.loc)

    def clock_ref(self, at, m, key):
        """C text of a struct kw_clk_ref and a comment."""
        node = at.node
        if key is None:
            return '{ NULL, 0u }', None
        at.used.update(('clocks', 'clock-names'))
        lst = specifier_list(node, 'clocks')
        i = index_of(node, 'clocks', key, len(lst))
        if i is None:
            if m.get('optional'):
                return '{ NULL, 0u }', None
            raise DtError("%s (compatible \"%s\") needs 'clocks' entry %s for %s"
                          % (node.path(), at.dev.compat, json.dumps(key), self.where(at, m)), node.loc)
        at.clocks.add(i)
        provider, cells = lst[i]
        pc = provider.props['compatible'].strings() if 'compatible' in provider.props else []
        if 'fixed-clock' in pc:
            if why_disabled(provider):
                raise DtError("%s needs %s ('clocks' entry %s), but that node has %s"
                              % (node.path(), provider.path(), json.dumps(key), why_disabled(provider)), node.loc)
            f = provider.props.get('clock-frequency')
            if f is None or cells:
                raise DtError("%s: a \"fixed-clock\" needs 'clock-frequency' and #clock-cells = <0>"
                              % provider.path(), provider.loc)
            if f.u32() == 0:
                raise DtError("%s: clock-frequency must not be 0" % provider.path(), f.loc)
            return '{ NULL, %du }' % f.u32(), provider.path()       # always running: the rate itself
                # 항상 동작하므로 주파수 자체를 쓴다.
        other = self.need_device(at.dev, provider, "'clocks' entry %s" % json.dumps(key), 'clock')
        if len(cells) > 1:
            raise DtError("%s: #clock-cells of %s must be 0 or 1" % (node.path(), provider.path()), node.loc)
        return '{ &%s, %du }' % (other.sym, cells[0] if cells else 0), None

    def reg_entry(self, at, key):
        at.used.update(('reg', 'reg-names'))
        entries = reg_entries(at.node)
        i = index_of(at.node, 'reg', key, len(entries))
        return None if i is None else entries[i]

    def mapped(self, at, m, addr):
        cpu = cpu_address(at.node, addr)
        if cpu is None:
            raise DtError("%s wants a memory-mapped address, but a bus above %s has no 'ranges;'"
                          % (self.where(at, m), at.node.path()), at.node.loc)
        if cpu > 0xFFFFFFFF:
            raise DtError('%s: address 0x%x does not fit in 32 bits' % (self.where(at, m), cpu), at.node.loc)
        return cpu

    def field(self, at, m):
        """Returns (C text, comment or None) for one member."""
        dev, node, k = at.dev, at.node, m['_kind']
        if k == 'res':
            e = self.reg_entry(at, m.get('reg', 0))
            if e is None:
                raise DtError("%s (compatible \"%s\") needs 'reg' entry %s for %s"
                              % (node.path(), dev.compat, json.dumps(m.get('reg', 0)), self.where(at, m)), node.loc)
            clk, note = self.clock_ref(at, m, m.get('clock', 0))
            return '{ .base = 0x%08xu, .clk = %s }' % (self.mapped(at, m, e[0]), clk), note
        if k == 'clk':
            return self.clock_ref(at, m, m['clock'])
        if k == 'addr':
            e = self.reg_entry(at, m['reg'])
            if e is None:
                if m.get('optional'):
                    return '0u', None
                raise DtError("%s needs 'reg' entry %s for %s" % (node.path(), json.dumps(m['reg']), self.where(at, m)),
                              node.loc)
            return '0x%08xu' % self.mapped(at, m, e[0]), None
        if k == 'dev':
            if m.get('parent'):
                return '&' + self.need_device(dev, node.parent, 'its parent bus', m['class']).sym, None
            if 'phandle' in m:                  # a property that holds one plain node reference
                                                # 일반 노드 참조 하나를 담는 속성
                at.used.add(m['phandle'])
                p = node.props.get(m['phandle'])
                if p is None:
                    if m.get('optional'):
                        return 'NULL', None
                    raise DtError("%s (compatible \"%s\") needs property '%s' for %s"
                                  % (node.path(), dev.compat, m['phandle'], self.where(at, m)), node.loc)
                return '&' + self.need_device(dev, p.target(), "property '%s'" % m['phandle'], m['class']).sym, None
            prop = m['phandles']
            at.used.update((prop, names_for(prop)))
            lst = specifier_list(node, prop)
            i = index_of(node, prop, m.get('entry', 0), len(lst))
            if i is None:
                if m.get('optional'):
                    return 'NULL', None
                raise DtError("%s (compatible \"%s\") needs '%s' entry %s for %s"
                              % (node.path(), dev.compat, prop, json.dumps(m.get('entry', 0)), self.where(at, m)),
                              node.loc)
            if prop == 'clocks':
                at.clocks.add(i)
            if m.get('optional') and self.dma_is_off(at, m, lst[i][0]):
                return 'NULL', None
            return '&' + self.need_device(dev, lst[i][0], "'%s' entry %s" % (prop, json.dumps(m.get('entry', 0))),
                                          m['class']).sym, None
        if k == 'flags':
            on = []
            for pname, cname in m['bits']:
                at.used.add(pname)
                if pname in node.props and node.props[pname].flag():
                    on.append(m['_prefix'] + cname)
            return (' | '.join(on) if on else '0u'), None
        if k == FLASH_CS:
            return '0x%02xu' % self.flash_cs(dev), None
        # numbers
        # 숫자
        if 'const' in m:
            return self.number(at, m, m['const']), None
        if 'by-compatible' in m:
            return self.number(at, m, m['by-compatible'][dev.compat]), None
        if 'reg' in m:
            e = self.reg_entry(at, m['reg'])
            if e is None:
                return self.absent(at, m, "'reg' entry %s" % json.dumps(m['reg'])), None
            if m.get('part') == 'size':
                return self.number(at, dict(m, hex=True), e[1]), None
            if m.get('local'):                              # address on a bus that is not memory mapped
                                                            # 메모리에 매핑되지 않은 버스의 주소
                # Two cells of which the first alone names the device, as in its unit address (SPMI): only that cell.
                # 두 셀 중 첫 셀만 장치를 가리키는 경우 유닛 주소(SPMI)처럼 해당 셀만 쓴다.
                first = e[0] >> 32
                return self.number(at, m, first if first != 0 and first == int(node.unit, 16) else e[0]), None
            return self.number(at, dict(m, hex=True), self.mapped(at, m, e[0])), None
        if 'phandles' in m:
            prop = m['phandles']
            at.used.update((prop, names_for(prop)))
            lst = specifier_list(node, prop)
            i = index_of(node, prop, m.get('entry', 0), len(lst))
            if i is None:
                return self.absent(at, m, "'%s' entry %s" % (prop, json.dumps(m.get('entry', 0)))), None
            if prop == 'clocks':
                at.clocks.add(i)
            provider, cells = lst[i]
            if 'default' in m and self.dma_is_off(at, m, provider):
                return self.number(at, m, m['default']), None
            self.need_device(dev, provider, "'%s' entry %s" % (prop, json.dumps(m.get('entry', 0))))
            if m['cell'] >= len(cells):
                raise DtError("%s wants number %d of a '%s' entry, but %s gives only %d"
                              % (self.where(at, m), m['cell'], prop, provider.path(), len(cells)), node.props[prop].loc)
            return self.number(at, m, cells[m['cell']]), None
        at.used.add(m['prop'])
        p = node.props.get(m['prop'])
        if 'map' in m:
            names = [pair[0] for pair in m['map']]
            if p is None:
                if 'default' not in m:
                    raise DtError("%s needs property '%s' for %s" % (node.path(), m['prop'], self.where(at, m)), node.loc)
                s = m['default']
            else:
                s = p.string()
            if s not in names:
                raise DtError("property '%s' of %s is \"%s\"; allowed: %s"
                              % (m['prop'], node.path(), s, ', '.join('"%s"' % n for n in names)),
                              p.loc if p else node.loc)
            return m['_prefix'] + m['map'][names.index(s)][1], None
        if p is None:
            return self.absent(at, m, "property '%s'" % m['prop']), None
        return self.number(at, m, p.u32(), m.get('scale', 1)), None

    def table(self, at, m):
        """An array or children member: returns (C text of the member, number of elements); the table
        itself goes to dev.tables."""
        dev, node, name = at.dev, at.node, '%s_%s' % (at.dev.ident, m['name'])
        if m['_kind'] == 'array':
            at.used.add(m['prop'])
            p = node.props.get(m['prop'])
            if p is None:
                if not m.get('optional'):
                    raise DtError("%s needs property '%s', and the field is not optional"
                                  % (self.where(at, m), m['prop']), node.loc)
                return 'NULL', 0
            elem = ARRAY_TYPES[m['type']]
            cells = [self.number(at, m, v, typ=elem) for v in p.ints()]
            if cells:
                dev.tables.append('static const %s %s[%d] = { %s };'
                                  % (INT_TYPES[elem][0], name, len(cells), ', '.join(cells)))
            return (name if cells else 'NULL'), len(cells)
        kids = [c for c in node.children.values() if not why_disabled(c)]
        units = {}                                  # row number -> node
                                                    # 행 번호별 노드
        for c in kids:
            entries = reg_entries(c)
            if not entries:
                continue
            other = units.setdefault(entries[0][0], c)
            if other is not c:
                raise DtError("%s and %s are both row %d of a table: a row number is used once"
                              % (other.path(), c.path(), entries[0][0]), c.loc)
            if entries[0][0] >= MAX_ROWS:
                raise DtError("%s: the unit address is the number of a row, at most %d" % (c.path(), MAX_ROWS - 1), c.loc)
        if units and len(units) != len(kids):
            bare = next(c for c in kids if not reg_entries(c))
            raise DtError("the child nodes of %s are rows of a table: give all of them a unit address (the row number) or "
                          "none; %s has none" % (node.path(), bare.path()), bare.loc)
        if units:
            kids = [units.get(i) for i in range(max(units) + 1)]
            if None in kids and not any(f.get('const') for f in m['_row']):
                raise DtError("rows of %s (member '%s'): unit address %x is missing or disabled, and no row member of the "
                              "binding has a non-zero \"const\" by which the driver could tell an empty row"
                              % (node.path(), m['name'], kids.index(None)), node.loc)
        rows = []
        for n, c in enumerate(kids):
            if c is None:
                rows.append(('    { 0 },', 'no row %d' % n))
                continue
            self.check_standard(c)
            row = Scope(dev, c, set())
            vals = [('.%s = %s' % (f['name'], self.field(row, f)[0])) for f in m['_row']]
            self.check_unknown(row, set())
            self.check_clock_names(row, m['_row'])
            rows.append(('    { %s },' % ', '.join(vals), c.name))
        width = max([len(r) for r, _ in rows] or [0])
        rows = ['%-*s   /* %s */' % (width, r, n) for r, n in rows]
        dev.rows[m['name']] = len(rows)
        if rows:
            dev.tables.append('\n'.join(['static const %s %s[%d] = {' % (m['_rowtype'], name, len(rows))] + rows + ['};']))
        return (name if rows else 'NULL'), len(rows)

    def check_standard(self, node):
        """Decode the standard resource properties of a node even when its
        binding does not use them, so that a malformed one is always reported."""
        counts = {'reg': len(reg_entries(node)), 'interrupts': len(interrupt_list(node))}
        for prop in ('clocks', 'dmas'):
            counts[prop] = len(specifier_list(node, prop))
        for prop, count in counts.items():
            nprop = node.props.get(names_for(prop))
            if nprop is not None:
                index_of(node, prop, '', count)          # checks the length of the names list
                                                         # 이름 목록의 길이를 검사한다.
                if len(set(nprop.strings())) != count:
                    raise DtError("'%s' of %s contains the same name twice" % (nprop.name, node.path()), nprop.loc)

    def check_cells(self, dev):
        """The cell counts that the binding of a provider fixes: its consumers are written for them."""
        for name, count in dev.binding.get('cells', {}).items():
            p = dev.node.props.get('#%s-cells' % name)
            if p is not None and p.u32() != count:
                raise DtError("'#%s-cells' of %s is %d, but the binding of driver \"%s\" says %d (binding: %s)"
                              % (name, dev.node.path(), p.u32(), dev.binding['driver'], count, dev.binding['_file']), p.loc)

    def check_unknown(self, at, extra):
        for pname, p in at.node.props.items():
            if pname in at.used or pname in extra or pname in ALWAYS_OK or (pname.startswith('#') and pname.endswith('-cells')):
                if pname not in at.used and pname in ('clocks', 'dmas'):
                    self.notes.append("%s: property '%s' is not used by driver \"%s\""
                                      % (at.node.path(), pname, at.dev.binding['driver']))
                continue
            raise DtError("property '%s' of %s is not known to the binding of \"%s\"%s (binding: %s)"
                          % (pname, at.node.path(), at.dev.compat, near(pname, at.used | extra), at.dev.binding['_file']), p.loc)

    def check_clock_names(self, at, members):
        """A named clock that no member takes is a misspelt name or one of another binding: the driver would run without
        this clock and nothing would say so."""
        names = at.node.props.get('clock-names')
        for i, name in enumerate(names.strings() if names is not None else []):
            if i not in at.clocks:
                known = [m.get('clock') for m in members] + [m.get('entry') for m in members if m.get('phandles') == 'clocks']
                raise DtError("'clock-names' of %s: no field of the binding of \"%s\" uses the clock \"%s\"%s (binding: %s)"
                              % (at.node.path(), at.dev.compat, name, near(name, [k for k in known if isinstance(k, str)]),
                                 at.dev.binding['_file']), names.loc)

    def check_dma_entries(self, at, members):
        """The 'dmas' of a node whose binding takes them by name: every name is known, all entries that the binding knows are
        there or none is, and all are of one controller, because the driver has one member for it."""
        node, want = at.node, []
        for m in members:
            if m.get('phandles') == 'dmas' and isinstance(m.get('entry'), str) and m['entry'] not in want:
                want.append(m['entry'])
        if not want or 'dmas' not in node.props:
            return
        loc, entries = node.props['dmas'].loc, specifier_list(node, 'dmas')
        names = node.props['dma-names'].strings() if 'dma-names' in node.props else []
        for name in names:
            if name not in want:
                raise DtError("'dma-names' of %s: no field of the binding of \"%s\" uses the entry \"%s\"%s (binding: %s)"
                              % (node.path(), at.dev.compat, name, near(name, want), at.dev.binding['_file']), loc)
        if sorted(names) != sorted(want) or len(entries) != len(want):
            raise DtError("%s has %d 'dmas' and the names %s: \"%s\" takes the entries %s, all of them or none"
                          % (node.path(), len(entries), ', '.join(names) or '(none)', at.dev.compat, ', '.join(want)), loc)
        if len([m for m in members if m['_kind'] == 'dev' and m.get('phandles') == 'dmas']) == 1:
            for provider, _ in entries:
                if provider is not entries[0][0]:
                    raise DtError("'dmas' of %s name %s and %s: driver \"%s\" uses one controller for all entries"
                                  % (node.path(), entries[0][0].path(), provider.path(), at.dev.binding['driver']), loc)

    def irq_specs(self, node):
        """[(line, priority or None)] of a node, checked against the controller."""
        out = []
        lines = self.chosen_number('kw,irq-lines')
        for s in interrupt_list(node):
            ctrl, loc = interrupt_parent(node), node.props['interrupts'].loc
            if ctrl is not self.ctrl:
                if self.ctrl is None:
                    raise DtError("interrupt %d of %s: its interrupt parent %s is not an enabled interrupt controller of a CPU "
                                  "(compatible: %s)" % (s[0], node.path(), ctrl.path(), ', '.join('"%s"' % c for c in CONTROLLERS)),
                                  loc)
                raise DtError("interrupt %d of %s: its interrupt parent %s is not the interrupt controller of the CPU (%s): "
                              "cascaded interrupt controllers are not supported"
                              % (s[0], node.path(), ctrl.path(), self.ctrl.path()), loc)
            prio = s[1] if len(s) > 1 else None
            if prio is not None and prio >= self.levels:
                raise DtError("interrupt %d of %s: priority %d is outside 0..%d (%s has %s)"
                              % (s[0], node.path(), prio, self.levels - 1, ctrl.path(), self.irq_limit), loc)
            if lines is not None and s[0] >= lines:
                raise DtError("interrupt %d of %s does not exist: the controller has lines 0..%d (/chosen kw,irq-lines)"
                              % (s[0], node.path(), lines - 1), loc)
            if s[0] >= self.max_lines[0]:
                raise DtError("interrupt %d of %s does not exist: %s has lines 0..%d (%s)"
                              % (s[0], node.path(), ctrl.path(), self.max_lines[0] - 1, self.max_lines[1]), loc)
            out.append((s[0], prio))
        return out

    def registers(self, node):
        """[(cpu address, size)] of the memory-mapped 'reg' entries of an enabled node."""
        out = []
        for addr, size in reg_entries(node):
            cpu = cpu_address(node, addr)
            if cpu is None:
                continue
            if not size:
                raise DtError("'reg' of %s: the register block at 0x%08x has the size 0" % (node.path(), cpu), node.props['reg'].loc)
            if cpu + size > 1 << 32:
                raise DtError("'reg' of %s: the register block 0x%08x..0x%08x leaves the 32-bit address space"
                              % (node.path(), cpu, cpu + size - 1), node.props['reg'].loc)
            out.append((cpu, size))
        return out

    def evaluate(self):
        for dev in self.devices:
            b, node = dev.binding, dev.node
            self.check_standard(node)
            self.check_cells(dev)
            if 'on-bus' in b:
                parent = self.by_node.get(node.parent)
                if (parent.binding.get('bus') if parent else None) != b['on-bus']:
                    raise DtError("%s (\"%s\") must be a child of a%s %s bus controller"
                                  % (node.path(), dev.compat, 'n' if b['on-bus'][0] in 'aeiou' else '',
                                     b['on-bus']), node.loc)
                if parent.binding.get('spi-mem-only') and not b.get('spi-mem'):
                    raise DtError("%s (\"%s\") cannot be on the bus of %s: that controller (\"%s\") runs commands of memory chips "
                                  "only, and driver \"%s\" needs free transfers"
                                  % (node.path(), dev.compat, parent.node.path(), parent.compat, b['driver']), node.loc)
            at, counts = Scope(dev, node, dev.used), {}
            for m in b['_members']:
                if m['_kind'] in ('array', 'children'):
                    text, counts[m['name']] = self.table(at, m)
                    dev.values[m['name']] = (text, None)
                elif m['_kind'] != 'count':
                    dev.values[m['name']] = self.field(at, m)
            for m in b['_members']:
                if m['_kind'] == 'count':
                    dev.values[m['name']] = ('%du' % counts[m['of']], None)
            dev.regs = self.registers(node)
            specs = self.irq_specs(node)
            if b.get('isr'):
                dev.used.update(('interrupts', 'interrupt-names'))
                if not specs:
                    raise DtError("%s: driver \"%s\" has an interrupt handler, but the node has no "
                                  "'interrupts' property" % (node.path(), b['driver']), node.loc)
                dev.irqs = specs
            elif specs:
                self.notes.append("%s: 'interrupts' is not used: driver \"%s\" has no interrupt handler"
                                  % (node.path(), b['driver']))
            if 'kw,always-on' in node.props:
                node.props['kw,always-on'].flag()
                dev.awake = True
            self.check_unknown(at, set(b.get('ignore', [])))
            if 'clock-names' not in b.get('ignore', []):
                self.check_clock_names(at, b['_members'])
            self.check_dma_entries(at, b['_members'])
        todo = [d for d in self.devices if d.awake]
        while todo:                             # what an always-on device needs stays on with it
                                                # 항상 켜진 장치가 필요로 하는 것도 함께 켜 둔다.
            for dep in todo.pop().deps:
                if not dep.awake:
                    dep.awake = True
                    todo.append(dep)

    # -- checks of the whole board -------------------------------------------
    # 보드 전체 검사
    def check_frame_devices(self):
        """These are direct connections on kw-emu-m3. No guest code can reroute them."""
        frames = {'vsync': (0x40010000, 3), 'capture': (0x40010040, 11)}
        seen = set()
        for node, specs in self.hw_irqs:
            compat = node.props['compatible'].strings()
            if 'kw,qemu-frame' in compat:
                labels = set(node.labels) & frames.keys()
                if len(labels) != 1:
                    raise DtError("kw,qemu-frame needs one of the labels 'vsync' and 'capture'", node.loc)
                label = labels.pop()
                addr, irq = frames[label]
                if self.registers(node) != [(addr, 0x40)] or [line for line, _ in specs] != [irq]:
                    raise DtError(f"kw,qemu-frame {label} needs 64 bytes at {addr:#010x} and IRQ {irq}", node.loc)
                seen.add(label)
            if 'kw,qemu-vblank' in compat:
                if 'vblank' not in node.labels or self.registers(node) != [(0x40010080, 0x80)] or specs:
                    raise DtError("kw,qemu-vblank needs label 'vblank', 128 bytes at 0x40010080 and no IRQ", node.loc)
                seen.add('vblank')
        if seen and not frames.keys() <= seen:
            raise DtError("kw,qemu-frame requires both vsync and capture", self.root.loc)

    def check_board(self):
        groups, lines = {}, {}
        for d in self.devices:
            g = d.binding.get('exclusive')
            other = groups.setdefault(g, d) if g else d
            if other.binding is not d.binding:
                raise DtError("board enables both '%s' and '%s' (exclusive group '%s'): enable only one"
                              % (other.node.path(), d.node.path(), g), d.node.loc)
        self.hw_irqs = [(n, self.irq_specs(n)) for n in self.hardware]
        self.check_frame_devices()
        for node, specs in self.hw_irqs:
            if 'kw,qemu-ipi' not in node.props['compatible'].strings():
                continue
            if 'ipi' not in node.labels or self.chosen_number('kw,irq-lines') != 240 or (
                    [line for line, _ in specs] != list(range(224, 240)) or
                    len({self.prio(prio) for _, prio in specs}) != 1):
                raise DtError("kw,qemu-ipi requires label 'ipi', 240 IRQs and lines 224..239 in CPU order at one priority",
                              node.loc)
            regs = self.registers(node)
            if len(regs) != 1 or regs[0][1] < 0x300:
                raise DtError("kw,qemu-ipi needs a register block of at least 0x300 bytes", node.loc)
            if regs[0][0] != 0x40001000:
                raise DtError("kw,qemu-ipi is wired at 0x40001000, got 0x%08x" % regs[0][0], node.props['reg'].loc)
            self.packet_ipi = node
        for d in self.devices:
            if 'kw,qemu-console' in d.binding['compatible']:
                if len(d.regs) != 1 or d.regs[0][0] != 0x40000000 or d.regs[0][1] < 0x14:
                    raise DtError("kw,qemu-console needs at least 0x14 bytes at 0x40000000", d.node.loc)
                irqs = [line for line, _ in d.irqs]
                if irqs != [0]:
                    raise DtError(f"kw,qemu-console is wired to IRQ 0, got {irqs}",
                                  d.node.props.get('interrupts', d.node).loc)
        for node, specs in [(d.node, d.irqs) for d in self.devices] + self.hw_irqs:
            for line, _ in specs:
                if line in lines:
                    raise DtError('interrupt %d is used by both %s and %s: shared interrupt lines are not '
                                  'supported' % (line, lines[line].path(), node.path()), node.loc)
                lines[line] = node
        ipi = [n for n in self.root.walk() if 'ipi' in n.labels and not why_disabled(n)]
        if ipi:
            specs = dict(self.hw_irqs).get(ipi[0])
            if not specs:
                raise DtError("%s is labelled 'ipi': it needs a binding with \"driver\": null and an 'interrupts' property"
                              % ipi[0].path(), ipi[0].loc)
            for node, others in [(d.node, d.irqs) for d in self.devices] + self.hw_irqs:
                for line, prio in others:
                    if self.prio(prio) > self.prio(specs[0][1]):
                        raise DtError("interrupt %d of %s: priority %d is less urgent than the inter-processor "
                                      "interrupt (%s, priority %d): the IPI must be the least urgent line"
                                      % (line, node.path(), self.prio(prio), ipi[0].path(), self.prio(specs[0][1])), node.loc)
        # Of hardware without a driver, too: the code of the chip uses it.
        # 칩 코드가 쓰므로 드라이버가 없는 하드웨어도 포함한다.
        self.regs = [(d.node, a, s) for d in self.devices for a, s in d.regs]
        self.regs += [(n, a, s) for n in self.hardware + ([self.ctrl] if self.ctrl is not None else []) for a, s in self.registers(n)]
        spans = sorted(((a, a + s, n) for n, a, s in self.regs), key=lambda x: x[:2])
        for (a0, e0, n0), (a1, e1, n1) in zip(spans, spans[1:]):
            if a1 < e0:
                raise DtError("register ranges overlap: %s (0x%08x..0x%08x) and %s (0x%08x..0x%08x)"
                              % (n0.path(), a0, e0 - 1, n1.path(), a1, e1 - 1), n1.loc)
        self.check_bus_addresses()
        self.check_dma_channels()
        for name, want in (('stdout-path', 'serial'), ('kw,system-timer', 'timer')):
            dev = self.by_node.get(self.chosen_node(name))
            if dev is not None and dev.binding['class'] not in (want, TEST_CLASS):
                raise DtError("chosen '%s' must name a device of class '%s', but %s (driver \"%s\") is of class '%s'"
                              % (name, want, dev.node.path(), dev.binding['driver'], dev.binding['class']),
                              self.chosen_prop(name).loc)
            if dev is not None and name == 'kw,system-timer' and 'kw,always-on' not in dev.node.props:
                raise DtError("chosen 'kw,system-timer' names %s, which has no 'kw,always-on;': kw_pm_suspend() would stop the "
                              "time of the kernel" % dev.node.path(), self.chosen_prop(name).loc)
        self.collect_partitions()
        self.collect_guards()

    def check_bus_addresses(self):
        """An address or chip select of a bus that is not memory mapped (I2C, SPI, SPMI) belongs to one device."""
        found = {}
        for node in [d.node for d in self.devices] + self.hardware:
            entries = reg_entries(node)
            if not entries or cpu_address(node, entries[0][0]) is not None:
                continue
            other = found.setdefault((node.parent, entries[0][0]), node)
            if other is not node:
                raise DtError("%s and %s have the same address 0x%x on their bus: delete or disable one of them"
                              % (other.path(), node.path(), entries[0][0]), node.loc)

    def check_dma_channels(self):
        """A channel of a DMA controller (class "dma": cell 0 of a 'dmas' entry) has one user."""
        users = {}
        for node in self.root.walk():
            if 'dmas' not in node.props or why_disabled(node):
                continue
            for provider, cells in specifier_list(node, 'dmas'):
                dma = self.by_node.get(provider)
                if dma is None or dma.binding['class'] != 'dma' or not cells:
                    continue
                channel = (provider, cells[0])
                if channel in users:
                    raise DtError("channel %d of %s is named by two 'dmas' entries, of %s and of %s: a channel has one user"
                                  % (cells[0], provider.path(), users[channel].path(), node.path()), node.props['dmas'].loc)
                users[channel] = node
                self.dma_slots = max(self.dma_slots, cells[0] + 1)

    def prio(self, prio):
        """Priority of a line; without a number in the devicetree: the default, else the least urgent one."""
        if prio is not None:
            return prio
        return self.irq_prio_default if self.irq_prio_default is not None else self.levels - 1

    # -- /chosen -------------------------------------------------------------
    # /chosen 노드
    def chosen_prop(self, name):
        ch = self.root.children.get('chosen')
        return ch.props.get(name) if ch is not None else None

    def chosen_node(self, name):
        p = self.chosen_prop(name)
        return self.path_target(p) if p is not None else None

    def chosen_number(self, name):
        p = self.chosen_prop(name)
        if p is not None and p.u32() == 0:
            raise DtError("chosen '%s' must not be 0" % name, p.loc)
        return p.u32() if p is not None else None

    # -- order ---------------------------------------------------------------
    # 순서
    def order(self):
        if len(self.devices) > MAX_DEVICES:
            raise DtError('%d devices: at most %d are supported' % (len(self.devices), MAX_DEVICES))
        for d in self.devices:
            for dep in d.deps:
                if dep.is_module and not d.is_module:
                    raise DtError("%s is built in but needs %s, whose driver \"%s\" is a loadable module"
                                  % (d.node.path(), dep.node.path(), dep.binding['driver']), d.node.loc)
        # Early = probed before the scheduler starts: the console, the system
        # timer, watchdogs (a loader may have armed them, and the probes of the
        # others can last longer than their time-out), drivers marked "early",
        # and everything those need.
        # Early는 스케줄러 시작 전에 탐색한다는 뜻이다. 콘솔, 시스템 타이머, watchdog, "early" 표시가 있는 드라이버와 이들에
        # 필요한 모든 항목이다. 로더가 watchdog을 켰을 수 있고 다른 장치의 탐색 시간이 타임아웃보다 길 수 있다.
        todo = [d for d in self.devices if (d.binding.get('early') or d.binding['class'] == 'watchdog') and not d.is_module]
        for name in ('stdout-path', 'kw,system-timer'):
            d = self.by_node.get(self.chosen_node(name))
            if d is not None and not d.is_module:
                todo.append(d)
        while todo:
            d = todo.pop()
            if not d.early:
                d.early = True
                todo += d.deps
        todo = sorted(self.devices, key=lambda d: (d.is_module, not d.early, d.src_index))
        done = []
        while todo:
            for d in todo:
                if all(dep in done for dep in d.deps):
                    done.append(d)
                    todo.remove(d)
                    break
            else:
                chain = [todo[0]]
                while True:
                    nxt = [dep for dep in chain[-1].deps if dep in todo][0]
                    if nxt in chain:
                        chain = chain[chain.index(nxt):] + [nxt]
                        break
                    chain.append(nxt)
                raise DtError('devices depend on each other in a loop: %s'
                              % ' -> '.join(d.node.path() for d in chain), chain[0].node.loc)
        self.devices = done
        if sum(len(d.deps) for d in done) > 255:
            raise DtError('more than 255 dependencies between devices')

    # -- aliases, chosen, memory, partitions ---------------------------------
    # 별칭, chosen, 메모리, 파티션
    def path_target(self, prop, seen=()):
        """Node named by a chosen / aliases property: &label or "/path". seen: the aliases that led to this one."""
        if prop.comps and prop.comps[0][0] == 'str':
            text = prop.string().split(':')[0]
            al = self.root.children.get('aliases')
            if not text.startswith('/') and al is not None and text in al.props:
                if text in seen:
                    raise DtError("alias '%s' names itself: %s" % (text, ' -> '.join(seen[seen.index(text):] + (text,))),
                                  al.props[text].loc)
                return self.path_target(al.props[text], seen + (text,))
            return _lookup_path(self.root, Ref('path', text, prop.loc))
        return prop.target()

    def aliases(self):
        al = self.root.children.get('aliases')
        out = []
        if al is None:
            return out
        for name, p in al.props.items():
            if not re.fullmatch(r'[0-9a-z-]{1,31}', name):
                raise DtError("alias name '%s': 1 to 31 characters from [0-9a-z-]" % name, p.loc)
            if len(p.comps) != 1 or p.comps[0][0] not in ('path', 'str'):
                raise DtError("alias '%s' must be a node path: write  %s = &label;  (no < >)" % (name, name), p.loc)
            node = self.path_target(p, (name,))
            dev = self.by_node.get(node)
            if dev is None:
                if not why_disabled(node):
                    raise DtError("alias '%s' points to %s, which is enabled but has no driver: "
                                  "kw_dev_find() finds devices only" % (name, node.path()), p.loc)
                self.notes.append("alias '%s' points to %s, which is not a device of this image" % (name, node.path()))
                continue
            if len(name) > 15:
                raise DtError("alias '%s' is longer than 15 characters: too long for the name of a device" % name, p.loc)
            dev.names.append(name)
            out.append((name, dev))
        return sorted(out, key=lambda x: x[0])

    def chosen(self):
        ch = self.root.children.get('chosen')
        out = {'mem': [], 'num': {}, 'dev': [], 'ram': []}
        for name, p in ch.props.items() if ch is not None else ():
            if name in CHOSEN_NUMBERS:
                out['num'][name] = self.chosen_number(name)
            elif name in MEM_REGIONS:
                node = self.path_target(p)
                if why_disabled(node):
                    raise DtError("/chosen: '%s' names %s, which has %s" % (name, node.path(), why_disabled(node)), p.loc)
                entries = reg_entries(node)
                if len(entries) != 1 or cpu_address(node, entries[0][0]) is None or not entries[0][1]:
                    raise DtError("chosen '%s' must point to a node with exactly one memory-mapped 'reg' "
                                  "entry" % name, p.loc)
                out['mem'].append((name[3:].upper().replace('-', '_'), entries[0][0], entries[0][1], node))
            elif name in CHOSEN_DEVICES:
                node = self.path_target(p)
                key = {'stdout-path': 'CONSOLE'}.get(name, name[3:].upper().replace('-', '_'))
                dev = self.by_node.get(node)
                if dev is None:
                    raise DtError("chosen '%s' points to %s, which is not a device: %s"
                                  % (name, node.path(), why_disabled(node) or 'it has no driver'), p.loc)
                out['dev'].append((key, dev))
            else:
                raise DtError("unknown property '%s' in /chosen%s"
                              % (name, near(name, CHOSEN_DEVICES + MEM_REGIONS + CHOSEN_NUMBERS)), p.loc)
        for node in self.more_ram:
            entries = reg_entries(node)
            if len(entries) != 1 or cpu_address(node, entries[0][0]) is None or not entries[0][1]:
                raise DtError("the memory %s must have exactly one memory-mapped 'reg' entry" % node.path(), node.loc)
        mem = sorted(out['mem'] + [('', *reg_entries(n)[0], n) for n in self.more_ram], key=lambda m: m[1])
        for a, b in zip(mem, mem[1:]):
            if a[1] + a[2] > b[1]:
                raise DtError('memory regions %s and %s overlap' % (a[3].path(), b[3].path()), b[3].loc)
        for key, base, size, node in mem:
            for dev, start, length in self.regs if key in RAM_REGIONS or not key else ():
                if start < base + size and base < start + length:
                    if not key:
                        raise DtError("register range 0x%08x..0x%08x of %s lies in the memory %s (0x%08x..0x%08x)"
                                      % (start, start + length - 1, dev.path(), node.path(), base, base + size - 1), dev.loc)
                    raise DtError("register range 0x%08x..0x%08x of %s lies in the memory %s (0x%08x..0x%08x), which /chosen "
                                  "gives to the images (kw,%s)" % (start, start + length - 1, dev.path(), node.path(), base,
                                                                   base + size - 1, key.lower().replace('_', '-')), dev.loc)
        code = [m for m in mem if m[0] == 'CODE_RAM']
        if 'kw,loader-ram-size' in out['num'] and (not code or out['num']['kw,loader-ram-size'] >= code[0][2]):
            raise DtError("chosen 'kw,loader-ram-size' = 0x%x does not fit into the code RAM (kw,code-ram)"
                          % out['num']['kw,loader-ram-size'], ch.props['kw,loader-ram-size'].loc)
        out['ram'] = [self.ram(*m) for m in mem if m[0] != 'ROM']
        return out

    def ram(self, key, base, size, node):
        """One RAM of the chip, for the system heap and for kw_dt_ram[]."""
        for name, p in node.props.items():
            if name not in RAM_PROPS + ('device_type', 'reg', 'status') + (('compatible',) if key else ()):
                raise DtError("property '%s' of the memory %s is not known%s" % (name, node.path(), near(name, RAM_PROPS)), p.loc)
        flags, core, keep = [], 0, []
        for name, flag in RAM_LIMITS.items():
            if name in node.props:
                flags.append(flag)
                if name != 'kw,one-core':
                    node.props[name].flag()
        if 'kw,one-core' in node.props:
            p, cpus = node.props['kw,one-core'], self.root.children.get('cpus')
            core = p.u32()
            if core > 254 or cpus is not None and core >= len(cpus.children):
                raise DtError("'kw,one-core' = <%d> in %s: there is no such core" % (core, node.path()), p.loc)
        if 'kw,heap' in node.props:
            p = node.props['kw,heap']
            if p.string() not in ('on', 'off'):
                raise DtError("'kw,heap' of %s must be \"on\" or \"off\", not \"%s\"" % (node.path(), p.string()), p.loc)
            flags = [] if p.string() == 'on' else ['OFF'] + flags
        if 'kw,heap-keep-out' in node.props:
            p = node.props['kw,heap-keep-out']
            cells = p.ints()
            if not cells or len(cells) % 2:
                raise DtError("'kw,heap-keep-out' of %s has %d cells: expected pairs of offset and size" % (node.path(), len(cells)), p.loc)
            keep = sorted([cells[i], cells[i + 1]] for i in range(0, len(cells), 2))
            for (at, length), (after, _) in zip(keep, keep[1:] + [[size, 0]]):
                if not length or at + length > after:
                    raise DtError("'kw,heap-keep-out' of %s: the part at 0x%x with 0x%x bytes is empty, overlaps the next one or "
                                  "leaves the memory" % (node.path(), at, length), p.loc)
        return {'path': node.path(), 'base': base, 'size': size, 'use': key.lower(), 'flags': flags, 'core': core,
                'keep_out': keep, 'dma': 'kw,no-dma' not in node.props}

    def collect_partitions(self):
        """All partitions of the enabled storage devices of the board. Their numbers
        (kw,index) are a contract between images, releases and derived boards, so nothing here counts positions."""
        hw_names = {'partitions': 0, 'partitions-boot1': 1, 'partitions-boot2': 2}
        for node in self.root.walk():
            cp = node.props.get('compatible')
            if cp is None or 'fixed-partitions' not in cp.strings() or why_disabled(node):
                continue
            owner = None
            for a in node.ancestors():
                if a in self.by_node:
                    owner = self.by_node[a]
                    break
            if owner is None:
                raise DtError("%s holds partitions, but no node above it is a storage device with a driver" % node.path(), node.loc)
            if owner.is_module:             # the partition layer and a mounted file system hold no reference on it
                                            # 파티션 계층과 마운트한 파일 시스템은 이 장치의 참조를 유지하지 않는다.
                raise DtError("%s holds partitions, but its driver \"%s\" is a loadable module: only a built-in driver can "
                              "serve them" % (owner.node.path(), owner.binding['driver']), node.loc)
            if node.name not in hw_names:
                raise DtError("a fixed-partitions node must be named 'partitions', 'partitions-boot1' or "
                              "'partitions-boot2', not '%s'" % node.name, node.loc)
            unit = owner.binding.get('partition-unit')
            if unit is None:
                raise DtError('%s holds partitions, but the binding of driver "%s" has no "partition-unit"'
                              % (owner.node.path(), owner.binding['driver']), node.loc)
            capacity = None
            if hw_names[node.name] == 0 and 'size' in owner.node.props:
                cells = owner.node.props['size'].ints()
                if len(cells) not in (1, 2):
                    raise DtError("'size' of %s must be one or two cells: the capacity in bytes" % owner.node.path(),
                                  owner.node.props['size'].loc)
                capacity = cells[0] if len(cells) == 1 else (cells[0] << 32) | cells[1]
            prev_end = 0
            for child in node.children.values():
                entries = reg_entries(child)
                if len(entries) != 1:
                    raise DtError("partition %s needs exactly one 'reg' entry <offset size>" % child.path(), child.loc)
                off, size = entries[0]
                label = child.props['label'].string() if 'label' in child.props else child.base_name
                for pname in child.props:
                    if pname not in PARTITION_PROPS:
                        raise DtError("property '%s' is not supported in a partition%s" % (pname, near(pname, PARTITION_PROPS)),
                                      child.props[pname].loc)
                if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9 ._+-]{0,30}', label):
                    raise DtError("partition label \"%s\": 1 to 31 characters from [A-Za-z0-9 ._+-], starting with a letter or "
                                  "digit" % label, child.loc)
                for flag in ('read-only', 'kw,guarded'):
                    if flag in child.props:
                        child.props[flag].flag()
                index = child.props['kw,index'].u32() if 'kw,index' in child.props else None
                if index is None or index > 254:
                    raise DtError("partition \"%s\" needs 'kw,index = <n>' (0 to 254): the number by which other images know it"
                                  % label, child.loc)
                if off % unit or size % unit or size == 0:
                    raise DtError("partition \"%s\": offset 0x%x and size 0x%x must be non-zero multiples of "
                                  "%d bytes (unit of %s)" % (label, off, size, unit, owner.node.path()), child.loc)
                if off < prev_end:
                    raise DtError("partition \"%s\" overlaps the previous partition (or is out of order)" % label, child.loc)
                prev_end = off + size
                if capacity is not None and prev_end > capacity:
                    raise DtError("partition \"%s\" ends at 0x%x, but %s has only 0x%x bytes (property 'size')"
                                  % (label, prev_end, owner.node.path(), capacity), child.loc)
                if off // unit > 0xFFFFFFFF or size // unit > 0xFFFFFFFF:
                    raise DtError("partition \"%s\" does not fit in 32-bit unit numbers" % label, child.loc)
                if c_ident(label).upper() in ('RO', 'GUARDED'):
                    raise DtError("partition label \"%s\" is reserved (KW_PART_%s is a flag)" % (label, c_ident(label).upper()), child.loc)
                self.partitions.append({
                    'label': label, 'enum': 'KW_PART_' + c_ident(label).upper(), 'dev': owner,
                    'hw': hw_names[node.name], 'start': off // unit, 'count': size // unit,
                    'ro': 'read-only' in child.props, 'node': child, 'number': index, 'unit': unit,
                    'guarded': 'read-only' in child.props or 'kw,guarded' in child.props or 1 <= index <= 4})
        seen, numbers = {}, {}
        for p in self.partitions:                   # one number each, 0 to 254: never more than 255 partitions
                                                    # 각각 0~254 중 번호 하나를 쓰므로 파티션은 최대 255개다.
            if seen.setdefault(p['enum'], p) is not p:
                raise DtError("two partitions are called \"%s\"" % p['label'], p['node'].loc)
            other = numbers.setdefault(p['number'], p)
            if other is not p:
                raise DtError("partitions \"%s\" (%s) and \"%s\" both have kw,index %d"
                              % (other['label'], other['node'].path(), p['label'], p['number']), p['node'].loc)
        slots = self.boot_slots()
        for p in slots:
            if p['dev'] is not slots[0]['dev']:     # a loader reads one medium, and one unit goes for all slots
                                                    # 로더는 매체 하나를 읽고 모든 slot에 같은 단위를 쓴다.
                raise DtError('boot slots (kw,index 1 to 4) lie on two devices: "%s" on %s, "%s" on %s'
                              % (slots[0]['label'], slots[0]['dev'].node.path(), p['label'], p['dev'].node.path()), p['node'].loc)

    def collect_guards(self):
        """The areas that nobody writes until somebody opens them (kw/guard.h): the partitions first, then both boot areas of
        every eMMC as a whole, whether they hold partitions or not."""
        self.guards = [{'ident': c_ident(p['label']).upper(), 'dev': p['dev'], 'hw': p['hw'], 'start': p['start'], 'count': p['count'],
                        'ro': p['ro'], 'whole': False, 'slot': p['number'] if 1 <= p['number'] <= 4 else 0, 'loc': p['node'].loc}
                       for p in self.partitions if p['guarded']]
        self.guards += [{'ident': '%s_BOOT%d' % (d.ident.upper(), hw), 'dev': d, 'hw': hw, 'start': 0, 'count': 0xFFFFFFFF,
                         'ro': False, 'whole': True, 'slot': 0, 'loc': d.node.loc}
                        for d in self.devices if d.binding['class'] == 'mmc' for hw in (1, 2)]
        seen = set()
        for g in self.guards:
            if g['ident'] in seen:
                raise DtError('the partition "%s" has the name of a whole boot area: choose another label' % g['ident'], g['loc'])
            seen.add(g['ident'])
        if len(self.guards) > MAX_GUARDS:
            raise DtError("%d areas are closed for writing, at most %d can be: boot slots, partitions with 'read-only' or "
                          "'kw,guarded', and two for each eMMC" % (len(self.guards), MAX_GUARDS), self.guards[MAX_GUARDS]['loc'])

    def boot_slots(self):
        """The partitions that loader and firmware copies lie in, by their numbers, whatever they are called."""
        return sorted((p for p in self.partitions if 1 <= p['number'] <= 4), key=lambda p: p['number'])

    def validate(self):
        for name, p in self.root.props.items():
            if name not in ROOT_PROPS:
                raise DtError("property '%s' is not known in the root node%s" % (name, near(name, ROOT_PROPS)), p.loc)
        if 'kw,placeholder' in self.root.props:
            self.root.props['kw,placeholder'].flag()
        cpus = self.root.children.get('cpus')
        for node in self.root.walk():
            status(node)
            compats = node.props['compatible'].strings() if 'compatible' in node.props else []
            kind = next((c for c in compats if c in STRUCTURAL), None)
            if cpus is not None and node is cpus:
                check_props(node, '/cpus', CPUS_PROPS)
            elif cpus is not None and node.parent is cpus:
                check_props(node, 'a node of /cpus', CPU_PROPS)
            elif kind is not None and not any(c in self.bindings for c in compats):
                check_props(node, 'a "%s"' % kind, STRUCTURAL[kind])
            if node.parent is not None:
                reg_entries(node)

    def run(self):
        self.validate()
        self.find_controller()
        self.select()
        self.collect_spi_flash()
        self.evaluate()
        self.check_board()
        self.collect_mmc()
        self.order()
        self.alias_list = self.aliases()
        self.chosen_info = self.chosen()
        self.collect_dma_closed()
        return self

    def drop_late(self):
        """Marks the devices that are not early, with all below them, for a second run on the same tree. True if there are any."""
        late = [d.node for d in self.devices if not d.early]
        for node in late:
            for n in node.walk():
                n.dropped = True
        return bool(late)


def check_props(node, what, known):
    for name, p in node.props.items():
        if name not in known:
            raise DtError("property '%s' of %s is not known in %s%s" % (name, node.path(), what, near(name, known)), p.loc)


def _lookup_path(root, r):
    node = root
    for part in [x for x in r.target.split('/') if x]:
        if part not in node.children:
            raise DtError("path \"%s\" does not exist (no '%s' in %s)" % (r.target, part, node.path()), r.loc)
        node = node.children[part]
    return node
