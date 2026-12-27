"""The virtual chip on its board: ROM and RAM, two cores, controllers, media, and the watch that is kept over all of them.

A `Bench` puts images into slots, resets the machine, lets it run from one image to the next and notes in `faults` everything that
breaks contract 2.5, 3.1, 3.2, 4.2, 5 or 7, whatever the scenario is about. A scenario only has to say what is special about it.

The three binaries are never changed. The test sees the places where images begin (the entry in their headers), the memory, and the
pins of the models. Time: on a Cortex-M0 one simulator step counts as two CPU cycles, on a Cortex-M3 it is one clock and every
instruction takes its cycles, see cmsim/README.md.
"""
import json
import math
import os
import re
import struct
import sys

import contract as c
from hosts import Clocks, DwMshc, PlaceholderSpi, PlaceholderUart, Sdhci
from cmsim import EmuError, Machine
from media import Emmc, Nor, Sender

HERE = os.path.dirname(os.path.abspath(__file__))
TEST_PORT = 0x4FFF0000                                   # not part of any chip: how the stand-in firmware reaches a state word
                                                         # 어떤 칩에도 속하지 않는다. 대체 펌웨어가 상태 워드에 접근하는 방법이다.
#        CPU         cycles of a step, steps one stage may take: more than twice the longest way through a ROM (on the Cortex-M3
#                    that is an image of 50 KiB at 115200 baud, about 37 million clocks), steps a firmware gets to do what is asked
# 한 단계의 CPU 사이클 수, 부팅 단계별 최대 스텝 수(ROM 최장 경로의 두 배 초과, Cortex-M3에서는 115200 baud로 50 KiB 이미지에 약
# 3,700만 클록), 요청을 처리할 펌웨어의 허용 스텝 수
TIMES = {"cortex-m0": (2, 6_000_000, 1_000_000),
         "cortex-m3": (1, 90_000_000, 24_000_000)}
HANG_LIMIT = 20_000                                      # steps the runner waits before it plays the watchdog for a hanging stub
                                                         # 멈춘 스텁에 대해 실행기가 watchdog 역할을 하기 전까지 기다리는 스텝 수
VTOR, MPU_CTRL = 0xE000ED08, 0xE000ED94                  # [7] registers of the system control space
                                                         # [7] 시스템 제어 공간의 레지스터
NVIC_ENABLED, SYSTICK = 0xE000E100, 0xE000E010


def load_chip(name):
    """chips/<name>.json, or the path of such a file."""
    path = name if os.path.sep in name or name.endswith(".json") else os.path.join(HERE, "chips", name + ".json")
    with open(path, encoding="utf-8") as file:
        raw = json.load(file)

    def number(value):
        if isinstance(value, dict):
            return {number(k): number(v) for k, v in value.items()}
        if isinstance(value, str):
            return int(value, 0) if re.fullmatch(r"0x[0-9A-Fa-f]+|\d+", value) else value
        return tuple(map(number, value)) if isinstance(value, list) else value
    return c.Chip(**{key: number(value) for key, value in raw.items() if key != "about"})


def boards():
    """{board: chip} of every file in chips/ that describes boards."""
    found = {}
    for name in sorted(os.listdir(os.path.join(HERE, "chips"))):
        chip = load_chip(os.path.join(HERE, "chips", name))
        found.update(dict.fromkeys(chip.boards, chip))
    return found


def chip_of_board(name):
    return boards().get(name)


class TestPort:
    """How the stand-in firmware sets a state word without an eMMC and NOR driver of its own. Real firmware never touches it.

        +0 medium code, +4 slot, +8 offset in the slot, +C word: read it, or set it the way the medium can
    """

    def __init__(self, bench):
        self.bench, self.regs = bench, [0, 0, 0]

    def read(self, addr, size, core):
        medium, slot, offset = self.regs
        return int.from_bytes(self.bench.peek(slot, offset, 4, medium), "little") if addr - TEST_PORT == 12 else 0

    def write(self, addr, size, value, core):
        index = (addr - TEST_PORT) // 4
        if index < 3:
            self.regs[index] = value
            return
        medium, slot, offset = self.regs
        area, base = c.PLACES[medium][slot]
        if medium == c.NOR:
            self.bench.nor.program(base + offset, value.to_bytes(4, "little"))
        else:
            store, at = self.bench.emmc.areas[area], base + offset
            if at // c.BLOCK in store.lost:                # nothing to read and change: the block is written anew [2.5]
                                                           # 읽어서 수정할 내용이 없으므로 블록을 새로 쓴다 [2.5].
                store.write(at // c.BLOCK * c.BLOCK, (b"\xFF" * (at % c.BLOCK) + value.to_bytes(4, "little")).ljust(c.BLOCK, b"\xFF"))
            else:
                store.write(at, value.to_bytes(4, "little"))


class System:
    """The system block of a chip that has one.

        +0 number of the reading core, +4 raise the interrupt between cores (1 << core), +8 take it back, +C release cores from
        reset: nothing on these chips, whose cores all leave the reset together
    """

    SIZE = 0x10

    def __init__(self, bench, irq):
        self.bench, self.irq = bench, irq

    def read(self, offset, core):
        if offset:
            self.bench.violation(f"system block: read at {offset:X}")
        return core

    def write(self, offset, value):
        if self.bench.stage != "fw" or offset not in (4, 8, 12):
            self.bench.violation(f"system block: write of {value:08X} at {offset:X}")
        elif offset != 12:
            for cpu in self.bench.machine.cores:
                if value >> cpu.index & 1:
                    cpu.set_line(self.irq, offset == 4)


class Entry:
    """What the runner recorded when an image was about to execute its first instruction."""

    def __init__(self, stage, slot, image, block, regs):
        self.stage, self.slot, self.image, self.block, self.regs = stage, slot, image, block, regs
        self.info = c.Info.parse(block[c.INFO_AT:])
        self.request = block[c.REQUEST_AT:c.REQUEST_AT + 12]

    @property
    def how(self):
        return self.info.bl1_how if self.stage == "bl1" else self.info.fw_how

    def __str__(self):
        return f"{self.stage} slot {self.slot} how {self.how} v{self.image.header.version:#x}"


class Run:
    """One start of the machine: the images that began, and how it ended.

    end: "fw" the firmware began, "ask" the ROM asked for a file that nobody offers, "hang" a hanging stub is running,
         "fault" or "limit".
    """

    def __init__(self):
        self.entries, self.end = [], None
        self.resets = []                                 # the 12 request bytes at every reset that a loader asked for
                                                         # 로더가 요청한 리셋마다 기록한 요청 12바이트
        self.transfers = []                              # (number of `?`, answers) of the ROM between two resets
                                                         # 두 리셋 사이 ROM의 `?` 개수와 응답
        self.first_request = None                        # the 12 request bytes when the ROM first touched a medium
                                                         # ROM이 처음 매체에 접근할 때의 요청 12바이트
        self.info = None                                 # the information block at the end
                                                         # 마지막 정보 블록

    def __str__(self):
        return " -> ".join(["rom"] + [str(e) for e in self.entries] + ([] if self.end == "fw" else [self.end or "?"]))


class Bench:
    def __init__(self, chip, rom, medium=c.EMMC_BOOT, verbose=False, sector=True, board=None):
        """board: an entry of chip.boards, None for a chip file without boards: an eMMC of 4 MiB and a SPI NOR of 1 MiB."""
        self.chip, self.rom, self.medium, self.verbose, self.board = chip, rom, medium, verbose, board
        self.cycles_per_step, self.limit, self.patience = TIMES[chip.cpu]
        self.arrivals = {}                               # core -> did it enter the firmware as contract 5.4 says?
                                                         # 각 코어가 계약 5.4대로 펌웨어에 진입했는지 여부
        self.trial_asked = None                          # the slot whose trial word the firmware was told to set
                                                         # 펌웨어가 trial 워드를 설정하도록 지시받은 slot
        self.installing, self.cuts = None, []            # the slot that the firmware was told to write; the media at each write
                                                         # 펌웨어가 쓰도록 지시받은 slot과 쓸 때마다 사용한 매체
        self.cpu_hz, self.stage, self.machine = chip.clock_hz, "tool", None
        self.faults, self.state_writes, self.cut_after, self.typed = [], [], None, 0
        self.now_base = 0
        layout = c.EMMC_USER if medium == c.EMMC_USER else c.EMMC_BOOT
        self.rom_media = (layout, c.NOR)                 # the order of the reference board: eMMC, SPI NOR, then the stream
                                                         # 기준 보드의 순서는 eMMC, SPI NOR, 스트림이다.
        if board:
            self.emmc = Emmc(self, sector=sector, user_size=board["emmc_bytes"])
            self.emmc.present = self.fitted = bool(board["emmc_bytes"])
            self.nor = Nor(self, board["nor_bytes"], board["nor_id"])
        else:
            self.emmc, self.nor, self.fitted = Emmc(self, sector=sector), Nor(self), True
        self.sender = Sender(self)
        self.sender.on_ask = lambda: self._stop("ask")
        self.streamed = []
        self.run = Run()
        self._build()

    # -- the world of the models
    # 모델 환경

    @property
    def now(self):
        return self.machine.steps * self.cycles_per_step if self.machine else 0

    def fifo(self, depth):
        """A loader may not rely on the FIFOs of the chip: contract 3.3 promises that a ROM needs none. It gets one byte."""
        return depth if self.stage == "fw" else 1

    def violation(self, text):
        text = text if self.stage == "tool" else f"{self.stage}: {text}"
        if text not in self.faults:
            self.faults.append(text)

    def _stop(self, reason):
        self.machine.stop(reason)

    def touched(self):
        """A loader sends its first command to a medium."""
        if self.stage == "rom" and self.run.first_request is None:
            self.run.first_request = self.block()[c.REQUEST_AT:c.REQUEST_AT + 12]

    def on_write(self, area, offset, old, new):
        """Contract 2.5 and 4.2: a ROM never writes, a BL1 writes tried words only."""
        if self.stage == "tool" or old == new:
            return
        at = min(i for i in range(len(old)) if old[i] != new[i]) // 4 * 4
        end = max(i for i in range(len(old)) if old[i] != new[i]) + 1
        anew = offset // c.BLOCK in self._stores()[area].lost
        if anew:                                         # nobody can read what was there: all of the block is new, its words first
                                                         # 기존 내용을 읽을 수 없으므로 첫 워드부터 블록 전체를 새로 쓴 것으로
                                                         # 본다.
            at, end = 0, len(new)
        slot, inside = self._where(area, offset + at)
        value = int.from_bytes(new[at:at + 4], "little")
        if self.stage == "fw" and slot and slot == self.installing:
            self.cuts.append((inside, area, offset, old, new, self.stored()))
            return
        self.state_writes.append((self.stage, slot, inside, value))
        text = f"writes {end - at} bytes at slot {slot} offset {inside if inside is None else hex(inside)} ({area})"
        if self.verbose:
            print(f"      {self.stage} {text}: {value:08X}")
        if self.stage == "rom":
            self.violation(text)
        elif self.stage == "bl1" and not (end - at <= 4 and slot in (3, 4) and inside in c.TRIED_AT
                                          and value == c.Header.parse(self.peek(slot, 0, 128)).hdr_crc ^ c.TRIED_XOR):
            self.violation(text + ": not a tried word")
        elif self.stage == "fw":
            crc = c.Header.parse(self.peek(slot, 0, 128)).hdr_crc if slot else 0
            allowed = [(c.CONFIRM_AT, c.CONFIRM_XOR), (c.TRIED_AT[0], c.TRIED_XOR)]
            if slot and slot == self.trial_asked:
                allowed.append((c.TRIAL_AT, c.TRIAL_XOR))
            if anew:                                     # [2.5] the confirm word and 0xFF, whole, and only there
                                                         # [2.5] 이 위치에만 confirm 워드와 0xFF로 블록 전체를 채운다.
                good = slot and inside == c.STATE_AT and new == (crc ^ c.CONFIRM_XOR).to_bytes(4, "little").ljust(c.BLOCK, b"\xFF")
            else:
                good = end - at <= 4 and (inside, value ^ crc) in allowed
            if not good:
                self.violation(text + ": neither a confirm word nor tried[0], and no update was asked for")
            if self.cut_after is not None:
                self.cut_after -= 1
                if self.cut_after == 0:
                    self._stop("power-cut")

    def _stores(self):
        return {**self.emmc.areas, "nor": self.nor.store}

    def stored(self):
        """The content of the media, for a bench where the power comes back: restore()."""
        return {name: dict(store.blocks) for name, store in self._stores().items()}, set(self.nor.programmed)

    def restore(self, stored, torn=None):
        """The media as they were at a write of an installation. torn = (area, offset, bytes): what that write left there."""
        stage, self.stage = self.stage, "tool"
        for name, store in self._stores().items():
            store.blocks = dict(stored[0][name])
        self.nor.programmed = set(stored[1])
        if torn:
            self._stores()[torn[0]].write(*torn[1:])
        self.stage = stage

    def _where(self, area, offset):
        for medium in (self.medium, *self.rom_media):
            for slot, (place, base) in c.PLACES[medium].items():
                if place == area and base <= offset < base + c.SLOT_SIZE[slot]:
                    return slot, offset - base
        return None, None

    # -- the machine
    # 머신

    def _build(self):
        chip, dev = self.chip, self.chip.devices
        options = {"cpu": chip.cpu, "irqs": chip.irq_lines, "prio_bits": chip.priority_bits, "schedule": "cycles"} if chip.vtor else {}
        self.machine = m = Machine(ncores=max(2, chip.cores), **options)
        if chip.cores < 2:
            m.cores[1].halted = True
        if len(self.rom) != chip.rom[1]:
            self.faults.append(f"rom.bin has {len(self.rom)} bytes, the ROM of {chip.name} {chip.rom[1]}")
        m.map_rom(chip.rom[0], self.rom[:chip.rom[1]].ljust(chip.rom[1], b"\xFF"))
        m.map_ram(*chip.code_ram)
        m.map_ram(*chip.data_ram)
        self.clocks = None
        if "system" in dev:
            system, base = System(self, dev["system"]["irq"]), dev["system"]["base"]
            m.map_mmio(base, system.SIZE, lambda addr, size, core: system.read(addr - base, core),
                       lambda addr, size, value, core: system.write(addr - base, value))
        else:
            m.map_mmio(dev["core_number"], 4, lambda addr, size, core: core)
        if "clocks" in dev:
            self.clocks = Clocks(self, dev["clocks"]["reset"])
            self._map("clocks", self.clocks)
        emmc, spi, uart = dev["emmc"], dev["spi"], dev["uart"]
        host = {"dw": DwMshc, "sdhci": Sdhci}[emmc["host"]]
        self.host = host(self, self.emmc, emmc["clock_hz"], emmc.get("fifo_depth", 32))
        self.spi = PlaceholderSpi(self, self.nor, spi["clock_hz"], spi.get("fifo_depth", 16), spi.get("lines", 1))
        self.uart = PlaceholderUart(self, self.sender, uart["clock_hz"], uart["baud"], uart.get("fifo_depth", 16))
        for name, device in (("emmc", self.host), ("spi", self.spi), ("uart", self.uart)):
            self._map(name, device)
        if chip.test_port:
            port = TestPort(self)
            m.map_mmio(TEST_PORT, 16, port.read, port.write)
        m.on_fault = self._on_fault

    def _map(self, name, device):
        base, gates = self.chip.devices[name]["base"], self.chip.devices[name].get("gates", ())
        device.irq = self.chip.devices[name].get("irq") if device.LINE else None      # None: the line goes nowhere
            # None이면 연결된 곳이 없는 라인이다.
        device.level, device.wake = False, None

        def clocked(addr):
            if gates and not self.clocks.open(gates):
                self.violation(f"{name}: access at {addr - base:03X} while its clock is off")
                return False
            return True

        def read(addr, size, core):
            value = device.read(addr - base, size) if clocked(addr) else 0
            if device.irq is not None:
                self._line(device)
            return value

        def write(addr, size, value, core):
            if clocked(addr):
                device.write(addr - base, size, value)
            if device.irq is not None:
                self._line(device)
        self.machine.map_mmio(base, device.SIZE, read, write)

    def _line(self, device):
        """The interrupt line of a device goes to every core. Looked at after each access, and when the device says that it may change."""
        level = device.raised()
        if level != device.level:
            device.level = level
            for cpu in self.machine.cores:
                cpu.set_line(device.irq, level)
        time = device.next_event()
        if time is not None:
            step = max(self.machine.steps + 1, math.ceil(time / self.cycles_per_step))
            if device.wake is None or step < device.wake:
                device.wake = step
                self.machine.at(step, lambda: self._wake(device, step))

    def _wake(self, device, step):
        if device.wake == step:                          # else it is an event of before a reset, or one that came too late
                                                         # 그렇지 않으면 리셋 전 이벤트이거나 너무 늦게 온 이벤트다.
            device.wake = None
            device._sync()
            self._line(device)

    def _on_fault(self, cpu, reason):
        self.violation(f"core {cpu.index} pc {cpu.pc:08X}: {reason}")
        self._stop("fault")

    def block(self):
        """The shared block with its gates [5]."""
        return self.machine.read_bytes(self.chip.data_ram[0], c.GATES_AT + 12 * (max(2, self.chip.cores) - 1))

    # -- media
    # 매체

    def place(self, slot, image, medium=None, **state):
        """Put an image (or ready bytes) into a slot. state: confirm=, trial=, tried= [2.5]."""
        data = c.slot_bytes(image, **state) if isinstance(image, c.Image) else image
        area, base = c.PLACES[medium or self.medium][slot]
        stage, self.stage = self.stage, "tool"
        if (medium or self.medium) == c.NOR:
            for sector in range(base, base + len(data), Nor.SECTOR):
                self.nor.erase(sector)
            self.nor.store.write(base, data)
            self.nor.programmed |= {(base + i) // Nor.UNIT for i in range(0, len(data), Nor.UNIT)
                                    if data[i:i + Nor.UNIT].strip(b"\xFF")}
        else:
            self.emmc.areas[area].write(base, data)
        self.stage = stage

    def destroy(self, slot):
        """[4.2] Step (1) of a writer: the header is gone."""
        self.place(slot, b"\0" * 1024)

    def lose_state(self, slot):
        """[4.4] What a power cut inside a plain write of an eMMC may leave: the state block of the slot cannot be read any more."""
        area, base = c.PLACES[self.medium][slot]
        stage, self.stage = self.stage, "tool"
        self.emmc.areas[area].write(base + c.STATE_AT, c.LOST)
        self.emmc.areas[area].lost.add((base + c.STATE_AT) // c.BLOCK)
        self.stage = stage

    def peek(self, slot, offset, size, medium=None):
        area, base = c.PLACES[medium or self.medium][slot]
        return (self.nor.store if area == "nor" else self.emmc.areas[area]).read(base + offset, size)

    def content(self, slot, medium=None):
        """What a loader needs of a slot: everything up to the end of payload and signature."""
        head = self.peek(slot, 0, c.PAYLOAD_AT, medium)
        size = struct.unpack_from("<I", head, 12)[0]
        if head[:4] != b"KIMG" or size > c.SLOT_SIZE[slot] - c.PAYLOAD_AT:
            return head
        return head + self.peek(slot, c.PAYLOAD_AT, c.rnd(size), medium)

    def word_set(self, slot, offset, xor):
        """Is this state word of the image in the slot set?"""
        crc = struct.unpack("<I", self.peek(slot, 124, 4))[0]
        return struct.unpack("<I", self.peek(slot, offset, 4))[0] == crc ^ xor

    def media(self):
        """For contract.predict(): every medium of the ROM in its order."""
        return [(code, lambda slot, code=code: self.content(slot, code)) for code in self.rom_media]

    # -- running
    # 실행

    def write_request(self, cmd):
        """A firmware asks for something and resets [5.3]."""
        self.machine.write_bytes(self.chip.data_ram[0] + c.REQUEST_AT, c.request(cmd))

    def power_cycle(self):
        """RAM loses its content (0xA5 stands for anything), the devices start anew."""
        base, size = self.chip.data_ram
        self.machine.write_bytes(base, b"\xA5" * size)
        self.machine.write_bytes(self.chip.code_ram[0], b"\xA5" * self.chip.code_ram[1])
        self.emmc.power_cycle()
        self.nor.power_cycle()
        return self.reset(cold=True)

    def offer(self, image):
        """A person at the other end of the UART holds this file ready."""
        self.streamed.append(image)
        self.sender.offer(image.data)

    def reset(self, cold=False):
        """Reset the chip (RAM and media keep their state) and run to the end of the chain. Returns the Run."""
        self.run = run = Run()
        run.cold = cold
        self.typed, self.cut_after = 0, None
        while True:
            again = self._one_reset(run)
            self.uart.flush()
            run.transfers.append((self.sender.asked, list(self.sender.answers)))
            if not again:
                break
            run.resets.append(self.block()[c.REQUEST_AT:c.REQUEST_AT + 12])
            if len(run.resets) > 6:
                run.end = "limit"
                self.faults.append("the chain resets itself for ever")
                break
        run.info = c.Info.parse(self.block()[c.INFO_AT:])
        if self.verbose:
            print(f"      {run}\n        {run.info}")
        return run

    def _one_reset(self, run):
        m = self.machine
        self.stage = "rom"
        for device in (self.host, self.spi, self.uart, self.clocks):
            if device:
                device.reset()
                device.level, device.wake = False, None
        for cpu in m.cores:
            cpu.lines = 0
        self.arrivals = {}
        self.sender.console, self.sender.asked, self.sender.answers = False, 0, []
        self.sender.queue.clear()
        self.marks = [len(self.emmc.log), len(self.nor.frames), len(self.emmc.reads), len(self.nor.reads)]
        ram, size = self.chip.data_ram
        self.private = ram + c.GATES_AT + (12 * (self.chip.cores - 1) + 7) // 8 * 8, ram + size - self.chip.loader_data
        self.kept = m.read_bytes(self.private[0], self.private[1] - self.private[0])
        self.code_before = m.read_bytes(*self.chip.code_ram)
        self.gates = self.block()[c.GATES_AT:]
        m.reset(self.chip.rom[0])
        if self.chip.cores < 2:
            m.cores[1].halted = True
        budget = self.limit
        while True:
            nexts = {"rom": (c.BL1, c.FIRMWARE), "bl1": (c.FIRMWARE,), "fw": ()}[self.stage]
            stops = {image.start for image in self._images() if image.header.type in nexts}
            try:
                reason = m.run(budget, stops)
            except EmuError as error:
                self.violation(f"the simulator gives up: {error.reason}")
                reason = "fault"
            if reason == "until":
                entry = self._arrive(run)
                if entry is None or entry.stage == "fw" and not entry.image.hangs:
                    run.end = "fw" if entry else "fault"
                    return False
                budget = HANG_LIMIT if entry.image.hangs else self.limit
            elif reason == "sysresetreq":
                self._check_protocol()
                if self.uart.sending():
                    self.violation("the chip is reset while the UART is still sending")
                return True
            elif reason == "max_steps":
                run.end = "hang" if budget == HANG_LIMIT else "limit"
                if run.end == "limit":
                    self.faults.append(f"{self.stage} does not come to an end: core 0 at {m.cores[0].pc:08X}")
                return False
            else:
                if reason == "ask":
                    self._check_protocol()
                run.end = reason
                return False

    def _images(self):
        """Every image that could be started now."""
        found = []
        for code in self.rom_media:
            for slot in (1, 2, 3, 4):
                data = self.content(slot, code)
                if data[:4] == b"KIMG" and len(data) > c.PAYLOAD_AT:
                    try:
                        image = c.Image(data, f"slot {slot}")
                        image.place, image.slot = (code, slot), slot
                        image.start
                    except struct.error:
                        continue
                    found.append(image)
        for image in self.streamed:
            image.place, image.slot = None, 0
            found.append(image)
        return found

    def _arrive(self, run):
        """Core 0 is about to execute the first instruction of an image. Which one, and is everything as contract 7 says?"""
        m, core = self.machine, self.machine.cores[0]
        self.uart.flush()
        here = [i for i in self._images() if i.start == core.pc
                and m.read_bytes(i.header.load_addr, len(i.payload)) == i.payload]
        if not here:
            self.violation(f"core 0 jumps to {core.pc:08X}, but no image of the media is loaded there completely")
            return None
        if len(here) > 1 or here[0].place is None:       # equal payloads: the one that was read last
                                                         # 페이로드가 같으면 마지막에 읽은 것을 쓴다.
            last = self._last_read()
            if "K" in self.sender.answers and self.stage == "rom":
                here = [i for i in here if i.place is None][-1:] or here
            else:
                here = [i for i in here if i.place and self._covers(i.place, last)] or here
        image = here[0]
        entry = Entry("bl1" if image.header.type == c.BL1 else "fw", image.slot, image, self.block(), list(core.regs))
        run.entries.append(entry)
        if self.verbose:
            b = entry.block
            print(f"      {entry}\n        pc {core.pc:08X} r0 {core.regs[0]:08X} r1 {core.regs[1]:08X} sp {core.sp:08X} "
                  f"primask {core.primask}\n        {b[:16].hex(' ')}\n        {b[16:32].hex(' ')}\n        {b[32:48].hex(' ')}")

        def must(good, text):
            if not good:
                self.violation(f"at the jump to {entry.stage}: {text}")
        base, info = self.chip.data_ram[0], entry.info
        must(core.regs[0] == base, f"r0 = {core.regs[0]:08X}, not the base of data RAM")
        must(core.regs[1] == c.BOOT_WORD, f"r1 = {core.regs[1]:08X}")
        must(core.msp == image.stack and core.sp == core.msp, f"MSP = {core.msp:08X}, the image says {image.stack:08X}")
        must(core.primask == 1 and core.control == 0 and core.xpsr & 0x3F == 0, "PRIMASK, CONTROL or mode")
        must(entry.block[:4] == bytes(4), f"relay word = {entry.block[:4].hex()}")
        must(not core._scs_read(SYSTICK, 4) & 1, "SysTick runs")
        must(not core._scs_read(NVIC_ENABLED, 4) and not core.pending, "an interrupt is enabled or pending")
        if self.chip.vtor:
            vtor, mpu = core._scs_read(VTOR, 4), core._scs_read(MPU_CTRL, 4)
            must(vtor == self.chip.rom[0], f"VTOR = {vtor:08X}, not the table of the ROM")
            must(not core.basepri and not core.faultmask and not mpu, "BASEPRI, FAULTMASK or MPU")
            must(not core.cfsr and not core.hfsr, "a fault status bit is left over")
        must(entry.block[c.GATES_AT:] == self.gates, "a loader wrote a gate")
        must(info.valid, "information block: version or CRC")
        must(m.read_bytes(self.private[0], len(self.kept)) == self.kept, "a loader wrote data RAM below its own area")
        for other in m.cores[1:self.chip.cores]:
            must(self.chip.rom[0] <= other.pc < sum(self.chip.rom), f"core {other.index} is at {other.pc:08X}, not parked in the ROM")
        self._check_code_ram(must)
        self._check_protocol()
        commands = self.emmc.log[self.marks[0]:]
        if commands:
            must(commands[-1][1] == 0, f"the last eMMC command was CMD{commands[-1][1]}, not CMD0")
        must(not self.nor.selected, "the NOR is selected")
        must(not self.uart.sending(), "the UART is still sending: an image that sets it up at once cuts the byte off")
        self.marks[0], self.marks[1] = len(self.emmc.log), len(self.nor.frames)
        self.code_before = m.read_bytes(*self.chip.code_ram)
        self.stage = entry.stage
        if entry.stage == "fw":
            low = image.header.load_addr
            for other in m.cores[1:self.chip.cores]:
                other.watch_arrival(low, low + len(image.payload), self._enters)
        return entry

    def _enters(self, cpu):
        """[5.4] A parked core is about to execute the first instruction of the firmware."""
        gate = self.block()[c.GATES_AT + 12 * (cpu.index - 1):]
        entry = struct.unpack_from("<I", gate, 8)[0]
        wrong = [name for name, good in (
            (f"pc {cpu.pc:08X}, the gate says {entry:08X}", cpu.pc == entry & ~1), (f"r0 = {cpu.regs[0]:X}", cpu.regs[0] == cpu.index),
            ("interrupts are not masked", cpu.primask == 1), ("CONTROL or mode", cpu.control == 0 and cpu.ipsr == 0)) if not good]
        if wrong:
            self.violation(f"core {cpu.index} leaves its gate with " + ", ".join(wrong))
        self.arrivals[cpu.index] = not wrong

    def _last_read(self):
        """(area, offset) of the last block with payload that the running stage read from a medium."""
        names = [r for r in self.emmc.reads[self.marks[2]:] + self.nor.reads[self.marks[3]:] if r[0] == self.stage]
        for _, area, offset in reversed(names):
            if self._where(area, offset)[1] is not None and self._where(area, offset)[1] >= c.PAYLOAD_AT:
                return area, offset
        return None

    @staticmethod
    def _covers(place, last):
        area, base = c.PLACES[place[0]][place[1]]
        return last is not None and area == last[0] and base <= last[1] < base + c.SLOT_SIZE[place[1]]

    def _check_code_ram(self, must):
        """[6] Of code RAM a loader writes only where the images lie that it loads."""
        base, size = self.chip.code_ram
        before, now = bytearray(self.code_before), bytearray(self.machine.read_bytes(base, size))
        for image in self._images():
            at = image.header.load_addr - base
            total = c.rnd(image.header.payload_size) + c.rnd(image.header.sig_size)
            if 0 <= at < size:
                now[at:at + total] = before[at:at + total]
        must(now == before, "code RAM outside of the loaded images was written")

    def _check_protocol(self):
        """[3.1, 3.2] The frozen use of the media by the ROM."""
        if self.stage != "rom":
            return
        fast, access = False, None
        log = self.emmc.log[self.marks[0]:]
        for i, (_, index, arg, hz) in enumerate(log):
            allowed = {0: (0,), 1: (0x40FF8080,), 2: None, 3: (0x10000,), 7: (0x10000,), 13: (0x10000,), 17: None,
                       6: (0x02B30700, 0x01B30100, 0x01B30200) if self.rom_media[0] == c.EMMC_BOOT else ()}
            if index not in allowed or allowed[index] is not None and arg not in allowed[index]:
                self.violation(f"CMD{index} {arg:08X} is not in contract 3.1")
            if hz > (20_000_000 if fast else 400_000):
                self.violation(f"CMD{index} at {hz:.0f} Hz")
            fast = (fast or index == 7) and index != 0
            if index == 6:
                if i + 1 >= len(log) or log[i + 1][1] != 13:
                    self.violation("CMD6 without CMD13 after it")
                if arg != 0x02B30700 and access != 0x02B30700:
                    self.violation("boot area selected without clearing the old choice first")
                access = arg
        frames = self.nor.frames[self.marks[1]:]
        if frames and [f[1] for f in frames[:4]] != [0xAB, 0x66, 0x99, 0x05] or {f[1] for f in frames} - {0xAB, 0x66, 0x99, 0x05, 3}:
            self.violation("SPI NOR: not the sequence of contract 3.2: " + " ".join(f"{f[1]:02X}" for f in frames[:6]))

    # -- the running firmware, seen from outside
    # 외부에서 본 실행 중인 펌웨어

    def _until(self, good, steps=0):
        """Let the firmware run until good() is true. True, or False when its time is over; or the reason of an early end."""
        self.sender.console = True
        for _ in range((self.patience + steps) // 2000):
            reason = self._go(2000)
            if reason:
                return reason
            if good():
                return True
        return False

    def settle(self):
        """Let the firmware run until every other core has gone through its gate [5.4], and until each core of a CPU with VTOR uses
        the table of the firmware. True if that happened as it should."""
        self.sender.console = True
        if self.chip.cores < 2:
            self.machine.run(20_000)
            return True
        return self._until(self._all_run) is True and all(self.arrivals.values())

    def _all_run(self):
        image, cores = self.run.entries[-1].image, self.machine.cores[:self.chip.cores]
        low = image.header.load_addr
        return len(self.arrivals) == len(cores) - 1 and (not self.chip.vtor or all(
            low <= cpu._scs_read(VTOR, 4) < low + len(image.payload) for cpu in cores))

    def confirm(self, line, slots, cut_after=None):
        """Type a console line and run until the images in `slots` are confirmed. True, False, or "cut" for the planned power cut."""
        self.settle()
        self.cut_after = cut_after
        self.sender.type_line(line)
        self._line_of_uart()
        end = self._until(lambda: all(self.word_set(slot, c.CONFIRM_AT, c.CONFIRM_XOR) for slot in slots))
        return "cut" if end == "power-cut" else end is True

    def ask_for_trial(self, line, slot):
        """Type the console line that makes the firmware ask for a trial of this slot. True when it has asked for the reset; the next
        reset() is that one."""
        self.trial_asked = slot
        self.sender.type_line(line)
        self._line_of_uart()
        end = self._until(lambda: False)
        self.trial_asked = None
        self.uart.flush()
        return end == "sysresetreq" and not self.uart.sending() and not self.nor.selected

    def install(self, line, image, slot):
        """Type the console line that makes the firmware take this file, and send it as the program of kw-rtos does: 512 bytes when it
        asks for them, the rest when it asks again, without a pause and without looking whether they are taken. `slot` is where the
        firmware may write. Returns None, or what went wrong. This is the only place that reads what the firmware prints."""
        data, out, seen = image.data, self.sender.output, 0

        def heard(*ends):
            self._line_of_uart()                         # the last byte leaves the transmitter without an access of the firmware
                                                         # 펌웨어가 접근하지 않아도 마지막 바이트는 송신기에서 나간다.
            return out.endswith(ends) or b"error:" in out[seen:]
        self.settle()
        self.installing, self.cuts, seen = slot, [], len(out)
        self.sender.type_line(line)
        for part in data[:512], data[512:]:
            self._line_of_uart()
            asked = b">%d\r\n" % len(part)
            end = self._until(lambda: heard(asked))
            if end is not True or not out.endswith(asked):
                break
            seen = len(out)
            self.sender.send_file(part)
        else:
            self._line_of_uart()
            end = self._until(lambda: heard(b"kw> "), int(len(data) * self.uart.byte_cycles))
        self.installing = None
        good = end is True and out[seen:] == b"ok\r\nkw> "
        return None if good else f"{end}: " + out[seen:].decode("ascii", "replace").strip()

    def _line_of_uart(self):
        """Somebody types: the UART has something new to do by itself."""
        if self.uart.irq is not None:
            self.uart._sync()
            self._line(self.uart)

    def firmware_sets(self, slot, offset, xor):
        """Give the firmware the time to set a state word. True if it does."""
        return self._until(lambda: self.word_set(slot, offset, xor)) is True

    def _go(self, steps):
        try:
            reason = self.machine.run(steps)
        except EmuError as error:
            self.violation(f"the simulator gives up: {error.reason}")
            return "fault"
        return None if reason == "max_steps" else reason

    @property
    def console(self):
        return self.sender.output.decode("ascii", "replace").strip()


sys.dont_write_bytecode = True
