# m0sim: the Cortex-M0 simulator of the chain test

Plain Python, no build step. It runs ARMv6-M machine code on one or more cores that share a memory. The package was copied into this
folder once, by hand; from then on it belongs to the chain test and follows no other copy. Only `../bench.py` and `../selftest.py`
use it.

| File | Content |
|---|---|
| `machine.py` | `Machine`: cores, memory map, `run()`, stop requests of devices |
| `cpu.py` | registers, exceptions, NVIC, SysTick, system control space, error report |
| `thumb.py` | decoder and meaning of every instruction |
| `bus.py` | RAM and ROM, device callbacks, faults |
| `elf.py`, `errors.py` | ELF files (not used by the chain test: it takes finished binaries), `EmuError` |

What a user has to know:

- One step = one instruction of every core that is awake. That is no real time; `bench.py` counts a step as two CPU cycles, the
  average of the short polling and delay loops of a Cortex-M0.
- `run(max_steps, until)`: `until` is an address, a set of addresses or a function. An address stops core 0 before the instruction is
  executed. Differs from the original: a set of addresses.
- Barriers do nothing, so a missing one is not found. An access to an address without memory or device, a write to ROM and an
  unaligned access are HardFaults; `on_fault` sees them first.
- Behaviour the architecture calls UNPREDICTABLE raises `EmuError`.
