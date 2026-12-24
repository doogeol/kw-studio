# kwemu: a Cortex-M0 simulator for the tests of the ROM

kwemu runs the machine code of `rom.elf` and of test images on one or more Cortex-M0 cores that share one memory. It is
plain Python (standard library only) without a build step. It began as a copy, made once and trimmed, of a larger
simulator; it belongs to this project and has no other source.

```python
import sys
sys.path.insert(0, "scripts")
from kwemu import Machine

m = Machine(ncores=2, schedule="cycles")
m.map_rom(0x00000000, 0x4000)
m.map_ram(0x20000000, 0x10000, fill=0xA5)               # not zero: shows what start code really clears
m.map_mmio(0x40000000, 0x1000, read, write)             # read(addr, size, core) -> value; write(addr, size, value, core)
elf = m.load_elf("rom.elf")
m.reset()                                               # every core: MSP and PC from the vector table at 0
print(m.run(8_000_000, until=elf.symbol("rom_jump")))   # 'until', 'max_steps', 'idle', 'sysresetreq' or a stop() reason
crc = m.cores[0].call(elf.symbol("kw_crc32"), 0, 64)   # one function, as in a unit test; returns r0
```

| File | Content |
|---|---|
| `machine.py` | `Machine`: cores, memory map, ELF loader, schedules, `run()`, `stop()`, events of devices (`at()`) |
| `cpu.py` | `Cpu`: registers, exceptions, NVIC, SysTick, system control block, `call()`, error report |
| `thumb.py` | decoder and semantics of every ARMv6-M instruction |
| `bus.py`, `elf.py`, `errors.py` | RAM, ROM and device callbacks; ELF files; `Fault` (becomes a HardFault), `EmuError` (ends the test) |
| `tests/emu/kwemu_selftest.S`, `test_kwemu.py` | the test of the simulator itself; ctest name `sim.selftest` |

**Schedules.** `lockstep`: every core executes one instruction per step. `cycles`: a step is one clock, an instruction
takes its documented Cortex-M0 cycle count (zero wait states, single-cycle multiplier), an exception entry 16. The ROM is
tested with `cycles`, so `Machine.steps` divided by the clock frequency is time.

**Modelled:** all ARMv6-M instructions with exact flags; MSP, PSP, PRIMASK, CONTROL; reset, NMI, HardFault, SVCall,
PendSV, SysTick, 32 interrupts with priorities, tail-chaining, sleep; HardFault for unaligned and unmapped accesses, writes
to ROM, undefined instructions, code in execute-never regions. UNPREDICTABLE instructions and lockup raise `EmuError`: code
that depends on them must not pass a test by accident.

**Not modelled:** wait states, bus contention, the pipeline. DMB, DSB and ISB do nothing, so a missing barrier is not
found. No VTOR, no MPU, no unprivileged mode, no debugger: a Cortex-M0 as the ROM uses it, and no other CPU. Nothing has
been compared with a real Cortex-M0.
