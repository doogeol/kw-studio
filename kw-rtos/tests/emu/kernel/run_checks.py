#!/usr/bin/env python3
"""Runs a firmware from reset under one disturbance and compares its variables.

  run_checks.py STUB FIRMWARE [name=value ...]
    schedule=lockstep|cycles|random   default lockstep
    seed=<n>        default 1
    cores=<n>       of the chip; default: as many as the devicetree of the image has
    ipi=<steps>     every inter-processor interrupt arrives that many steps after it was raised
    line=<gap>      the device line is pended again and again, gap/2 to 3*gap/2 steps apart
    start=direct    no stub: scripts/kwemu/bootstub.py writes the block, every core starts at the image and waits in its
                    kw_arch_park; one that the devicetree does not know stands still there. The block then stands for the last of the RAM before the start: block= changes it, too
    absent=<core>   that core never leaves reset
    slow=<core>     that core answers at start, but then stands still for 50000 steps on its way into the kernel
    cell=open       the hardware lock lets everybody in
    monitor=no      the bus has no global exclusive monitor (Cortex-M3), although the image is built for one
    counter=no      the DWT unit has no cycle counter (Cortex-M3)
    ack=yes         the interrupt between cores is a request that the handler takes back: for an image that is built with
                    KW_SOC_EMU_IPI_ACK
    block=<field>:<value>[,...]     the information block that the image finds differs from that of the stub in these
                    fields: version, cores, flags, bl1_how, fw_how, clk_hz; the CRC fits, unless crc is among them
    resets=<n>      the firmware asks for n resets; each one starts the chip again as the first time, the RAM stays
    exit=<code>     exit code that the firmware must write (default 0); exit=any: it need not end
    expect=<symbol>:<value>[,...]   32-bit variables of the firmware and the values they must have at the end; <symbol>
                    may be an array element, a[1]; the value + means "not 0"
    steps=<max>     default 60000000

Exit status 0 iff the firmware wrote the exit code and every variable has its value."""
import random
import re
import sys

from kwrun import EmuError, GATES, GATE_SIZE, GO, TEST_LINE, Board, Image, bootstub, verdict

NAMES = ('schedule', 'seed', 'cores', 'ipi', 'line', 'start', 'absent', 'slow', 'cell', 'monitor', 'counter', 'ack', 'block', 'resets', 'exit',
         'expect', 'steps')


def signed(value):
    return value - (1 << 32) if value >> 31 else value


def main(args):
    options = dict(x.split('=', 1) for x in args[2:] if '=' in x)
    if len(args) < 2 or len(options) != len(args) - 2 or not set(options) <= set(NAMES):
        print(__doc__)
        return 2
    number = {n: int(options.get(n, d), 0) for n, d in
              (('seed', '1'), ('cores', '0'), ('ipi', '0'), ('line', '0'), ('steps', '60000000'))}
    image = Image(args[1])
    m = Board(args[0], image, number['cores'] or None, options.get('schedule', 'lockstep'), number['seed'],
              direct=options.get('start') == 'direct', acknowledge=options.get('ack') == 'yes',
              **({'global_monitor': False} if options.get('monitor') == 'no' else {}),
              **({'cycle_counter': False} if options.get('counter') == 'no' else {}))
    rnd, delay, gap = random.Random(number['seed']), number['ipi'], number['line']
    if delay:
        for cpu in m.cores:
            def late(irq, now=cpu.set_pending):
                if irq == image.facts['KW_DT_IPI_IRQ']:
                    m.at(m.steps + delay, lambda: now(irq))
                else:
                    now(irq)
            cpu.set_pending = late
    if gap:
        def pend():
            m.cores[0].set_pending(TEST_LINE)
            m.at(m.steps + rnd.randrange(gap // 2, gap * 3 // 2), pend)
        m.at(3000, pend)
    m.cell.open = options.get('cell') == 'open'
    places = {}                                 # core that the devicetree does not know -> where it was seen in the image
                                                # devicetree에 없는 코어와 이미지에서 해당 코어가 발견된 위치
    if m.direct:
        def look():
            for core in m.cores[image.facts['KW_DT_NUM_CPUS']:]:
                places.setdefault(core.index, set()).add(core.pc)
            m.at(m.steps + 997, look)
        m.at(500, look)
    if 'slow' in options:
        core = m.cores[int(options['slow'])]

        def go_on():
            core.halted = False

        def watch():
            if m.read32(m.share + GATES + GATE_SIZE * (core.index - 1)) == GO:
                core.halted = True
                m.at(m.steps + 50_000, go_on)
            else:
                m.at(m.steps + 1, watch)
        m.at(1, watch)
    if 'absent' in options:
        m.cores[int(options['absent'])].halted = True
    resets = 0
    if 'resets' in options:
        def again(machine):
            nonlocal resets
            resets += 1
            machine.start(bootstub.SOFTWARE)
        m.on_sysreset = again
    try:
        if 'block' in options:
            m.change_info(**{n: int(v, 0) for n, v in (x.split(':') for x in options['block'].split(','))})
        why = m.run(number['steps'])
    except EmuError as e:
        why = f'EmuError {str(e)[:1800]}'
    good = why == 'max_steps' or why == 'exit' if options.get('exit') == 'any' else \
        m.exit_code == int(options.get('exit', '0'), 0)
    good = good and resets == int(options.get('resets', '0'))
    seen = [f'{resets} resets'] if 'resets' in options else []
    for item in filter(None, options.get('expect', '').split(',')):
        name, index, value = re.fullmatch(r'(\w+)(?:\[(\d+)\])?:(\+|-?\w+)', item).groups()
        have = m.var(name, int(index or 0))
        if have is None:
            seen.append(f'{name}: no such symbol')
            good = False
            continue
        have = signed(have)
        seen.append(f'{item.split(":")[0]} = {have}')
        good = good and (have != 0 if value == '+' else have == int(value, 0))
    lost = [f'core {core} has no gate and should stand still, but was seen at {", ".join(m.symbolize(a) for a in sorted(at))}'
            for core, at in places.items() if len(at) != 1 or not m.symbolize(min(at)).startswith('kw_arch_park')]
    return verdict(good, f'{image.name}: {len(m.cores)} cores {" ".join(args[2:])}: {why}, exit code '
                         f'{m.exit_code if m.exit_code is None else hex(m.exit_code)}, {m.steps} steps; {", ".join(seen)}', lost)


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
