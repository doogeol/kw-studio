# kwemu - a Cortex-M simulator for tests

kwemu runs real Cortex-M3, Cortex-M0 and Cortex-M0+ machine code, on one core or on several cores that share one memory.
It is plain Python, 3.11 or later (standard library only) and has no build step. It exists to test boot code, loadable
modules, the context switch and multi-core locks of kw-rtos without a chip.

A firmware from reset to its exit, then a single function as in a unit test (the comments show the output):

```python
import sys
sys.path.insert(0, ".../kw-rtos/scripts")
from kwemu import Machine, EmuError, devices

m = Machine(vtor=True)
m.map_rom(0x00000000, 0x4000)
m.map_ram(0x20000000, 0x20000, fill=0xA5)           # not zero: shows whether .bss is really cleared
console = devices.Console(0x40000000).attach(m)     # +0 data, +4 exit code (stops the run)
elf = m.load_elf("firmware.elf")
m.reset()                                           # every core: MSP and PC from the vector table at 0
print(m.run(1_000_000), m.exit_code, console.text)  # exit 0 hello
crc = m.cores[0].call(elf.symbol("crc32"), 0x20001000, 64)
```

One function on all cores at once, for example to test a lock. After `reset()` all cores run the same code on the *same*
stack. A firmware with several cores has to sort that out in its start code; here the test does it:

```python
m = Machine(ncores=3, schedule="lockstep")          # then again with "cycles", and "random" with several seeds
m.map_rom(0x00000000, 0x8000)
m.map_ram(0x20000000, 0x1000)
devices.Smp(0x40001000, irq=0).attach(m)            # +0 core id, +4 number of cores, +8 pend irq on a set of cores
m.map_mmio(0x40002000, 4)                           # a device that reads as 0 and ignores writes
elf = m.load_elf("locks.elf")
m.write32(elf.symbol("rounds"), 1000)
for cpu in m.cores:
    cpu.regs[0], cpu.sp, cpu.pc = cpu.index, 0x20001000 - 0x100 * cpu.index, elf.symbol("worker_burns_lynch")
print(m.run(10_000_000), m.read32(elf.symbol("counter")))       # idle 3000
```

`Machine(cpu='cortex-m3', ...)` makes Cortex-M3 cores; everything else in these examples is the same for them. Without `cpu` the
cores are ARMv6-M ones.

Cores that run identical code in lockstep stay in phase for ever. That is the worst case for symmetric locks: "set my
flag, look at the others, take it back, try again" livelocks (`tests/emu/review_sys/test_locks.py` proves it).

## Run an image

`python3 scripts/kwemu ELF --dt JSON` runs an image of one of the `emu_` boards; `kw run emu_m0 NAME` prints and
runs that command. The console of the chip is the standard input and output:

```sh
printf 'help\rquit 0\r' | python3 scripts/kwemu build/emu_m0/images/diag_shell/diag_shell.elf --dt build/emu_m0/images/diag_shell/gen/devicetree_generated.json
```

The exit status is the code that the firmware writes, 124 after `--steps N` clocks, 125 for an error of the program, for
stopped cores and for a reset beyond `--warm-resets N`. `chip.py` builds the machine from the files that the build leaves
beside the image; `__main__.py` is the command line. While the firmware waits for input its clock does not run ahead of the
real one; at the end of the input it does, so a firmware that never ends needs `--steps`. Only an image with the overlay
`soc/emu_m0/console.overlay.dts` has the console as a device, with a shell or a log on it.

## How it works

| File | Contents |
|---|---|
| `machine.py` | `Machine`: cores, memory map, loader, schedules, `run()`, events of devices |
| `cpu.py` | `Cpu`: registers, exceptions, NVIC / SysTick / SCB / MPU, `call()`, the error report |
| `thumb.py` | decoder and semantics of every ARMv6-M instruction, as closures |
| `cpu7.py` | `Cpu7`, the Cortex-M3: what ARMv7-M has beyond that (exceptions, faults, priorities, MPU, system registers) |
| `thumb2.py` | one table of all ARMv7-M encodings and their semantics; its head says which cycle counts are exact |
| `monitor.py` | the global exclusive monitor that a bus may have |
| `bus.py` | RAM and ROM (bytearray, little endian), device callbacks, faults |
| `elf.py`, `devices.py`, `errors.py` | ELF files, console and multi-core helper devices, `EmuError` |
| `chip.py`, `__main__.py` | the chip of the `emu_` boards with an image, and the command line that runs one |
| `bootstub.py` | what a kw-rtos firmware finds at its start when no ROM program has run: information block, request, registers. Without it an image for several cores runs on one |

An instruction is decoded once into a closure and cached by its address. A write to a 256-byte page that holds
decoded code drops the entries it overlaps, so code may be copied, patched and replaced at any time. Interrupts,
wake-up and the T bit are looked at between instructions, and only when something has changed. SysTick is computed
from the clock of its core when somebody looks at it or when its interrupt is due.

`Cpu.tick()` defines what a core does in one clock. `Machine._run_alone()` and `_run_lanes()` repeat it without its calls
for cores that have nothing but instructions to execute.

**Schedules** (`Machine(schedule=..., seed=...)` or `m.set_schedule()`); every run can be repeated exactly:

| Schedule | One machine step |
|---|---|
| `'lockstep'` (default) | every core that is not asleep executes one instruction, in the order 0..N-1. A memory access takes effect at once: what core 0 writes in step n, core 1 can read in step n; what core 1 writes in step n, core 0 can read in step n+1 |
| `'cycles'` | one clock. An instruction occupies its core for the cycle count of its CPU and takes effect in its first cycle; exception entry takes 16 (Cortex-M0) or 15 (M0+) cycles before the first handler instruction, tail-chained or not; Cortex-M3: entry 12, tail-chained 6, return 12 |
| `'random'` | one instruction of one core, picked by a seeded generator; the others stand still |

**Speed** in million instructions per second, all cores together, on an Apple M5 Max (`review_sys/perf_sys.py` measures it):

| | straight-line code | CRC-32 | byte copy | LDM/STM copy | device polling |
|---|---|---|---|---|---|
| 1 core | 7.0 | 8.1 | 7.1 | 4.7 | 3.7 |
| 4 cores, lockstep | 5.2 | 5.9 | 5.4 | 3.9 | 3.1 |
| 4 cores, three of them halted | 1.9 | 1.9 | 1.9 | 1.6 | 1.5 |
| 1 core, `'cycles'` | 4.0 | 4.1 | 3.3 | 2.0 | 2.0 |
| 4 cores, `'random'` | 2.4 | 2.5 | 2.5 | 2.1 | 1.9 |
| 1 core, trace hook | 2.7 | 2.8 | 2.8 | 2.2 | 2.0 |

A Cortex-M3 is as fast as a Cortex-M0: the same programs differ by less than a tenth.

## What is modelled: Cortex-M0 and M0+

- All 16-bit and 32-bit instructions of ARMv6-M with exact N, Z, C, V; banked MSP / PSP, PRIMASK, CONTROL.
- Reset, NMI, HardFault, SVCall, PendSV, SysTick, 32 external interrupts; priorities, preemption, tail-chaining, stacking
  with 8-byte alignment, EXC_RETURN through BX and POP, SLEEPONEXIT, WFI, WFE, SEV, SEVONPEND.
- For every core its own system control space: SysTick, NVIC, CPUID, ICSR, VTOR, AIRCR, SCR, CCR, SHPR2-3, SHCSR.
- HardFault for unaligned access, unmapped memory, writes to ROM, undefined instructions, a clear T bit, code in an
  execute-never region (0x40000000-0x5FFFFFFF, and from 0xA0000000 up), BKPT, and an SVC that cannot be taken (the
  stacked PC is then the instruction after the SVC, as for any SVC).
- Faults of the exception mechanism itself. A frame that cannot be pushed (stack overflow) or an unreadable vector leads
  to the HardFault handler. A fault inside HardFault or NMI, an unreadable vector of one of these two, and a frame that
  cannot be popped from the main stack are a lockup: `EmuError`.
- Options, each of which makes the cores Cortex-M0+: `vtor` (bits 31:8), `unprivileged` (CONTROL.nPRIV), `mpu`
  (PMSAv6, 8 regions, subregions, AP, XN, PRIVDEFENA, HFNMIENA).

## What is modelled: Cortex-M3

- All 16-bit and 32-bit instructions of ARMv7-M without the DSP and floating-point extensions, IT blocks included, with exact
  N, Z, C, V, Q.
- MSP / PSP, PRIMASK, FAULTMASK, BASEPRI, BASEPRI_MAX, CONTROL; the vector table anywhere (VTOR bits 31:7; an address that is no multiple
  of the size of the table, rounded up to a power of two, is an error).
- NMI, HardFault, MemManage, BusFault, UsageFault, SVCall, DebugMonitor (for BKPT), PendSV, SysTick and up to 240 interrupts; 3 to 8
  priority bits, priority groups, tail-chaining, late arrival, STKALIGN, NONBASETHRDENA, the ITSTATE in the stacked xPSR.
- Faults with CFSR, HFSR, DFSR and the fault address (MMFAR and BFAR are one register, as in the chip), escalation to HardFault,
  derived faults of stacking, unstacking and the vector fetch, BFHFNMIGN; a fault at priority -1 or -2 is a lockup: `EmuError`.
- Unaligned halfwords and words, with CCR.UNALIGN_TRP; division by zero, with CCR.DIV_0_TRP.
- NVIC with ISER, ICER, ISPR, ICPR, IABR, IPR and STIR, ICTR, SHPR1-3, SHCSR, SysTick; DWT_CTRL and DWT_CYCCNT behind DEMCR.TRCENA.
- The PMSAv7 MPU: 8 regions from 32 bytes on, subregions from 256 bytes on, XN, AP, PRIVDEFENA, HFNMIENA; LDRT and STRT.
- LDREX / STREX / CLREX with the monitor of each core, which holds no address: any STREX fits any LDREX before it. Exceptions
  clear it. **Without `global_monitor` nothing connects the cores: two of them can both succeed with STREX**, as on a chip without a
  global exclusive monitor. With it every write of another core, or of the host (`write_bytes()`: DMA), within the same 8
  bytes makes STREX fail.

## What is not modelled

- Cortex-M3 only: imprecise bus faults (all are precise, as with ACTLR.DISDEFWBUF set), bit-banding, interrupted LDM / STM and divide
  instructions (the option `ici` leaves the ICI bits of a faulting LDM or STM in the frame, but nothing continues one), the memory
  attributes of MPU regions, FPB, ITM, TPIU and the comparators of the DWT. CYCCNT goes on while the core sleeps.

- **Real time.** By default an instruction takes one clock and an exception entry or return takes none. The `'cycles'`
  schedule uses the documented counts for zero wait states and a single-cycle multiplier; for the Cortex-M3 some are bounds, see the
  head of `thumb2.py`. The manuals of the ARMv6-M cores have no numbers for exception return and tail-chaining: a return costs what its BX or POP costs, a tail-chained entry as much as any other.
  There is no bus contention, no wait state, no single-cycle I/O port.
- **Pipeline and memory ordering.** DMB, DSB and ISB do nothing: a missing barrier is not detected. An interrupt that an
  instruction pends or unmasks is taken right after that instruction. Late arrival is not visible: exception entry is
  one indivisible action.
- LDM / STM are not interrupted (a real core abandons and restarts them, which repeats accesses to a device).
- With SLEEPONEXIT the frame is popped before the core goes to sleep and pushed again for the next exception. A real core
  may leave it on the stack (IMPLEMENTATION DEFINED).
- Debug: no debugger, breakpoint unit, DWT or trace. No bit-banding, no big-endian data.
- Level-sensitive interrupt lines: a device pends an interrupt, it cannot hold a line active.
- On handler entry r0-r3, r12 and the flags keep the values of the interrupted code; the architecture calls them
  UNKNOWN. Changing the priority of an enabled interrupt (UNPREDICTABLE in ARMv6-M) is not reported.
- MPU cache and share attributes and SLEEPDEEP have no effect. A mapped region cannot be unmapped or remapped.

**Choices.** UNDEFINED encodings take a HardFault; on a Cortex-M3 they raise `EmuError` unless the machine is made with
`undefined='fault'`, which gives the UsageFault of the architecture (UDF and coprocessor instructions always take theirs). UNPREDICTABLE encodings (including wrong should-be bits and BX PC), byte
or halfword access to the system control space, a multi-word access across a 0.5 GB boundary, reserved MPU settings and
impossible exception returns raise `EmuError`, because code that depends on them must not pass a test by accident.
Exceptions to this rule: bits 1:0 of a value written to SP and bit 0 of a stacked PC are dropped (as the hardware does; a
badly computed stack pointer is not reported), STM stores the old base also when it is not the lowest register,
unallocated hints are NOPs, and an event that ends WFE is consumed. These register writes are UNPREDICTABLE in DDI 0419E
(B3.2.4, B3.2.6), but accepted without an error, too:

- ICSR with PENDSVSET and PENDSVCLR, or PENDSTSET and PENDSTCLR, set together: the exception is not pending afterwards.
- AIRCR.VECTCLRACTIVE set to 1: the bit has no effect, the active exceptions stay active.
- AIRCR without the key 0x05FA in bits 31:16: the whole write is ignored, also a SYSRESETREQ.

## API

| `Machine` | |
|---|---|
| `Machine(ncores=1, vtor=False, mpu=False, unprivileged=False, schedule='lockstep', seed=1, cpu=None, ...)` | `cpu`: `'cortex-m0'`, `'cortex-m0plus'` or `'cortex-m3'`; None: one of the first two, by the options |
| `Machine(cpu='cortex-m3', mpu=False, irqs=240, prio_bits=8, global_monitor=False, undefined='error', cycle_counter=True, ici=False)` | the options of a Cortex-M3; VTOR and unprivileged execution are always there |
| `map_ram(base, size, fill=0)`, `map_rom(base, size_or_bytes, fill=0xFF)` | the CPU cannot write ROM, the host can |
| `map_mmio(base, size, read, write)` | `read(addr, size, core) -> value`, `write(addr, size, value, core)`; `addr` is absolute. A callback may raise `kwemu.errors.Fault("...")` to signal a bus error |
| `load_elf(path) -> Elf` | copies section contents to their load addresses; does not clear .bss |
| `reset(vector_table=0)` | every core; memory, devices and their events stay as they are |
| `run(max_steps, until=None)` | `until`: an address that core 0 is about to execute, or `callable(machine)`, evaluated after every step. Returns `'until'`, `'max_steps'`, `'idle'` (nothing can wake any core; not with a callable), `'exit'`, `'sysresetreq'` or the reason given to `stop()`. Calling it again goes on, also past an `until` address |
| `step()` | one step; `stop()` has no effect on it |
| `read8/16/32`, `write8/16/32`, `read_bytes`, `write_bytes` | host access to RAM and ROM, not to devices |
| `symbolize(addr)` | `'name+0x12'` |

| Hooks of the `Machine`, None by default | |
|---|---|
| `trace = f(core, pc, text)` | called before every instruction |
| `on_fault = f(cpu, reason)` | called before a HardFault is taken. `m.on_fault = lambda cpu, reason: m.stop(reason)` ends a run or a `call()` at the first fault instead of in an endless fault handler |
| `on_bkpt = f(cpu, imm)` | returns True if BKPT is handled and the core shall go on |
| `on_sysreset = f(machine)` | for AIRCR.SYSRESETREQ, usually `lambda m: m.reset()` |

| For devices | |
|---|---|
| `steps` | number of steps so far, exact also inside callbacks and `call()`: the clock for a timer |
| `at(step, action)` | calls `action()` at the start of that step, also while all cores sleep: a timer that expires, the end of a DMA transfer, a watchdog. A periodic timer calls `at()` again in its action. There is no way to cancel an event: the action has to check whether its device still wants it |
| `stop(reason)`, `exit(code)`, `exit_code` | end the run after this step. `exit_code` is None until `exit()` sets it; `run()` and `reset()` clear it. If several cores exit in the same step, the first failure counts |

| `machine.cores[i]` | |
|---|---|
| `regs` (r0..r15), `sp`, `lr`, `pc`, `xpsr`, `primask`, `control`, `msp`, `psp` | readable and writable; negative numbers are stored as 32-bit patterns, larger ones refused. `pc` is the address of the next instruction |
| `basepri`, `faultmask`, `cyccnt`, `cfsr`, `hfsr` | Cortex-M3 only; `xpsr` has the Q flag and the ITSTATE, too |
| `sleeping`, `halted`, `steps`, `cycles` | `sleeping` is False, `'wfi'` or `'wfe'`; set `halted` to hold a core, e.g. until core 0 releases it (`reset()` releases it, too) |
| `reset(vector_table=0)` | this core only, e.g. for a device with which core 0 starts the others |
| `set_pending(irq)`, `clear_pending(irq)` | 0..31 (Cortex-M3: below `irqs`), or -14 NMI, -2 PendSV, -1 SysTick |
| `call(func, *args, sp=None, max_steps=...)` | AAPCS call on this core alone; returns r0 as an unsigned number, r1 is in `regs[1]`. An argument is one 32-bit word; a 64-bit one takes two, the low word first |
| `report(text)`, `fault_reason` | the state as readable text; the cause of the last fault |

- `call()` puts back SP, LR and PC. Like any call it destroys r0-r3, r12 and the flags. In the middle of running code save
  them first: `saved = cpu.regs[:], cpu.xpsr`, and afterwards `cpu.regs, cpu.xpsr = saved`.
- A `call()` that does not return raises `EmuError`. The core is then as before the call, ready for the next one; what the
  function has done to memory, devices and system registers stays.
- A device callback or hook is called in the middle of an instruction. It cannot reset the core that executes this
  instruction, or set its PC (`EmuError`). A reset controller calls `m.stop('sysresetreq')`, which the `on_sysreset` hook
  handles, or `m.at(m.steps + 1, m.reset)`.

`Elf`: `symbol(name)` (None if unknown, an error if several static symbols have the name), `symbols`, `sizes`, `entry`.
Function symbols have bit 0 set, as in the file; `call()`, `until` and `pc` accept both forms. `EmuError` prints a report:
core, reason, registers, the last faults, the other cores, the last 16 instructions, with ELF symbols.

## Tests

    python3 kw-rtos/tests/emu/run_all.py [--out DIR] [--quick] [--fuzz N] [--seed S] [-k NAME] [-j N]

needs `arm-none-eabi-gcc` and a host `cc` and writes to `kw-rtos/build/emu`. It prints one line per group and exits
non-zero on any failure. A module that cannot run on this computer is no failure, but the last line names it as SKIPPED:
`review_insn/test_hostflags.py` needs a 64-bit Arm host. The modules run in parallel (`-j` processes, by default at most
4). With `-j 18` on 18 CPUs the full run takes about 70 seconds and `--quick`, with smaller workloads, about 20;
`--quick -j 1` takes a good minute. Two runs at the same time need different `--out` directories.

| Module | Checks |
|---|---|
| `test_insn.py` | directed cases for every instruction class, each with the reason for the expected result |
| `test_reference.py` | every 16-bit encoding against objdump, the ALU against the definitions of the manual, cycle counts against the Arm manuals |
| `test_exc.py`, `test_m0plus.py` | exceptions, priorities, sleep, faults, SysTick, NVIC; VTOR, unprivileged code, MPU |
| `test_smp.py`, `test_cache.py`, `test_api.py` | schedules and races, replaced code, loader and API |
| `test_v7m_core.py` | the Cortex-M3: encodings against objdump, data processing against the manual, faults, priorities, MPU, exclusive accesses, cycles, C programs against the host |
| `test_cdiff.py`, `test_fuzz.py` | the C programs in `ctests/` and random C functions, against the same source on the host |
| `review_insn/` | every encoding in random states and random programs against an interpreter transcribed from the manual; results and flags against the host's Arm CPU; cycle counts; newlib |
| `review_exc/` | exceptions case by case with the manual; random programs against models of the exceptions, SysTick and the MPU; a preemptive kernel |
| `review_sys/` | schedules against a second interpreter, locks, self-modifying code, memory map, the examples above, speed |

The `review_*` tests were written by reviewers, not by the author of the simulator. Their references are the ARMv6-M
Architecture Reference Manual (DDI 0419E), the Cortex-M0 and M0+ Technical Reference Manuals (DDI 0432C, DDI 0484C) and
Generic User Guides (DUI 0497A, DUI 0662B). Nothing has been compared with a real Cortex-M0. Those of the
Cortex-M3 are the ARMv7-M Architecture Reference Manual (DDI 0403E) and the Cortex-M3 Technical Reference Manual (DDI 0337H);
nothing has been compared with a real Cortex-M3 either.
