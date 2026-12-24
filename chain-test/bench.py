"""The virtual chip on its board: ROM and RAM, two cores, controllers, media, and the watch that is kept over all of them.

A `Bench` puts images into slots, resets the machine, lets it run from one image to the next and notes in `faults` everything that
breaks contract 2.5, 3.1, 3.2, 4.2, 5 or 7, whatever the scenario is about. A scenario only has to say what is special about it.

The three binaries are never changed. The test sees the places where images begin (the entry in their headers), the memory, and the
pins of the models. Time: one simulator step counts as two CPU cycles, see m0sim/README.md.
"""
import json
import os
import struct
import sys

import contract as c
from hosts import DwMshc, PlaceholderSpi, PlaceholderUart, Sdhci
from m0sim import EmuError, Machine
from media import Emmc, Nor, Sender

HERE = os.path.dirname(os.path.abspath(__file__))
CYCLES_PER_STEP = 2
TEST_PORT = 0x4FFF0000                                   # not part of any chip: how the stand-in firmware reaches a state word
LIMIT = 6_000_000                                        # steps one stage may take: more than twice the longest way through a ROM
HANG_LIMIT = 20_000                                      # steps the runner waits before it plays the watchdog for a hanging stub


def load_chip(name):
    """chips/<name>.json, or the path of such a file."""
    path = name if os.path.sep in name or name.endswith(".json") else os.path.join(HERE, "chips", name + ".json")
    with open(path, encoding="utf-8") as file:
        raw = json.load(file)

    def number(value):
        if isinstance(value, dict):
            return {k: v if k == "host" else number(v) for k, v in value.items()}
        return tuple(map(number, value)) if isinstance(value, list) else int(value, 0) if isinstance(value, str) else value
    return c.Chip(**{key: value if key == "name" else number(value) for key, value in raw.items() if key != "about"})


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
            self.bench.emmc.areas[area].write(base + offset, value.to_bytes(4, "little"))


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
        self.transfers = []                              # (number of `?`, answers) of the ROM between two resets
        self.first_request = None                        # the 12 request bytes when the ROM first touched a medium
        self.info = None                                 # the information block at the end

    def __str__(self):
        return " -> ".join(["rom"] + [str(e) for e in self.entries] + ([] if self.end == "fw" else [self.end or "?"]))


class Bench:
    def __init__(self, chip, rom, medium=c.EMMC_BOOT, verbose=False, sector=True):
        self.chip, self.rom, self.medium, self.verbose = chip, rom, medium, verbose
        self.cpu_hz, self.stage, self.machine = chip.clock_hz, "tool", None
        self.faults, self.state_writes, self.cut_after, self.typed = [], [], None, 0
        self.now_base = 0
        layout = c.EMMC_USER if medium == c.EMMC_USER else c.EMMC_BOOT
        self.rom_media = (layout, c.NOR)                 # the order of the reference board: eMMC, SPI NOR, then the stream
        self.emmc, self.nor, self.sender = Emmc(self, sector=sector), Nor(self), Sender(self)
        self.sender.on_ask = lambda: self._stop("ask")
        self.streamed = []
        self.run = Run()
        self._build()

    # -- the world of the models

    @property
    def now(self):
        return self.machine.steps * CYCLES_PER_STEP if self.machine else 0

    def violation(self, text):
        if text not in self.faults:
            self.faults.append(f"{text}" if self.stage == "tool" else f"{self.stage}: {text}")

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
        slot, inside = self._where(area, offset + at)
        value = int.from_bytes(new[at:at + 4], "little")
        self.state_writes.append((self.stage, slot, inside, value))
        text = f"writes {end - at} bytes at slot {slot} offset {inside if inside is None else hex(inside)} ({area})"
        if self.verbose:
            print(f"      {self.stage} {text}: {value:08X}")
        if self.stage == "rom":
            self.violation(text)
        elif self.stage == "bl1" and not (end - at <= 4 and slot in (3, 4) and inside in c.TRIED_AT
                                          and value == c.Header.parse(self.peek(slot, 0, 128)).hdr_crc ^ c.TRIED_XOR):
            self.violation(text + ": not a tried word")
        elif self.stage == "fw" and self.cut_after is not None:
            self.cut_after -= 1
            if self.cut_after == 0:
                self._stop("power-cut")

    def _where(self, area, offset):
        for medium in (self.medium, *self.rom_media):
            for slot, (place, base) in c.PLACES[medium].items():
                if place == area and base <= offset < base + c.SLOT_SIZE[slot]:
                    return slot, offset - base
        return None, None

    # -- the machine

    def _build(self):
        chip, dev = self.chip, self.chip.devices
        self.machine = m = Machine(ncores=max(2, chip.cores))
        if chip.cores < 2:
            m.cores[1].halted = True
        if len(self.rom) != chip.rom[1]:
            self.faults.append(f"rom.bin has {len(self.rom)} bytes, the ROM of {chip.name} {chip.rom[1]}")
        m.map_rom(chip.rom[0], self.rom[:chip.rom[1]].ljust(chip.rom[1], b"\xFF"))
        m.map_ram(*chip.code_ram)
        m.map_ram(*chip.data_ram)
        m.map_mmio(dev["core_number"], 4, lambda addr, size, core: core)
        host = {"dw": DwMshc, "sdhci": Sdhci}[dev["emmc"]["host"]]
        self.host = host(self, self.emmc, dev["emmc"]["clock_hz"])
        self.spi = PlaceholderSpi(self, self.nor)
        self.uart = PlaceholderUart(self, self.sender, dev["uart"]["clock_hz"], dev["uart"]["baud"])
        for name, device in (("emmc", self.host), ("spi", self.spi), ("uart", self.uart)):
            self._map(dev[name]["base"], device)
        port = TestPort(self)
        m.map_mmio(TEST_PORT, 16, port.read, port.write)
        m.on_fault = self._on_fault

    def _map(self, base, device):
        self.machine.map_mmio(base, device.SIZE, lambda addr, size, core: device.read(addr - base, size),
                              lambda addr, size, value, core: device.write(addr - base, size, value))

    def _on_fault(self, cpu, reason):
        self.violation(f"core {cpu.index} pc {cpu.pc:08X}: {reason}")
        self._stop("fault")

    def block(self):
        """The shared block with its gates [5]."""
        return self.machine.read_bytes(self.chip.data_ram[0], c.GATES_AT + 12 * (max(2, self.chip.cores) - 1))

    # -- media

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
        for device in (self.host, self.spi, self.uart):
            device.reset()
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
        budget = LIMIT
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
                budget = HANG_LIMIT if entry.image.hangs else LIMIT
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
        must(not core._scs_read(0xE000E010, 4) & 1, "SysTick runs")
        must(not core._scs_read(0xE000E100, 4) and not core.pending, "an interrupt is enabled or pending")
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
        return entry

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

    def settle(self, limit=400_000):
        """Let the firmware run until it has released core 1 [5.4]. True if core 1 executes the firmware."""
        self.sender.console = True
        if self.chip.cores < 2:
            self.machine.run(20_000)
            return True
        image, core = self.run.entries[-1].image, self.machine.cores[1]
        low = image.header.load_addr
        for _ in range(limit // 2000):
            reason = self._go(2000)
            if low <= core.pc < low + len(image.payload):
                return core.primask == 1
            if reason:
                break
        return False

    def confirm(self, line, slots, limit=1_000_000, cut_after=None):
        """Type a console line and run until the images in `slots` are confirmed. True, False, or "cut" for the planned power cut."""
        self.settle()
        self.cut_after = cut_after
        self.sender.type_line(line)
        for _ in range(limit // 2000):
            reason = self._go(2000)
            if reason == "power-cut":
                return "cut"
            if reason:
                return False
            if all(self.word_set(slot, c.CONFIRM_AT, c.CONFIRM_XOR) for slot in slots):
                return True
        return False

    def firmware_runs(self, steps=60_000):
        """Give the firmware some time."""
        self.sender.console = True
        self._go(steps)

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
