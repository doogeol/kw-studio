# Decision record `arch-locks`: architecture layer and atomic / lock backends

Read `shared.md` first (sections 9-12, 16, 17 bind this area). S, F, R =
`proposals/arch-locks-{small,faithful,robust}.md`; "cmp" = `briefs/compare-arch-locks.md`;
Z1..Z14 = its repair list. **Base: S** (smallest in all 12 measured configurations, the whole kernel
ran as Cortex-M0 machine code on 1, 2 and 4 cores, host suite clean on 8 configurations). Nothing of
S is copied before the repairs of section 2 are applied. Parts taken from R and F are named per
decision; where a part of another proposal is put on S's code the interface between them is
written out here, because no such mixture was built except "ticket lock over turn guard" (cmp 3.5).

Section index of S used below: contract S:502-561; `arch/arm` header S:563-715; frames S:735-751;
atomic header S:752-906; SoC hooks S:907-967; simulation control S:1017-1050; emulated atomics
S:1128-1227; plain-store rules S:1228-1281; software lock S:1282-1463; locks above the guard and
cross-call S:1464-1647; synclock S:1648-1682; reset S:1688-1747; start S:1748-1820; switch handler
S:1821-1886; faults S:1887-1955; MPU guard S:1956-1979; caches S:1980-2015; idle / tick / time /
interrupt controller S:2016-2095; vectors S:2096-2139; RISC-V S:2140-2418; simulation S:2419-2511;
defects S:2512-2716; site table S:2717-2781; kernel changes S:2782-2849; options S:2850-2897; tests
S:2919-3046; sizes S:3047-3139; work packages S:3156-3179.

## 1. Decisions, in the order of the comparison matrix

### 3.1 Names, headers, files
Choice: mechanical rename, today's verbs. `kw_port_X` -> `kw_arch_X` for X = `alarm_set busy_wait
clock_skip clock_ticks core_id cpu_relax cycles_local cycles_to_us idle in_isr ipi irq_restore
irq_save pend_switch stack_init start time_us`. Files: S:417-493 with these changes: the public
atomic header keeps its name `include/kw/kw_atomic.h` (S's `kw/atomic.h` is not created); the
contract is `include/kw/kw_arch.h`, which includes `kw_arch_cpu.h` found through
`-I arch/<arch>/include` (S's `arch/<a>/kw_arch.h` and `arch/common/kw_arch_api.h` are these two
files); `kw_board.h` content moves to `soc/<soc>/kw_soc.h`; S's `include/kw/irq.h` is not created
(3.13). Reason: FRAME calls the rename mechanical, and only then "machine code unchanged" is the
acceptance test of step F1; `kw_arch_irq_lock()` beside the public `kw_irq_lock()` (F) is easy to
misread. F's Zephyr verbs and `kw/sys/*.h` are not used.
Traps fixed by this choice: S's "plain release store" is named `kw_atomic_release()` (kernel
internal), never `kw_atomic_clear`; cache "flush" is not a name: the calls are
`kw_arch_dcache_clean()` and `kw_arch_dcache_invalidate()`; backend numbers are S's (NATIVE 1, UP 2,
SWLOCK 3, SYNCLOCK 4).

### 3.2 Operations and ordering
Choice: S's three out-of-line primitives and S's relaxed kernel sites (plain access + explicit
`kw_smp_mb()`), each site argued in S:2717-2781; public operations keep today's meaning.
Reason: -664 B (M0) and -1,018 B (M3, 4 cores, NATIVE) against R's "same ordering everywhere";
S's kernel passed every suite on the weakly ordered host and ran on Cortex-M0. Price: step F4
cannot be accepted by "identical machine code"; its acceptance is the test set of 3.19.
Source: header S:752-906, emulation S:1128-1227, rules S:1228-1281. Changes:
1. (Z1) Public `get` / `set` are sequentially consistent and compiler barriers in EVERY build:
   ```c
   #define kw_barrier() __asm__ volatile("" ::: "memory")
   /* kw_smp_mb(): kw_arch_mb() when KW_CFG_NUM_CORES > 1, else kw_barrier() */
   static inline uint32_t kw_atomic_get(const kw_atomic_t *a)
   { uint32_t v; kw_barrier(); v = kw_arch_load(a); kw_smp_mb(); return v; }
   static inline void kw_atomic_set(kw_atomic_t *a, uint32_t v)
   { kw_smp_mb(); kw_arch_store(a, v); kw_smp_mb(); }
   ```
   The bare load that S's kernel sites use is `kw_atomic_get_relaxed()` in `kernel/kw_internal.h`.
   The header comment states: "Every public kw_atomic_* operation is sequentially consistent with
   every other one and is a compiler barrier, also in one-core builds. A word must be initialised
   before it is shared. A spinlock word is released only by its owner." **(Changed by the design review: section 8, item 1.)**
2. `kw_atomic_rmw()` keeps S's name and form; `kw_atomic_tas()` stays kernel-internal; NEW
   `uint32_t kw_atomic_load(const kw_atomic_t *a)` (body = public `get`) exists for modules.
3. Module builds are recognised by `KW_MODULE_BUILD` (not `KW_MODULE`, S:897; Z13). In that branch
   the header declares only the three functions of `shared.md` 12 and maps: `get` -> `kw_atomic_load(a)`;
   `set` -> `(void)kw_atomic_rmw(a, 0u, v, 0u)`; `add` -> `kw_atomic_rmw(a, ~0u, 0u, v)`; `sub` ->
   `kw_atomic_rmw(a, ~0u, 0u, 0u - v)`; `or` -> `kw_atomic_rmw(a, ~v, v, 0u)`; `and` ->
   `kw_atomic_rmw(a, v, 0u, 0u)`; `xor` -> `kw_atomic_rmw(a, ~0u, v, 0u)`; `cas` ->
   `kw_atomic_cas_val(a, old_v, new_v) == old_v`; the bit operations through `or` / `and`. All
   return the previous value as today.
4. A firmware with `KW_CFG_MODULES` defines the three functions for every backend (NATIVE and UP
   bodies are the inline operations; cost 36 B on M3).
5. Two compile tests (the Z1 patterns: flag-wait loop, store before `set`) are part of `check`.

### 3.3 Words where the primitive differs
Choice: S. `kw_work_t.pending`: test-and-set + plain clear; 8-bit `kw_event_t.ref`: under the pool
lock (+40..96 B, any byte order); IPI reason word removed (3.11); `nwait` plain. From R: the
debug check "kernel lock held" in the `nwait` helpers when `KW_CFG_LOCK_DEBUG=1` (R:429-437).

### 3.4 Guard: flag layout, barriers, options
Choice: S's guard (S:1282-1463) with **one 32-bit word per core as the default**
(`KW_CFG_SWLOCK_WORD_FLAGS` default 1, the FRAME layout): byte lanes need independent byte stores
on the shared RAM, which is unknown for this SoC. Byte lanes (`=0`) stay selectable for up to 4
cores after the owner confirms. Barriers stay as in S (3 per lock + unlock);
`KW_CFG_SMP_BARRIER=0` stays an option with S's `#error` guard and default 1. Staggered back-off is
not offered (deviation from the FRAME option list: no back-off variant is free of deadlock under
every schedule in the model checker, and a lockstep livelock exists at 4 cores). Flags, turn word
and ticket words carry `KW_ARCH_SHARED_DATA` (section `.kw_shared`). Cost on M0: +4 B code,
4 B RAM per core. Synclock below the guard: 3.4a.

3.4a Synclock (S:1648-1682, model `KW_CFG_SIM_SYNCLOCK_STYLE`): ONE cell; the SoC hooks take R's
form, the only one that serves both possible behaviours of the unknown IP (R:180-191, 1015-1038):
`int kw_soc_synclock_try(uint32_t cell, uint32_t core)` (non-zero = acquired) and
`void kw_soc_synclock_release(uint32_t cell, uint32_t core)`; S's `kw_synclock_hw_try(void)` is
replaced. Real register access is a marked stub that builds only with `KW_CFG_SYNCLOCK_STUB=1`.

### 3.5 Fairness
Choice: **every multi-core SWLOCK build uses the ticket kernel lock over the turn-word guard**:
`KW_CFG_SWLOCK_VARIANT` default `KW_SWLOCK_TURN`, `KW_CFG_KLOCK_FAIR` default 1 whenever
`KW_CFG_NUM_CORES > 1` and the backend is SWLOCK or SYNCLOCK (S's condition ">= 3" is dropped).
`KW_SWLOCK_ASYM` and `KW_SWLOCK_LITERAL` (the owner's literal protocol; needs byte lanes; prints
S's `#warning`: it livelocks when cores run in step) stay selectable.
Reason: a core that never gets the kernel lock is dead (masked for ever). This is the only
combination that starved no core in any of the three compilations (738 runs) and the only one with
an argument instead of an observation: the turn guard has a proven bypass bound (1 / 5 / 11 for
2 / 3 / 4 cores, model checker), and tickets drawn under a bounded guard make the kernel lock
first-come-first-served. Cost on M0 against word + ASYM: +148 B code, +14 / +16 B bss **(changed by the design review: section 8, item 2)** (2 / 4
cores), 6 to 10 % more steps in the test workload; it ran as a whole kernel in S's prototype (host
4 and 16 cores, Cortex-M0 2 and 4 cores).
Source: ticket lock S:1464-1560, turn variant inside S:1282-1463. Object spinlocks stay plain
unfair words (a ticket there costs 4 B per object and changes `kw_spinlock_t`); documented:
"a spinlock section is a few instructions; under saturation by other cores an acquirer may wait
without bound". With NATIVE the kernel lock is S's word lock. With SYNCLOCK the guard's fairness is
a property of the unknown IP.

### 3.6 Choosing the backend
Choice: no silent default on several cores: `#error` (block in tree-build 3.5); SoC files choose.
`KW_ATOMIC_NATIVE` with `KW_CFG_NUM_CORES > 1` on Arm is an `#error` unless `kw_soc.h` defines
`KW_SOC_HAS_GLOBAL_MONITOR` (without a global exclusive monitor LDREX / STREX succeed on both
cores and nothing faults). R's self-test (R:3078-3104, about 100 B) is taken:
`KW_CFG_ATOMIC_SELFTEST`, default 1 for NATIVE on several cores, run from
`kw_arch_start_secondaries()` with each released core; a failure calls `kw_fatal_hook`. **(Changed by the design review: section 8, item 3.)** All
placeholder SoCs choose `KW_ATOMIC_SWLOCK`; `sim` chooses NATIVE.

### 3.7 One-core builds
Choice: S: UP backend, spinlocks and barriers vanish, core index constant 0, struct layouts
unchanged, five scheduler `#if` regions (S:2837-2846). Reason: 248 B below R on M0; the one-core
suite runs through the forked code. Sizes to quote: cmp 3.7, column S, plus the fairness cost.

### 3.8 Core index
Choice: `kw_arch_core_id()` expands to the SoC macro `kw_soc_core_id()`. SoCs with a known register
read it inline (`emu_m0`: the simulator's register). **Placeholder SoCs use no invented register at
run time**: `#define KW_SOC_CORE_ID_FROM_MSP 1` selects R's body (R:254-266),
`(msp - 1 - (uintptr_t)kw_arch_hstack) >> log2(KW_CFG_HANDLER_STACK_SIZE)`; then the handler stack
size must be a power of two (`#error`). Cost +62 / +70 B on M0. The reset-time read (before a
stack exists) is the assembler macro `kw_soc_core_id_asm rd, rtmp` in `kw_soc_asm.inc`: on
placeholder SoCs it is a marked TEMPORARY register read (`shared.md` 20 question 2).

### 3.9 Stacks and the ARMv6-M guard
Choice: handler stack 512 B per core in the small profile (header default 1024), a C array
`uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE]` in `.kw_hstack`; idle stack
128 B (ARM), 256 B (RISC-V), in `.kw_noinit`; MSP is reset when a core becomes idle (S:1748-1820).
Rules (`#error`): idle >= 96 (ARM) / 192 (RISC-V); idle >= 192 with `KW_CFG_MPU_STACK_GUARD` (Z6:
128 faults, 192 runs); idle >= 256 with `KW_CFG_FPU`. Guard on PMSAv6: S's sub-region form
(S:1956-1979; at most 35 B lost), not F's 256-byte alignment (Z7).
Handler-stack budget (gap 4): measured kernel use 168 B with SysTick + IPI + PendSV; ARMv6-M has 4
priority levels, so device handlers get 512 - 168 - 3 * 32 = 248 B for their own frames across all
nesting levels. Check without target code: every `kwemu` test fills `.kw_hstack` and the idle
stacks with a pattern before the run and fails when more than 75 % of any stack was used.

### 3.10 Starting the other cores
Choice: R's STOP / SEEN / GO handshake with time-out (R:1852-1921, five start scenarios executed)
+ parking in the reset code of EVERY image (F:2145-2165, `KW_CFG_SMP_BOOT_PEN` idea, made
unconditional), gates in the boot share block (`shared.md` 9, 10). S's `RELEASE` / `PARK` word and
`KW_CFG_SMP_BOOT` are dropped (no entry address, Z9); F's ack without limit is dropped (Z10).
Changes to R:1852-1921:
- `kw_boot_gate[c]` -> `KW_BOOT_SHARE->gate[c - 1]`; no section `.kw_boot_gate`.
- `kw_arch_start_cores()` is named `kw_arch_start_secondaries()` and returns the mask of started
  cores; it loops over `c < KW_CFG_NUM_CORES` and calls `kw_soc_core_release(c)` (weak, empty)
  where R calls `kw_board_core_release(c)`.
- `kw_arch_secondary_wait()` is not C: no stack exists in a one-core image. It is the assembly
  routine `kw_arch_park`, entered from `kw_reset` with the core number in a register, interrupts
  masked, using registers only; same phases and constants:
  ```
  kw_arch_park:                       @ r0 = core (1..); no stack
      cmp   r0, #KW_DT_NUM_CPUS       @ a core the devicetree does not know: stay for ever
      bhs   .
      r1 = KW_BOOT_SHARE_BASE + 48 + 12 * (r0 - 1)        @ &gate[core - 1]
  1:  if ([r1 + 0] != KW_BOOT_STOP) goto 1                 @ phase 1: see core 0 act in THIS boot
  2:  [r1 + 4] = KW_BOOT_SEEN                              @ phase 2: answer until released
      if ([r1 + 0] != KW_BOOT_GO) goto 2
      r2 = [r1 + 8]; bx r2                                 @ entry(core), r0 still = core
  ```
  about 56 B with literals. Invariants G1-G3 of R hold unchanged. `entry` =
  `kw_arch_secondary_entry(core)`: stack pointer = `kw_arch_hstack[core] + size`, install this core's
  vectors (VTOR mode: write this core's VTOR), `kw_kernel_start()`.
- `kw_reset` (S:1688-1747) changes: in BL0 on a relay CPU its first three instructions (every
  core) store 0 to `KW_BOOT_SHARE->vectors`; then read the core id with `kw_soc_core_id_asm`;
  core != 0 -> `kw_arch_park`; core 0 sets the stack from `kw_arch_hstack` and clears `.kw_shared`
  as well as `.bss`. **(Changed by the design review: section 8, item 4.)**
- A core absent or silent for `KW_CFG_SMP_START_POLLS` polls (default 1000000) is left out; the
  kernel runs on the others; `kw_cores_online()` tells.
Rules: BL0 and BL1 never write a gate. An image that later memory use may overwrite (BL1) must not
be the image in which secondary cores are parked: on the chip they are parked in ROM; a test that
starts BL1 or firmware directly starts all cores in that image and must not reuse its memory.
Required test (new mixture): R's five scenarios on `kwemu` with the cores parked by a BL0 image
and released by a firmware image.

### 3.11 Inter-processor interrupt
Choice: S (S:1560-1647): no reason word, every IPI pends a switch, a cross-call uses one flag word
per core with one writer; no atomic operation in `kw_smp.c`; 332 B on M0 at 4 cores. Addition for
3.13: the arch part of the IPI handler first serves the pending line-disable requests.

### 3.12 Vectors on a CPU without VTOR
Choice: S's single table (S:2096-2139): ROM forwarder 32 B, 4 B of RAM, word 0 = "BL0 handles
exceptions itself with one common fatal function". Changes: the word is
`KW_BOOT_SHARE->vectors` (S's `KW_SOC_VT_BASE_ADDR` is removed); `KW_CFG_ARM_VTOR` becomes
`KW_CFG_VECTOR_MODE` = `KW_VECTOR_VTOR` 1 / `KW_VECTOR_RELAY` 2 / `KW_VECTOR_REMAP` 3 with default
by `__ARM_ARCH_6M__`; REMAP calls `kw_soc_vector_remap(const void *table)` (marked stub; the FRAME
asks for the option). The ROM table has `16 + KW_DT_IRQ_LINES` entries. BL0 has no second table. **(Changed by the design review: section 8, item 5.)**
Reason: smallest; the only window (an exception in the first three instructions after reset) needs
an NMI in that window; R's magic word would cost 4 B of frozen RAM and ROM code for it.

### 3.13 Interrupt lines for drivers
Choice: `shared.md` 11 (common entry -> `kw_irq_dispatch(line)`; the driver core owns the lines).
S:968-1016 (`kw_irq_vectors[]`, stubs, `KW_CFG_IRQ_DYNAMIC`, `KW_CFG_IRQ_DEFAULT_PRIO`,
`kw_arch_irq_set_prio`, `kw_arch_irq_unused`, `KW_ARCH_IRQ_VECTORS_ATTR`) is NOT taken. In its
place, in `arch/arm/kw_arm_vectors.S` and `arch/arm/kw_arm_irq.c`:
- Table: 16 system entries, then for i in 0 .. `KW_ARCH_NUM_IRQS` - 1: `kw_arm_ipi_isr` if
  several cores and i == `KW_DT_IPI_IRQ`, else `kw_arm_irq_entry`.
- `kw_arm_irq_entry: mrs r0, ipsr; subs r0, #16; ldr r1, =kw_irq_dispatch; bx r1` (tail call,
  ARMv6-M code, about 12 B).
- `int kw_arch_irq_enable(uint32_t line, uint32_t prio)`: `KW_EINVAL` if `line >=
  KW_ARCH_NUM_IRQS`, if it is the IPI line, or if `prio` does not fit the controller's priority
  bits (ARMv6-M: 0..3; ARMv7-M: `KW_SOC_NVIC_PRIO_BITS`); writes priority then enable on core
  `KW_CFG_IRQ_CORE` (cross-call when called elsewhere). Thread or boot context.
- `void kw_arch_irq_disable(uint32_t line)`: on the interrupt core: clear-enable + ISB, in effect
  on return. On another core: set bit `line` in `kw_arch_irq_off_req[line / 32]`
  (`kw_atomic_or`) and `kw_arch_ipi(KW_CFG_IRQ_CORE)`; the IPI handler there exchanges each word
  with 0 and masks those lines before it calls `kw_ipi_isr()`.
- `void kw_arch_irq_sync(uint32_t line)`: one core, or caller on the interrupt core in thread
  context: nothing. Else `kw_smp_call(1u << KW_CFG_IRQ_CORE, nop, NULL)`. **(Changed by the design review: section 8, item 6.)**
- Rule (F:1219-1233 is the complete rule set, take its text): the IPI is the least urgent external
  line and the switch handler the least urgent exception; therefore when the cross-call has run on
  the interrupt core, no device handler that started earlier is still running (Z11).
- A line without a device is handled by the driver core (masked and counted), never fatal.
RISC-V: PLIC claim -> `kw_irq_dispatch(line)` -> complete. Simulation: 3.17.

### 3.14 Exception code, fault record, killing a thread
Choice: `.S` files as S (GCC 13.3 rejects S's inline form on M0; the build lists the configuration
header as a dependency of every `.S`, tree-build 3.7). Fault record: one struct per architecture
(R:1040-1084) instead of S's reuse of the ARM names (S:1051-1073 is not taken). Kill path: R's
parking frame (R:302-313, +40 B): the dead thread returns into an endless loop on a fresh frame;
S's reliance on exception chaining is not guaranteed by the architecture. It fits S's switch code
(same 16-word frame).

### 3.15 RISC-V
Choice: S's port (S:2140-2418; same contract as S's ARM port; its trap text passed 2,000
interpreted traps; nesting counter 1 during `kw_sched_swap`; alarm per hart). Change: `mtvec`
points to a 32-entry table of 4-byte `j kw_rv_trap` instructions (`.option norvc`, `.balign 64`),
written with MODE = direct, so the port also works on a core that hard-wires vectored mode
(table idea of R:2331-2541; +124 B). **(Changed by the design review: section 8, item 7.)** RV32E is not written. Status in every document: "written, not
assembled, not run"; build state FRONT END ONLY when the host clang can parse it (tree-build 3.24).

### 3.16 Tick, clock, tickless
Choice: the kernel-side names stay today's three (`kw_arch_clock_ticks`, `kw_arch_alarm_set`,
`kw_arch_clock_skip`); the periodic tick by SysTick stays in the architecture
(`KW_CFG_ARM_SYSTICK`, S:2016-2095) and runs on every core; S's rule "`KW_CFG_TICK_HZ` divides
1000000, no 64-bit division in the port" is kept; `KW_CFG_CLOCK_HZ` is deleted as in S.
Tickless on several Cortex-M cores needs a shared free-running counter that no known hardware
provides: `#error` unless `kw_soc.h` defines `KW_SOC_HAS_SHARED_COUNTER` and supplies
`kw_soc_clock_ticks()` / `kw_soc_alarm_set()` (S's hook names). The timer area owns any driver for
it. F's `kw_sys_clock_*` driver layer is not taken.
Busy wait: `shared.md` 17 ("at least"; S's "approximate" text at S:525 is replaced).

### 3.17 Simulation
Choice: S (S:2419-2511, control API S:1017-1050): one token per simulated core, handlers wait
until that core is unmasked, core identity does not follow `t->cpu` inside `kw_sched_swap`.
Repair Z8: `kw_sim_irq_raise(line)` only latches (F:3553-3566); delivery when the interrupt core
unmasks, at its tick, or in its idle poll, through `kw_irq_dispatch(line)`. Neither F's nor R's
latch code was ever run: tests "raise inside `kw_spin_lock()` on the interrupt core" and "raise
from another core" are required. R's negative controls are added (R:3166-3167).

### 3.18 The six kernel defects
| Defect | Choice | Source and change |
|---|---|---|
| (a) abort lost | clean-up in `thread_reap()` | S:2526-2550 |
| (b) time backwards | the larger target wins | S:2551-2553 |
| (c) blocking with interrupts masked | `KW_EISR` at once; the same for blocking with a spinlock held | S:2554-2571, call-site list R:2801-2807 (complete), and Z4: `kw_cond_wait()` must not write `m->nest` when the re-lock failed (R:2807) |
| (d) poll sleeps through a message | re-check under the object lock | S (same fix in all) |
| (e), (f) semaphore / event flags | S's semaphore on its own spinlock, `kw_sem_t` 28 -> 32 B, less code (S:2595-2709) + F's two-line swap in `kw_slow_leave()` (`nwait` drops before the object lock is released, F:3423-3428), which covers queues, stacks and event flags | R's "rule only" answer is refused (1,015 and 106 hits in 300,000) |
Reason for (c): existing code that blocks inside `kw_irq_lock()` must fail visibly; F's "unmask
during the wait" let another thread into a spinlock section and locked up the 4-core build (Z3).
Consequence of (e): completion semaphores on the stack and in module memory are legal.
`kw_workq_flush()` waits on an on-stack semaphore and returns `KW_EISR` when called masked.
Order: fixes first on native atomics (S's order), then the layer. Cost about +125 B net.

### 3.19 Verification
Choice: S's plan (S:2919-3046: model checker, 17 host suites, Cortex-M0 runs, cross-compile matrix)
plus from R: trace conformance of the compiled M0 guard against the model (R:3040-3076), negative
controls (R:3166-3167), `KW_CFG_LOCK_DEBUG` (R:429-437), the check "no `__atomic_*` outside the
layer" on objects. Tests added by this record: `kw_cond_wait` masked; block under a spinlock;
the two Z1 patterns; idle stack with the MPU guard at 128 and 192; 31 and 32 cores compile;
saturation of the kernel LOCK (not only the guard) at 2, 3, 4 cores, lockstep and cycle schedules,
with the default (ticket + turn + word flags): no core below 25 % of the mean; start scenarios of
3.10; line delivery of 3.17. ARMv7-M code (PendSV, BASEPRI, FPU, NATIVE) is compile-checked only.
The fairness figures must be re-measured once the `scripts/kwemu` edit that was in progress on
2026-12-23 is finished (one image took 1 % fewer steps on the edited version).

## 2. Repair list (nothing is copied without these)

| # | Decision |
|---|---|
| Z1 | 3.2 change 1 |
| Z2, Z3, Z5, Z7, Z10 | the affected parts of F and R are not taken |
| Z4 | 3.18 (c) |
| Z6 | 3.9 rule |
| Z8 | 3.17 |
| Z9 | 3.10 |
| Z11 | 3.13 rule (IPI least urgent; generator check in `shared.md` 11) |
| Z12 | core range 1..32 after the mask fix of tree-build 3.22; `-O2` is a compile-only check, not a product build |
| Z13 | `KW_MODULE_BUILD` |
| Z14 | no clash: only `kw_drv_wait()` reserves bit 31 (`shared.md` 12) |

## 3. Gaps closed

1. Fairness: 3.5. Object locks: unfair, documented.
2. Interrupt table: 3.13.
3. Boot of a multi-core chip: 3.10.
4. Handler stack: 3.9.
5. Shared clock for tickless: 3.16 (`#error` until a SoC supplies one).
6. A core that stops while the system runs: not recoverable by the kernel. Defined behaviour:
   `kw_fatal_hook()` runs on the failing core, must not take kernel locks, and may be entered with
   the kernel lock held; other cores then spin with interrupts masked; recovery is the hardware
   watchdog. `kw_smp_call()` to a core outside `kw_cores_online()` returns `KW_EINVAL`; to a core
   that died later it waits without limit. **(Changed by the design review: section 8, item 8.)**
7. Core count 1..32; `-O2` compile-only.
8. Meaning of the public atomics: 3.2.
9. Caches on several M7 cores: I-cache on, D-cache off; `KW_CFG_ARM_DCACHE=1` with several cores is
   an `#error`. No MPU map for private cached data is designed.
10. RISC-V: 3.15.
11. NATIVE on several cores: 3.6.
12. ARMv7-M execution: not available (`kwemu` is ARMv6-M); the unicorn test stays optional;
    extending `kwemu` is not part of the foundations.
13. Byte stores: word flags by default (3.4).
14. Notification bits: `shared.md` 12.
Kernel functions owed to the modules area (`shared.md` 16): `kw_thread_scan_range` (code:
`design/tmp-judge-modules-symbols/kern/k1.c`, 140 / 128 B), `kw_timer_purge_range` (walk the armed
timers under the kernel lock; unlink every timer `t` with `in(t) || in(t->fn)`),
`kw_work_purge_range` (same over every work queue's pending list; `-1` while the handler that a
queue's thread is executing lies in the range), and `kw_thread_list()` copying under the lock. **(Changed by the design review: section 8, item 12.)**

## 4. Contract: changes to S:502-561

- `kw_arch_irq_enable / disable`: signatures of 3.13; add `kw_arch_irq_sync`; delete
  `kw_arch_irq_set_prio`, `kw_arch_irq_unused`, `KW_ARCH_IRQ_VECTORS_ATTR`.
- `kw_arch_busy_wait`: "at least `usec`, no division at run time".
- `kw_arch_code_sync(const void *a, uint32_t n)`: ALL cores (the arch cross-calls when an I-cache
  exists; empty inline on M0 / M3 / M4). **(Changed by the design review: section 8, item 9.)**
- `kw_arch_start_secondaries` returns `uint32_t` (3.10).
- `kw_arch_dcache_invalidate`: address and length must be multiples of `KW_ARCH_CACHE_LINE` (S's
  rule; F's rounding outwards is wrong for unaligned buffers).
- Add rules (after S's rules 1-4): "5. The IPI is the least urgent external interrupt. 6. After
  `kw_arch_irq_disable()` + `kw_arch_irq_sync()` no handler of that line runs on any core.
  7. Before `kw_arch_start()` a core touches no kernel object."
- `KW_ARCH_SHARED_DATA`: section `.kw_shared`. Add constant `KW_ARCH_BUSY_CYCLES_MIN`.

## 5. Options of this area (changes to S:2850-2897)

`KW_CFG_ATOMIC_BACKEND` default per tree-build 3.5; `KW_CFG_SWLOCK_VARIANT` default
`KW_SWLOCK_TURN`; `KW_CFG_SWLOCK_WORD_FLAGS` default 1; `KW_CFG_KLOCK_FAIR` default per 3.5;
`KW_CFG_SMP_BOOT` removed, `KW_CFG_SMP_START_POLLS` (1000..100000000, default 1000000) added;
`KW_CFG_ARM_VTOR` -> `KW_CFG_VECTOR_MODE`; `KW_CFG_IRQ_DYNAMIC`, `KW_CFG_IRQ_DEFAULT_PRIO` removed;
`KW_CFG_ATOMIC_SELFTEST`, `KW_CFG_LOCK_DEBUG` (0) added; `KW_CFG_NUM_CORES` 1..32;
`KW_CFG_IDLE_STACK_SIZE` rules of 3.9; the rest as S. **(Changed by the design review: section 8, item 10.)**

## 6. Order of work in this area (step F4 of `shared.md` 19)

S:3156-3179 with: (1) model checker first (depends on nothing); (2) the six defect fixes on native
atomics; (3) atomic header + emulation + guard + ticket lock; (4) IPI, start gate and parking,
vectors, interrupt entry of 3.13; (5) simulation changes; (6) RISC-V text; (7) kernel functions
for modules. File ownership per package as R:3375-3395. **(Changed by the design review: section 8, item 11.)**

## 7. Needs confirmation (default in brackets)

1. Synclock: register interface, number of cells, behaviour of a failed try. [one cell, stub.]
2. Is the lowest-numbered contender allowed to keep its flag (asymmetric protocol + turn word)
   instead of "everybody retreats"? [yes; the literal form livelocks in step and stays an option.]
3. Does the SoC have a global exclusive monitor (NATIVE on M3 / M4 / M7)? [unknown; SWLOCK.]
4. Can the shared RAM store single bytes independently (byte-lane flags, cheaper from 3 cores)?
   [unknown; one word per core.]
5. May DMB be dropped on M0 / M0+ / M3 / M4 (`KW_CFG_SMP_BARRIER=0`, about -90 B)? [no.]
6. Maximum and default core count. [1..32; boards 2, `ref_m3` 4.]
7. How a core learns its number, how the IPI is raised and acknowledged. [placeholders.]
8. Is starvation of object spinlocks under saturation acceptable? [yes.]
9. What should the other cores do when one core stops? [watchdog reset.]
10. RISC-V core: extension set, `mtvec` mode, RV32E, PLIC contexts. [RV32IMC, table works in both
    modes, no RV32E.]
11. Handler stack: how deep do device handlers nest on the real SoC? [512 B, 4 levels.]
12. Is `kw_sem_t` growing by 4 bytes acceptable for the closed lifetime defect? [yes.]
13. First execution of ARMv7-M code needs a board or a machine with an emulator. [owner provides.]

## 8. Changed by the design review (2026-12-24)

The final document is `design/arch-locks.md`; its section 1.3 gives the reasons and the measurements. Where an item differs from the text
above, the item wins. Items 1 to 12 are marked in place.

1. 3.2 change 1: the printed `kw_atomic_set()` (barrier, plain store, barrier) holds for NATIVE and UP only. On SWLOCK, SYNCLOCK and in
   modules the store goes through the guard, `(void)kw_atomic_rmw(a, 0u, v, 0u)`: a plain store between the load and the store of an emulated
   operation of another core is lost (1 to 82 of 2,000 measured).
2. 3.5: the fairness default costs 28 B (2 cores) and 44 B (4 cores) of shared RAM, not +14 / +16 B: the `want` flags must be words for the
   same reason as the flags. The literal protocol prints a compiler message (`#pragma message`), not `#warning`, which `-Werror` would turn
   into an error.
3. 3.6: R's self-test is not taken: it reported a false error in one schedule and never ended in another. The test of the final document
   (4.7) has core 0 as the only judge.
4. 3.10: only core 0 stores 0 to `KW_BOOT_SHARE->vectors`, after it has read its core id ("every core" failed the required late-release
   scenario in 8 of 8 runs). Added: every core but 0 waits at the start of `kw_kernel_start()` until core 0 is online; a tick core or
   interrupt core that does not answer ends in `kw_fatal_hook(5)` instead of "is left out".
5. 3.12: on ARMv6-M the ROM table has 16 + 32 entries, whatever the chip's number of lines.
6. 3.13: the function of the cross-call in `kw_arch_irq_sync()` is not empty: it masks the lines of the pending disable requests on the
   interrupt core. An empty function let the call return while a request made after the handler's own look was still unserved. In boot
   context (no core online) sync has nothing to do; `kw_arch_irq_enable()` from a thread polls for an interrupt core other than 0 that is
   still on its way.
7. 3.15: the alignment of the trap table is `KW_SOC_MTVEC_ALIGN` of `kw_soc.h`, default 64 (Ibex needs 256). Known limit, stated in the
   document: a trap taken with a bad `sp` traps again for ever; the guard is specified for the first version that can be assembled and run.
8. Gap 6: `kw_smp_call()` returns `KW_EINVAL` only if NONE of the requested cores is online (a call to `KW_AFFINITY_ANY` must go on working).
9. Section 4: `kw_arch_code_sync()` is `dsb; isb` inline on M0 / M3 / M4, not empty. `kw_arch_dcache_clean()` and `_invalidate()` may be
   called in any context. `KW_ARCH_KEY_UNMASKED()` must say "masked" in boot context: with `KW_CFG_KERNEL_IRQ_PRIO` the reset code raises
   BASEPRI. New rules 9 and 10 of the contract: an IPI arrives at some later time and a core pends its own switch itself; no core schedules
   before core 0 is online.
10. Section 5: `KW_CFG_FPU` defaults to 1 when the compiler has an FPU (`__ARM_FP`), else 0; 0 stays legal and is pinned in BL0 and BL1. The
    form of `kw_arch_irq_save()` for `KW_CFG_ARM_M7_BASEPRI_ERRATUM` puts PRIMASK back instead of clearing it. On a Cortex-M7
    `kw_arch_pend_switch()` ends with DSB. New SoC macros: `KW_SOC_HAS_MPU` (without it `KW_CFG_MPU_STACK_GUARD` is an `#error`) and the
    optional per-core hook `kw_soc_core_init()`.
11. Section 6: a package H (final `kw/kw_arch.h`, option blocks, and in today's architecture headers the names the kernel is about to use)
    comes first; package 4 owns all kernel files for its hunks; RISC-V and the loader functions come after package 4; `test_arch.c` grows
    with the packages 3, 4 and 8. Table: final document, section 9.
12. Section 3, kernel functions for the modules area: `kw_thread_scan_range()` also counts a thread that was woken from a wait on an object
    of the range, or whose wait timed out, and that has not run yet (it still has `wait_counter` set). For that, mutex, read-write lock and
    pipe finish their work on the object in the hold of the kernel lock in which the wait ends (`kw_wait_block()`), and the waker hands the
    timer status to a waiter of `kw_timer_status_sync()`. Budget 600 B on Cortex-M0 (`shared.md` 16). `kw_thread_list()` scans stacks in
    slices of 32 words per hold of the kernel lock.
13. 3.18: two more kernel defects were found and are fixed with the six: (g) `resched_core()` did not pend a switch for its own core when
    another core had already asked for one, so a blocking call relied on that core's IPI having arrived; (h) threads ran on the other cores
    while core 0 was still in `main()`.
14. Section 7, question 4: independent stores of neighbouring bytes and halfwords are a need of the whole kernel, not only a saving for the
    flags. New question: a write buffer in the bus that DMB does not drain. Question 14 of the document is about cores only.
