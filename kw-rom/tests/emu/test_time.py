#!/usr/bin/env python3
"""kw-rom: every wait of the ROM lasts at least its nominal time, and kw_delay_ms() at most twice as long (machine code on
the simulator).

usage: test_time.py rom.elf numbers.txt image.bin

Bounds are counted polls (TMO() in include/kw/reg.h), so a bound is only as good as KW_DT_POLL_CYCLES and KW_DT_LOOP_CYCLES of
the chip. Here each wait runs into its bound against a device that never answers, and the clocks are counted. This finds
a cycle count that is too large for the code the compiler made. It knows nothing about wait states: those can only make
the real waits longer.

A bound of three seconds has millions of equal turns. Turns are skipped when three polls in a row were exactly alike
except for one register that counts down by one: see class Turns. Every wait up to 100 ms is also counted in full, and
both results must be equal to the clock."""
from bench import expect, main
from kwemu import Machine

DELAY_LIMIT = 2.0


class Turns:
    """Skips the equal turns of a poll loop. poll() is called on every read of a device. The state of the core is compared
    right after that instruction with the states after the last two reads by the same instruction. If the clocks between
    them are equal, and so are all registers and flags except one register that went down by 1 each time, the turns to
    come are the same again: the register is set to KEEP, and the clocks of the turns left out are added up."""
    KEEP = 4

    def __init__(self, machine, enabled):
        self.machine, self.cpu, self.enabled = machine, machine.cores[0], enabled
        self.skipped, self.seen = 0, {}

    def poll(self):
        if self.enabled:
            self.machine.at(self.machine.steps + 1, self.compare)

    def compare(self):
        cpu = self.cpu
        now, regs, flags = self.machine.steps, cpu.regs[:], cpu.xpsr
        history = self.seen.setdefault(regs[15], [])
        history.append((now, regs, flags))
        if len(history) < 3:
            return
        (t0, r0, f0), (t1, r1, f1), (t2, r2, f2) = history[-3:]
        del history[0]
        down = [i for i in range(16) if r1[i] != r2[i]]
        if t2 - t1 == t1 - t0 and f0 == f1 == f2 and len(down) == 1 and r2[down[0]] > self.KEEP and all(
                r0[i] - r1[i] == r1[i] - r2[i] == (i == down[0]) for i in range(16)):
            self.skipped += (r2[down[0]] - self.KEEP) * (t2 - t1)
            cpu.regs[down[0]] = self.KEEP
            self.seen.clear()


def measure(b, function, args, registers, skip):
    """Milliseconds that a call of `function` takes when the devices answer as `registers` says: address -> value or
    function of the number of the read; every other address reads 0 and writes do nothing. An argument that is a text is the
    address of that symbol: a function of a driver gets its device object first."""
    c, count = b.chip, {}
    m = Machine(schedule='cycles')
    m.map_rom(0, c.KW_DT_ROM_SIZE)
    m.map_ram(c.KW_DT_CODE_RAM_BASE, c.KW_DT_CODE_RAM_SIZE)
    m.map_ram(c.KW_DT_DATA_RAM_BASE, c.KW_DT_DATA_RAM_SIZE)
    turns = Turns(m, skip)

    def read(addr, size, core):
        turns.poll()
        value = registers.get(addr, 0)
        if callable(value):
            count[addr] = count.get(addr, 0) + 1
            value = value(count[addr])
        return value
    for base in {c.KW_DT_EMMC0_BASE, c.KW_DT_SPI0_BASE, c.KW_DT_UART0_BASE}:
        m.map_mmio(base, 0x1000, read)
    for device in b.rig().hook_devices:         # registers of the hooks: they work
                                                # 훅 레지스터는 정상 동작한다
        m.map_mmio(device.base, device.size, device.read, device.write)
    elf = m.load_elf(b.rom)
    cpu = m.cores[0]
    args = [elf.symbol(a) if isinstance(a, str) else a for a in args]
    result = cpu.call(elf.symbol(function), *args, sp=c.KW_DT_DATA_RAM_BASE + c.KW_DT_DATA_RAM_SIZE, max_steps=60_000_000)
    return (cpu.cycles + turns.skipped) * 1000 / c.KW_DT_RESET_HZ, result


def waits_of(c):
    """(what, nominal ms, function, arguments, registers, whether the function reports the time-out as -1)"""
    emmc, spi, uart, ram = c.KW_DT_EMMC0_BASE, c.KW_DT_SPI0_BASE, c.KW_DT_UART0_BASE, c.KW_DT_CODE_RAM_BASE
    resets = 1 + c.reset_twice
    waits = [('delay', 10, 'kw_delay_ms', (10,), {}, False)]
    if c.KW_DT_BOOT_EMMC and c.KW_DT_HAS_DW_MSHC:
        ctrl, cmd, status, rint = emmc, emmc + 0x2C, emmc + 0x48, emmc + 0x44
        waits += [
            ('controller reset', 100 * resets, 'dw_mshc_init', ('kw_dev_emmc0',), {ctrl: 7}, True),
            ('clock update', 100, 'dw_mshc_set_clock', ('kw_dev_emmc0', 0), {cmd: 0x80000000}, True),
            ('command acceptance', 100, 'dw_mshc_cmd', ('kw_dev_emmc0', 0x41, 0, 0), {cmd: 0x80000000}, True),
            ('command done', 1000, 'dw_mshc_cmd', ('kw_dev_emmc0', 0x41, 0, 0), {}, True),
            ('busy', 3000, 'dw_mshc_cmd', ('kw_dev_emmc0', 0x41, 0, 0), {rint: 4, status: 0x200}, True),
            ('no data', 1000, 'dw_mshc_read512', ('kw_dev_emmc0', ram), {}, True),
            ('end of data', 1000, 'dw_mshc_read512', ('kw_dev_emmc0', ram), {status: 128 << 17}, True)]
    elif c.KW_DT_BOOT_EMMC:
        reset, clock, present, status = emmc + 0x2F, emmc + 0x2C, emmc + 0x24, emmc + 0x30
        waits += [
            ('controller reset', 100 * resets, 'dwcmshc_init', ('kw_dev_emmc0',), {reset: 0xFF}, True),
            ('internal clock', 100, 'dwcmshc_set_clock', ('kw_dev_emmc0', 0), {clock: 0}, True),
            ('command inhibit', 1000, 'dwcmshc_cmd', ('kw_dev_emmc0', 0x011A0000, 0, 0), {present: 3}, True),
            ('command done', 1000, 'dwcmshc_cmd', ('kw_dev_emmc0', 0x011A0000, 0, 0), {}, True),
            ('busy', 3000, 'dwcmshc_cmd', ('kw_dev_emmc0', 0x061B0000, 0, 0), {status: 1}, True),
            ('no data', 1000, 'dwcmshc_read512', ('kw_dev_emmc0', ram), {}, True),
            ('end of data', 1000, 'dwcmshc_read512', ('kw_dev_emmc0', ram), {status: 0x20}, True)]
    if c.KW_DT_BOOT_NOR:
        waits += [('SPI byte', 10, 'xspi_xfer', ('kw_dev_spi0', 0), {}, True),
                  ('NOR busy', 500, 'spi_nor_init', ('kw_dev_nor0',), {spi + 12: 2, spi + 8: 0xFF}, True)]
    if c.KW_DT_BOOT_STREAM:
        waits += [('UART transmitter', 10, 'xuart_putc', ('kw_dev_uart0', 0x3F), {}, False),
                  ('UART idle', 10, 'xuart_flush', ('kw_dev_uart0',), {}, False),
                  ('UART receiver never empty', 1, 'xuart_init', ('kw_dev_uart0',), {uart + 4: 1}, False),
                  ('first byte of a block', 2000, 'stream_read', (0, ram), {uart + 4: 6}, True),
                  ('next byte of a block', 1000, 'stream_read', (0, ram), {uart + 4: lambda n: 7 if n == 2 else 6}, True)]
    return waits


def bounds(b):
    """S9: every wait against a device that never answers, and the identification of the eMMC against the clock."""
    c, ratios = b.chip, {}
    for what, nominal, function, args, registers, reports in waits_of(c):
        ms, result = measure(b, function, args, registers, True)
        if nominal <= 100:
            expect('time of "%s" counted in full' % what, measure(b, function, args, registers, False), (ms, result))
        if reports:
            expect('result of "%s"' % what, result, 0xFFFFFFFF)
        ratios[what] = ms / nominal
        if ms < nominal:
            raise AssertionError('"%s" ends after %.2f ms, nominal are %d' % (what, ms, nominal))
    if ratios['delay'] > DELAY_LIMIT:
        raise AssertionError('kw_delay_ms() takes %.2f times its nominal time' % ratios['delay'])
    low, high = (pick(ratios, key=ratios.get) for pick in (min, max))
    text = '%d waits: %.3f (%s) to %.2f (%s) times nominal, delay %.3f' % (
        len(ratios), ratios[low], low, ratios[high], high, ratios['delay'])
    if c.KW_DT_BOOT_EMMC:
        text += '; ' + identification(b)
    return text


def identification(b):
    """Supply ramp, a device that never gets ready (1000 tries of 1 ms), a silent one (50 tries)."""
    c, times = b.chip, []
    for absent, least, most in ((False, 1000, 2000), (True, 50, 150)):
        rig = b.rig()
        rig.emmc.never_ready, rig.emmc.absent, rig.emmc.ramp_ms = not absent, absent, 0
        cpu = rig.m.cores[0]
        result = cpu.call(rig.elf.symbol('kw_mmc_init'), rig.elf.symbol('kw_dev_emmc0'), max_steps=4 * c.KW_DT_RESET_HZ)
        expect('kw_mmc_init()', result, 0xFFFFFFFF)
        ramp = (rig.emmc.first_command - rig.emmc.powered) * 1000 / c.KW_DT_RESET_HZ
        ms = cpu.cycles * 1000 / c.KW_DT_RESET_HZ - ramp
        if ramp < c.KW_DT_EMMC0_POWER_MS:
            raise AssertionError('CMD0 goes out %.2f ms after power on, not %d' % (ramp, c.KW_DT_EMMC0_POWER_MS))
        if not least <= ms <= most:
            raise AssertionError('kw_mmc_init() takes %.1f ms, expected %d to %d' % (ms, least, most))
        times.append(ms)
    return 'supply ramp %.2f of %d ms, never ready %.0f ms, silent %.0f ms' % (ramp, c.KW_DT_EMMC0_POWER_MS, *times)


if __name__ == '__main__':
    main(__doc__, bounds)
