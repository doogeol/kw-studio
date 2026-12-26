# cmsim: the Cortex-M simulator of the chain test

Plain Python, no build step. It runs ARMv6-M (Cortex-M0) and ARMv7-M (Cortex-M3) machine code on one or more cores that share a
memory. The package was copied into this folder once, by hand; from then on it belongs to the chain test and follows no other copy.
Only `../bench.py` and `../selftest.py` use it.

| File | Content |
|---|---|
| `machine.py` | `Machine`: cores, memory map, `run()`, stop requests and events of devices |
| `cpu.py` | registers, exceptions, NVIC, SysTick, system control space, error report |
| `thumb.py` | decoder and meaning of every ARMv6-M instruction |
| `cpu7.py` | the Cortex-M3: BASEPRI, FAULTMASK, priority groups, VTOR, fault status registers, MPU |
| `thumb2.py` | every ARMv7-M instruction, IT blocks included, with its cycles |
| `bus.py`, `monitor.py` | RAM and ROM, device callbacks, faults; a global exclusive monitor, which no chip here has |
| `elf.py`, `errors.py` | ELF files (not used by the chain test: it takes finished binaries), `EmuError` |

What a user has to know:

- `Machine(cpu="cortex-m3", irqs=, prio_bits=)` makes Cortex-M3 cores; without `cpu` they are Cortex-M0 cores.
- One step = one instruction of every core that is awake. That is no real time; `bench.py` counts a step as two CPU cycles, the
  average of the short polling and delay loops of a Cortex-M0. With `schedule="cycles"` one step is one clock and an instruction
  takes the cycles of its CPU: `bench.py` uses it for the Cortex-M3, whose firmware compares SysTick with the time of the devices.
- `run(max_steps, until)`: `until` is an address, a set of addresses or a function. An address stops core 0 before the instruction is
  executed.
- `cpu.set_line(irq, level)` is an interrupt line with a level, `cpu.watch_arrival(lo, hi, hook)` tells when a core first gets into a
  range of addresses. These two and the set of addresses differ from the original.
- Barriers do nothing, so a missing one is not found. An access to an address without memory or device, a write to ROM and, on a
  Cortex-M0, an unaligned access are faults; `on_fault` sees them first.
- Behaviour the architecture calls UNPREDICTABLE, an UNDEFINED instruction of a Cortex-M3 and a lockup raise `EmuError`: the run
  has failed. Nothing is skipped.
