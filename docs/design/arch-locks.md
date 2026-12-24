# Final design `arch-locks`: architecture layer, atomic and lock backends

> **ORDER OF THE OWNER, 2026-12-24 08:30, wins over everything below:** ROM code (BL0), BL1 and firmware (kw-rtos) are three completely separate projects in
> separate folders and share NOTHING: no source, header, driver, build file, script or test. Read `SEPARATION.md` first. Every
> statement below about image kinds `bl0` / `bl1`, "kernel-less" or "boot-safe" drivers, `--model none`, a shared slot selection, `boot/common`, or about reusing
> kw-rtos code in a boot loader is VOID.

> "(INT-n)" marks the corrections of the integration review of 2026-12-24 (drivers and storage); they win over older text.

Scope: `include/kw/kw_arch.h`, `kw_atomic.h`, `boot_share.h`, `arch/*`, `soc/*/kw_soc.h`, the kernel's lock layer,
the six kernel defects, four kernel functions for the module loader. Binding input: `decisions/shared.md` as amended on
2026-12-24 (cited sh-N; where it differs from an area's record it wins), `decisions/arch-locks.md` (a-N), `FRAME.md` 8a; S:n = line n of
`proposals/arch-locks-small.md`. "tree-build n", "devicetree n", "modules n" = section n of the reviewed design of that area.
Paths are relative to `kw-rtos/`; line numbers are those of today's files.

**EXP** = `design/tmp-judge-arch-locks/final/`: `t/` is the reference
implementation. Every block headed by a path is that file, or the named part of it, exactly as compiled and run; what is
only named here is complete there. Copy from it and keep the directory until steps F4 to F6 are done; if a file and
this document differ, the document wins. `join.sh` joins it with the prototypes of the tree-build and devicetree areas
(`int/`); `verify.sh`, `verify_emu.sh` and `boards.sh` repeat the measurements; `doc/gen.py check` compares this text with the files.

**Evidence.** [M] measured or executed (arm-none-eabi-gcc 13.3.1, Apple clang on arm64, `scripts/kwemu`); [C] compiled
only; [N] fact from a research note. No hardware was available: ARMv7-M and RISC-V code has never run.
Places marked "(thin-layers)" carry `thin-layers.md` 7 (order of the owner of 2026-12-24, 11:20: short call paths), places marked "(13:25)" the decisions of
`decisions/shared.md` 21, entry 13:25. EXP holds the form before them; the marked place is what gets built. They are package TL2 of `thin-layers.md` 12.
**OPEN POINT n**: section 1.2. Sizes are bytes; "x / y" = Cortex-M0 / Cortex-M3.

**Design review (2026-12-24).** The open points of 1.2 and the findings AL-C01 to AL-C15 of the check are settled: 1.3. The reference
tree holds the changes (`EXP/t.before-review` is the tree before them; scripts of the review: `tmp-judge-arch-locks/review/`, its logs:
`EXP/log/rv_*`). Sizes are those of the changed tree; 1.3 says which runs were repeated on it.

---

## 1. Decisions

### 1.1 Numbered decisions

**D1. Names (a-3.1).** Mechanical rename `kw_port_X` -> `kw_arch_X` (15 names); contract `include/kw/kw_arch.h`, inline half
`arch/<arch>/include/kw_arch_cpu.h`, public atomics stay in `include/kw/kw_atomic.h`. Reason: step F1 is accepted by
"machine code unchanged". Rejected: Zephyr verbs (`kw_arch_irq_lock()` beside the public `kw_irq_lock()`), a function table
per architecture. Cost: 0.

**D2. CPU variant from compiler macros** (`__ARM_ARCH_6M__` ..., `__ARM_FP`, `__riscv`); `KW_CPU_KIND` only tells a Cortex-M7
from a Cortex-M4. Reason: cannot contradict `-mcpu`. Rejected: an option. Cost: 0.

**D3. Reset, vectors, faults and the context switch are `.S` files.** Reason: GCC 13.3 assembles inline code of a Cortex-M0 unit
in divided syntax and rejects `subs r0,#32` [N]. C functions that only assembly calls carry `KW_USED`; with LTO images ran [M].
Rejected: naked C functions. Cost: 0.

**D4. One 16-word frame on ARMv6-M and ARMv7-M, a second one only with an FPU.** Reason: first context, kill path and tools stay
common. Rejected: EXC_RETURN per thread without FPU (4 B of stack for a constant). Cost: switch 48 (v6-M), 28 (v7-M), 42 (FPU).

**D5. Atomic layer (a-3.2).** Three out-of-line functions (`kw_atomic_rmw`, `_cas_val`, `_load`) and the kernel-internal
`kw_atomic_tas`; backends NATIVE 1, UP 2, SWLOCK 3, SYNCLOCK 4. Public operations are sequentially consistent and compiler
barriers in every build; kernel sites use plain accesses with explicit `kw_smp_mb()`, each argued in 4.2 and 4.12. Module builds
(`KW_MODULE_BUILD`) call only the three functions. On the backend UP built-in code has the three in place (`KW_THIN`; about 15 cycles instead of 42 on M0) and modules call
their real copies (3.4, 4.1; thin-layers). Reason: smallest measured form; one module file runs on every backend.
Rejected: supplying `__atomic_*_4` (an inlined plain store would bypass the guard); 8-bit operations. Cost on M0: UP 90,
SWLOCK 418, SYNCLOCK 278; NATIVE on M3 118 with modules, 36 without [M].

**D6. `kw_atomic_set()` takes the guard on SWLOCK and SYNCLOCK. OPEN POINT 1.** Reason: a plain store that falls between the load
and the store of an emulated operation of another core is lost: 1 to 82 of 2,000 [M]. Cost: one guard round trip per call; the
kernel has no such call.

**D7. Words with a special primitive (a-3.3).** `kw_work_t.pending`: test-and-set, plain release. 8-bit `kw_event_t.ref`: under the
pool's spinlock. IPI reason word: removed. `nwait`: plain, under the kernel lock (checked with `KW_CFG_LOCK_DEBUG`). Rejected:
`kw_atomic8_*`, counting on the 32-bit header word (little endian only). Cost: 40 to 96 in `kw_fw.o`.

**D8. Software lock (a-3.4).** The owner's protocol with one changed rule: a core gives its flag up only for a LOWER-numbered core,
waits until that flag is down, takes its own again and re-checks; the lowest contender keeps its flag. One 32-bit flag word per
core. Reason: cores run in step, and "everybody gives up" livelocks for every fixed bus order (2 of 2, 6 of 6, 24 of 24) [M
model]; the word layout is the one of the FRAME, and it keeps the one lock that has no lock below it free of an assumption about byte stores
(the rest of the kernel, like every C program, needs neighbouring bytes to be stored independently: section 10, question 4). Rejected: staggered back-off (no variant is
free of deadlock under every schedule). Selectable: byte flags (up to 4 cores), no turn word, the literal protocol (byte
flags only; prints a compiler message, not `#warning`, which `-Werror` would turn into an error). Cost: D9.

**D9. Fairness (a-3.5).** Turn word around the guard and a ticket kernel lock: default of every SWLOCK build, the ticket also with
SYNCLOCK. Reason: a core that waits has interrupts masked; if it never gets the lock it is dead. Measured with the finished
simulator: 246 saturated runs (2, 3, 4 cores, 2 schedules, 41 pauses): no core starved, worst share 53 % of the mean; without
turn word and tickets cores starved with 2, 3 and 4 cores [M]. Rejected: fair object locks (4 B per object); documented as "may
wait without bound under saturation". Cost on M0: 84 + 40; RAM 28 B (2 cores), 44 B (4 cores) in `.kw_shared`: 8 per core + 12,
because the `want` flags must be words for the same reason as the flags. An uncontended operation takes 22 to 33 % longer (4.3); the
test workload as a whole took between 15 % fewer and 7 % more steps [M].

**D10. Synclock (a-3.4a).** ONE cell is the guard; SoC hooks `kw_soc_synclock_try(cell, core)`, `kw_soc_synclock_release(cell,
core)`. Fits "a read claims" and "write my id, read it back". Register access is a stub, built only with
`KW_CFG_SYNCLOCK_STUB=1`. Rejected: a cell per lock (number of cells unknown), a driver (the guard lies below every lock).
Cost: 40 with the stub hooks inlined.

**D11. The backend is never chosen silently (a-3.6).** Several cores without a choice: `#error`. NATIVE on several Arm cores needs
`KW_SOC_HAS_GLOBAL_MONITOR` and tests itself with every core it starts (240 B): without a global exclusive monitor both cores'
STREX succeed and nothing faults [N]. The test differs from the quoted code, which reported a false error in one schedule
and never ended in another [M]; 4.7. Rejected: NATIVE as default on ARMv7-M.

**D12. One core (a-3.7).** UP backend; spinlocks, guard, barriers vanish; core number constant 0; five `#if` regions in the
scheduler; layouts unchanged. Rejected: removing the lock members. Cost: 2,314 B less kernel code than 4 cores on M0 [M].

**D13. Core number (a-3.8).** `kw_soc_core_id()` where a register is known (`emu_m0`); placeholder SoCs define
`KW_SOC_CORE_ID_FROM_MSP`: the number of the handler stack that MSP points into (stack size a power of two). A register is read
only in the reset code (`kw_soc_core_id_asm`). Rejected: a board function. Cost of the MSP form: 116 / 144 to 152 over all sites. Both
forms ran on 4 cores [M].

**D14. Stacks (a-3.9).** `kw_arch_hstack[cores][size]` in `.kw_hstack`, idle stacks in `.kw_noinit`; MSP returns to the top when a core
becomes idle. Small profile 512 + 128. High-water marks on M0: handler 216 with SysTick, IPI, PendSV, a device line and
the fault path, 232 with the time events of `smp_demo`; idle 72 [M]. Budget of device handlers: 512 - 232 - 3 x 32 = 184 for ONE priority
level of device lines; every further level can nest on top and needs 216 B more (184 + frame; 288 with the FPU). The generator counts the levels and `drivers/core/kw_irq.c` refuses a stack that is too small on Arm (dt-driver-model 4.2; INT-04; on RISC-V handlers do not nest, 4.9).

**D15. Starting the other cores (a-3.10).** Every image parks every core but 0 in its reset code, without a stack, on a gate in the
boot share block; the firmware releases them by a STOP / SEEN / GO handshake with a time-out. Reason: stale RAM after a warm
reset cannot start a core early; a missing core cannot hang the boot. Rejected: one "go" word; an acknowledge without
limit. No core schedules a thread before the boot core is online; a tick core or interrupt core that does not answer is fatal (4.7). Cost: park 56,
release 112, 24 for the order of going online, 12 B of RAM per core.

**D16. IPI (a-3.11).** No reason word: every IPI pends a switch; a cross-core call uses one flag per core with one writer at a time.
No atomic operation in `kw_smp.c`. An IPI is latched and may arrive at any later time: no core relies on the IPI of another core for a switch
of its own (4.10 (g)). Cost: 368 with 4 cores, 64 with one [M].

**D17. Vectors (a-3.12).** `KW_CFG_VECTOR_MODE`: VTOR; RELAY (Cortex-M0: BL0's ROM table forwards through `KW_BOOT_SHARE->vectors`,
32 B of ROM, 4 B of RAM); REMAP (SoC stub). Word 0 = "BL0 handles exceptions itself". Rejected: a RAM copy of the table, a magic
word. The ROM's table of an ARMv6-M has all 32 lines that the architecture allows, so that a later chip with more lines can keep the ROM. **OPEN POINTS 2, 12.**

**D18. Interrupt lines (a-3.13, sh-11).** One entry calls `kw_irq_dispatch(line)`; all device lines are taken by core
`KW_CFG_IRQ_CORE`; `enable(line, prio)`, `disable(line)`, `sync(line)`; from another core `sync` is a cross-call that serves the pending disable requests on the
interrupt core. Reason: no generated code in the vector path, 0 B of RAM
per line, loadable drivers need no slot. Rejected: generated stubs, `{fn, arg}` table. Cost: entry 12, table 4 per line, 152
(one core) or 472 (several) [M].

**D19. Faults (a-3.14).** One record type per architecture; decoder and text live there; a killed thread returns into an endless loop
on a fresh frame at the top of its own stack. Reason: chaining into PendSV is allowed, not promised, by the architecture.
Rejected: reusing the Arm field names on RISC-V. Cost: 40.

**D20. FPU.** EXC_RETURN per thread, s16-s31 saved only for threads that used the FPU, lazy stacking as reset leaves it, CPACR written
in the reset path of a firmware so that `main()` may use the FPU; BL0 and BL1 never switch it on (`KW_CFG_FPU=0` pinned, sh-13).
Rejected: "owner of the FPU" (impossible with migration). Cost: 14 of code, 4 per frame, up to 136 more stack. [C] **OPEN POINT 8.**

**D21. Cortex-M7 caches.** I-cache on; D-cache only with one core (`#error` otherwise: no coherency between cores [N]).
`KW_ARCH_CACHE_LINE` is 32 only while the D-cache is on. `kw_arch_code_sync()` acts on all cores. Cost: 234. [C] **OPEN POINT 3.**

**D22. Stack guard.** 32 read-only bytes in MPU region 0; PMSAv6 enables one of eight sub-regions of a 256-byte region (at most 35 B
of a stack lost). Ran on the simulator's Cortex-M0+ MPU with 1 and 2 cores [M]. An MPU is optional on every Cortex-M but the M0, which has none:
the SoC states it (`KW_SOC_HAS_MPU`), the start code checks it (`kw_fatal_hook(5)`). Rejected: 256-byte alignment of stacks.
Cost: 152 to 188.

**D23. RISC-V (a-3.15).** RV32IMC, machine mode, `tp` = hart record, one trap entry, switch at trap exit, `ecall` at the unmask
point, CLINT, PLIC. Not assembled; the C parts pass a compiler front end; the trap text ran 8,000 interpreted traps [M].
Rejected: a self software interrupt as PendSV (arrival time not specified [N]). **OPEN POINT 4.**

**D24. Time (a-3.16, sh-17).** SysTick on every core; no 64-bit division in the port; `KW_CFG_TICKLESS=1` on Arm needs
`KW_SOC_HAS_SHARED_COUNTER`, also with one core (SysTick stops in idle). `kw_arch_busy_wait()` waits at least the time asked (M0: 13
cycles per turn against the assumed 8 [M]). Cost: 0.

**D25. Simulation (a-3.17, sh-11).** An interrupt token per simulated core: handlers wait until the core is unmasked. Lines, latch,
enables and the delay belong to `kw_sim_bus.c`; the port delivers at unmask, tick and idle. Plain accesses are RELAXED host
atomics, so missing barriers show on a weakly ordered host (SEQ_CST accesses, as in the proposal, hid them): without barriers the suite hangs, without the token the masking test fails
[M]. Rejected: a lock slot per host thread.

**D26. Six kernel defects (a-3.18):** 4.10. All reproduced on today's sources, gone after the fix [M]. Rejected: "documented rules" for
object lifetimes (1,015 and 106 hits in 300,000 rounds); unmasking during a wait (lets another thread into a spinlock section).
Cost: about 125 [N]. The design review found two more of the same kind, (g) and (h), fixed in the same package: 4.10.

**D27. Functions for the loader (sh-16):** 4.11, with `KW_CFG_MODULES` only. Reason: a module's memory is freed only when no thread, timer,
callback or work item refers to it and no blocking call of another thread is still at work on one of its objects: a waiter is counted from the start
of its wait to the last access of its call, also when it was woken and has not run yet (4.11). Names in `kw_thread_info_t` and `kw_core_info_t` become copies (arrays), as the modules
document needs. Rejected: ownership records per object (RAM in every object); a list of work queues (they are found through
their threads); a list of the callbacks that run (52 B more: over the budget). Cost on M0: 472 with one core, 586 with several, of
the 600 allowed (sh-16; 576 before the review) [M]; RAM 8 per work queue, 8 per `kw_thread_info_t` and `kw_core_info_t`, 16 in the fault record. **OPEN POINT 6.**

**D28. Derived chips (`FRAME.md` 8a):** 4.14. Hooks of `kw_soc.h` are macros that a derivative redefines; the SoC block's address and
the priority bits come from the devicetree; errata are flags tested with `if ()`, and `kw_soc_core_init()` holds the register writes that every core needs; the boot share block has a version. Rejected:
chip names in shared code; run-time tables. Cost: 0; an erratum chosen at run time 16 per place + 4 B of RAM. **OPEN POINTS 11, 12.**

**D29. Verification without hardware:** a model checker, the compiled guard checked against the model, negative controls. Section 6.

**D30. Two components per architecture (sh-3).** `arch`: reset, parking, vectors, handler stacks, delay; no kernel header; every image
kind. `arch_kernel`: the port; firmware and host. In a firmware the vector table of `arch` names handlers of `arch_kernel`. Shared code is a
third one, `arch_common`; the file of the guard is chosen by `SOURCES_IF KW_CFG_ATOMIC_BACKEND=...`. Cost: 0.

**D31. One core: spinlock, interrupt lock, `kw_thread_self()` and `kw_is_in_isr()` in place for built-in code (thin-layers).** Form and conditions: 3.10. Reason: on one core a
spinlock is the interrupt mask, 9 cycles behind two calls of 18 and 21 (131 -> 109 cycles for a round trip on M0 [T]). A module calls the real functions, which are the same text, so
its keys do not depend on the number of cores. Rejected: `static inline` beside a real function of the same name ("redefinition", GCC and clang). Several cores, `KW_CFG_LOCK_STATS` or
`KW_CFG_LOCK_DEBUG`: ordinary functions, as before.

**D32. The short mutex fast path only with a proof (13:25).** `kw_mutex_lock()` + `kw_mutex_unlock()` without contention took 204 cycles, about 88 in the research model. Package TL2
examines that form with the model checker of 6.1 and takes it only if every property of the present mutex holds: a waiter knows the owner, priority inheritance, `KW_EISR` of a caller that
may not block, abort of a waiter and of an owner, 1 to 4 cores, every lock backend. Else the present mutex stays and the package reports which property failed. The budgets of
`tests/emu/paths` count the present one.

### 1.2 Open points

| # | Where | Problem | Reading used here |
|---|---|---|---|
| 1 | a-3.2 change 1 against its source S:1228-1281 | The printed `kw_atomic_set()` (barrier, plain store, barrier) loses stores on SWLOCK and SYNCLOCK [M] | plain on NATIVE and UP; `kw_atomic_rmw(a, 0, v, 0)` on SWLOCK, SYNCLOCK and in modules |
| 2 | sh-10 rule 2, a-3.10, a-3.12: "every core, before the core id is read, stores 0 to `vectors`" | A core that leaves reset after the firmware has installed its table wipes the word; the next exception on any core ends in BL0's fatal handler: 8 of 8 runs of the required scenario "late release" [M] | core 0 alone clears it, right after it knows its number. All five scenarios pass on 2, 3 and 4 cores [M] |
| 3 | a-4: `kw_arch_code_sync()` "empty inline on M0 / M3 / M4" | Code written to RAM needs DSB and ISB there as well (AN321 4.20 [N]) | inline `dsb sy; isb`, 8 B, no cross-call |
| 4 | a-3.15: trap table `.balign 64` | Ibex, the one vectored-only core in the notes, needs 256 bytes | `KW_SOC_MTVEC_ALIGN` in `kw_soc.h`, default 64 |
| 5 | placeholder `soc.dtsi` (devicetree 3.4) against the CPU table (tree-build 4.2); not this area, found in the joined build | `/cpus` says `arm,cortex-m4f`, `arm,cortex-m7f`, the table expects `arm,cortex-m4`, `arm,cortex-m7`: `ref_m4f`, `ref_m7f` do not configure [M] | the names of the table; one of the two areas has to change |
| 6 | sh-16: "a thread never dies while its count is not zero" | Read as a rule for every death it would change `kw_thread_abort()` ("mutexes it holds are NOT released") and the removal of a thread that faulted | it binds the abort by `kw_thread_scan_range()` only; the other two stay as they are |
| 7 | tree-build 8: "whether the core of the SoC has an MPU is tested in C" | No fact or macro says it | `KW_SOC_HAS_MPU`, by the pattern of `KW_SOC_HAS_GLOBAL_MONITOR`; without it the option is an `#error` |
| 8 | a-5 ("the rest as S": `KW_CFG_FPU` default 0) against the boards of tree-build, which do not set it | A firmware compiled for hard float would fault at its first FP instruction | the default follows `__ARM_FP`; 0 stays legal and is pinned in BL0 and BL1 (sh-13) |
| 9 | tree-build OPEN POINT 19 (c): why host tests stall beside a foreign load | Not the simulation: the build machine stops busy processes. A stalled test got no CPU time for 36 s and took no signal, and busy loops without kw code stopped at the same moment; a deadlocked simulation uses 2.5 s of CPU per second [M] | `kwtest.py` should not count a step in which the CPU time of the test did not move |
| 10 | a-gap 6: `kw_smp_call()` to a core that is not online returns `KW_EINVAL` | `kw_smp_call(KW_AFFINITY_ANY, ...)` must go on working | `KW_EINVAL` only if none of the requested cores is online |
| 11 | `FRAME.md` 8a rules 5 and 7; tree-build OPEN POINT 17 leaves the hook that reads the silicon revision to this area | Rule 7 (hand-off contract with a version) has no carrier | the hook is `kw_soc_early_init()`, on core 0 only: none runs on every core. `KW_BOOT_SHARE_VERSION` in `boot_share.h`; the boot area stores and checks it |
| 12 | a-3.12, sh-10: the ROM's table has `16 + KW_DT_IRQ_LINES` entries, the parking loop knows `KW_DT_NUM_CPUS` cores | on a CPU without VTOR both numbers are frozen in the ROM: a derived chip with more lines or cores cannot use them with the old ROM | built from the chip's own devicetree, as recorded; section 10, question 14 |
| 13 | a-3.6: the quoted self-test | It reported a false error in one schedule and never ended in another [M] | the version of 4.7: core 0 is the only judge |
| 14 | a-3.5: `#warning` for the literal protocol | `-Werror` turns it into an error | a compiler message (`#pragma message`) |
| 15 | sh-16: at most 576 B for the loader functions on Cortex-M0 | A list of the callbacks that run would cost 52 B more | `kw_timer_purge_range()` waits until no timer callback at all runs on another core |
| 16 | tree-build: stand-in facts before F3; board `emu_m0_s` | `KW_DT_IRQ_PRIO_BITS` and the `KW_DT_IPI_*` facts are missing for boards with several cores; the data RAM of `emu_m0_s` is too small for `modhost` | section 8; `KW_BOARD_SKIP_IMAGES=modhost` |
| 17 | `kw_sim_bus.c` (devicetree area): storm limit | 1,000 deliveries of one line whose level never changes count as a storm, also when a test raises the line that often | the tests of this area use two lines in turn |
| 18 | a-3.5: fairness costs +14 / +16 B of RAM | The `want` flags must be words: 28 B (2 cores), 44 B (4 cores) [M] | the measured numbers (D9) |

### 1.3 Design review of 2026-12-24

**Open points.** "Record" = the decision record was changed too (`decisions/arch-locks.md` section 8, `decisions/shared.md` section 21).

| # | Decision |
|---|---|
| 1 | Confirmed: `kw_atomic_set()` is a plain store on NATIVE and UP and goes through the guard on SWLOCK, SYNCLOCK and in modules (D6). Record a-3.2 |
| 2 | Confirmed: core 0 alone clears the relay word, right after it knows its number. What remains is an NMI or a fault on some core in the few instructions before that store. Record sh-10 rule 2, a-3.10, a-3.12 |
| 3 | Confirmed: `dsb; isb` inline where no instruction cache exists. Record a-4 |
| 4 | Confirmed: `KW_SOC_MTVEC_ALIGN`, default 64. Record a-3.15 |
| 5 | The devicetree changes: `/cpus` names the core without the FPU (`arm,cortex-m4`, `arm,cortex-m7`), as the CPU table of tree-build expects. FPU and float ABI are said by the CPU kind of the board; a compatible string could not tell `cortex-m7f` from `cortex-m7fd`, and soft float on a core with FPU is a legal kind. Record sh-6; section 8 |
| 6 | Confirmed: the rule binds the abort by `kw_thread_scan_range()` only; `kw_thread_abort()` and the removal of a thread that faulted stay as they are. Record sh-16 |
| 7 | Confirmed: `KW_SOC_HAS_MPU`; without it the option is an `#error`, and a chip that reports no MPU ends in `kw_fatal_hook(5)` |
| 8 | Confirmed: the default of `KW_CFG_FPU` follows `__ARM_FP`. 0 on a kind with FPU stays legal and means: the FPU stays off, an FP instruction faults. The help text said otherwise and is corrected. Record a-5 |
| 9 | Confirmed with one change: a step without CPU time is not counted, but a hard limit in wall-clock time stays, because a simulation in which every host thread sleeps uses no CPU time either. Section 8 |
| 10 | Confirmed: `KW_EINVAL` only if none of the requested cores is online. Record a-gap 6 |
| 11 | Confirmed, and one hook is added: `kw_soc_core_init()`, a macro of `kw_soc.h` that every core runs at its start, 0 B when empty (3.5); question 15 of section 10 is closed by it. The version field of the boot area must stand at a place of `info[]` that never moves. Section 8 |
| 12 | Changed for the lines: the ROM table of an ARMv6-M has all 32 lines (4 B of ROM per line that the chip lacks; 0 B on the placeholder chips). Kept for the cores: a ROM built for fewer cores keeps the surplus cores parked, which is safe; a ROM built for more would let a core poll a gate that is ordinary RAM of the image. Record sh-10 rule 5, a-3.12 |
| 13 | Confirmed: the self-test of 4.7 replaces the recorded one. Record a-3.6 |
| 14 | Confirmed: a compiler message, no `#warning`. Record a-3.5 |
| 15 | The budget of sh-16 is raised from 576 to 600 B on Cortex-M0, because the scan must also count woken waiters (AL-C02): 472 B with one core, 586 B with several. No budget is set for other CPUs (Cortex-M3: 456 / 606). The wait for every timer callback stays. Record sh-16 |
| 16 | Stays a request to tree-build: section 8 |
| 17 | The tests keep using two lines in turn; the limit belongs to the devicetree area: section 8 |
| 18 | Confirmed: 28 B (2 cores), 44 B (4 cores). Record a-3.5 |

**Findings of the check** (its programs: `tmp-judge-arch-locks/check/`). All fifteen are accepted.

| Finding | Was | Now | Where; test |
|---|---|---|---|
| AL-C01 | `kw_arch_irq_sync()` could return with the line still enabled: the IPI handler looked for disable requests before it looked for the cross-call | the cross-call itself serves the requests | 4.9; `sync.c` |
| AL-C02 | the scan did not count a waiter that was woken and had not run yet; that thread then wrote into freed memory | counted until the last access of its call; mutex, read-write lock and pipe finish in the hold of the kernel lock in which the wait ends; the timer hands its status over | 3.10, 4.11; `test_scan_woken` |
| AL-C03 | a core that blocked did not pend its switch when another core had asked for one: it relied on that core's IPI having arrived | the own core always pends | 3.1 rule 9, 4.10 (g); `ipi.c` |
| AL-C04 | threads ran on the other cores while core 0 was still starting cores: `kw_arch_irq_enable()` failed in the first thread and in boot context | no core schedules before core 0 is online | 3.1 rule 10, 4.7, 4.10 (h); `first.c`, `boot.c` |
| AL-C05 | the work packages could not be built in the stated order | a first package H, order and owners corrected, every hunk of 4.13 names its package | 2, 4.13, 9 |
| AL-C06 | the erratum form of `kw_arch_irq_save()` switched interrupts on in boot code; with BASEPRI, boot context looked unmasked | PRIMASK is put back; the reset code raises BASEPRI | 3.2, 4.6, 4.15 |
| AL-C07 | independent byte stores were presented as an optimisation of the flags | named as a need of the whole kernel | D8, section 10 question 4 |
| AL-C08 | no DSB between the write that pends a switch and the unmask | DSB on Cortex-M7 | 3.2, 4.6 |
| AL-C09 | a bad `sp` makes the RISC-V trap entry trap again for ever; the document did not say so | stated as a limit; the guard is specified for the first version that can be assembled and run | 4.8, 6.5 |
| AL-C10 | proofs of the test plan had no place in the tree | model checker, conformance, set race and the review's checks are CTest entries; stack guard and negative controls are named with what they still need | 6.1 to 6.3, 9 |
| AL-C11 | `kw_thread_list()` scanned a whole stack with interrupts masked | 32 words per hold of the kernel lock | 4.11; `test_thread_list` |
| AL-C12 | a write buffer in the bus was not named | condition and question | 4.3, section 10 question 16 |
| AL-C13 | a missing tick core left a kernel without time | `kw_fatal_hook(5)`, also for the interrupt core | 4.7; `app.c` with `KW_CFG_TICK_CORE=1` |
| AL-C14 | six contradictions in contract, text and help texts | corrected | 3.1, 4.10, D27, 5.1 |
| AL-C15 | `boot_share.h` did not compile without `KW_DT_NUM_CPUS`; a request written with the data cache on was lost at reset | `defined()`; a rule for the writer | 3.6, 8 |

**Runs on the changed tree** (logs `EXP/log/rv_*`) [M]: the 20 configurations of the existing host suites; `regress` and `arch` in 12 configurations; the acceptance
programs of the modules area and the test of the driver core on 1 core (UP) and 4 cores (SWLOCK); the joined tree: all 8 boards build with lint, map check and
budgets, CTest on `sim` 161 of 161 and on `emu_m0` 60 of 60 (whole kernel on 1 to 4 cores with SWLOCK and SYNCLOCK, start scenarios, saturation with the default
lock, conformance, set race, the checks of the review); the 27 refused configurations; the RISC-V front end; all sizes. **Not repeated:** the cycle counts of 4.3,
the stack marks of D14 (the runs of the review showed 176 to 200 B of handler stack and 72 B of idle stack), saturation with the other lock variants, the stack
guard, the self-test against an empty guard, runs of LTO images, the negative controls of 6.2, the interpreter runs of the RISC-V trap text (that text did not
change). Compiled only, like all ARMv7-M code: the erratum form of `kw_arch_irq_save()`, BASEPRI in the reset code, DSB in `kw_arch_pend_switch()`.

---

## 2. Files

C create, R move or rename, M modify, D delete; (I) shared file, merged by the integrator. "W" = work package of section 9 (H = its first package). State before: steps
F0 to F2 of tree-build are done.

| | File | Content | W |
|---|---|---|---|
| C | `include/kw/kw_arch.h` | kernel <-> architecture contract (3.1); F1 created it as a forwarder | H |
| C | `include/kw/boot_share.h` | layout of the boot share block, gate constants (3.6) | 5 |
| M | `include/kw/kw_atomic.h` | rewritten (3.4) | 4 |
| M (I) | `include/kw/kw_config.h` | options and rules of section 5 (package H); `KW_CFG_CLOCK_HZ` deleted (package 6, with its last users) | H, 6 |
| M | `include/kw/kw.h` | `kw_sem_t.lock`, `kw_thread_t.abort_req`, `.mutexes`, names as arrays, comments, two functions for the loader; the one-core forms and two ring functions (thin-layers) (3.10) | 2, 8, TL2 |
| M | `include/kw/kw_work.h` | two members of `kw_workq_t`, `kw_work_purge_range()` (3.10) | 8 |
| M | `include/kw/kw_fault.h` | RISC-V record; `name` (3.9) | 6, 8 |
| M | `kernel/kw_internal.h` | comment on the port out; lock helpers; `kw_noblock()`; `kw_wait_block()` (3.10) | 2, 4, 8 |
| M | `kernel/kw_kernel.c`, `kw_sync.c`, `kw_ipc.c`, `kw_heap.c`, `kw_work.c` | 4.10 to 4.13 | 2, 4, 8 |
| M | `kernel/kw_smp.c` | rewritten without read-modify-write (4.4) | 4 |
| M | `kernel/kw_fault.c` | keeps the policy, copies the name; decoder and text leave | 6 |
| M | `subsys/fw/kw_fw.c` | reference count under the pool's lock; public atomics | 4 |
| M (I) | `subsys/shell/kw_shell.c` | two lines: names are arrays (4.13) | 8 |
| C | `arch/common/{kw_guard.h,kw_atomic_emul.c,kw_swlock.c,kw_synclock.c}` | guard interface (private); emulated operations and functions for modules; software lock; lock cell | 4 |
| C | `arch/common/kw_smp_start.c` | `kw_arch_start_secondaries()`, self-test | 5 |
| M | `arch/{common,arm,riscv,sim}/CMakeLists.txt` | components `arch_common`, `arch`, `arch_kernel` (3.12); package 4 writes `arch_common` without `kw_smp_start.c`, package 5 adds it | 4, 5, 7, 3 |
| M | `arch/arm/include/kw_arch_cpu.h` | rewritten (3.2); package H first adds to the header of today what the kernel needs | H, 6 |
| M | `arch/arm/kw_arm_port.c` | first context, start of a core, tick, idle, time | 6 |
| C | `arch/arm/kw_arm_boot.c` | handler stacks, delay, FPU switch: no kernel | 5 |
| C | `arch/arm/kw_arm_reset.S`; `kw_arm_start.S` | `kw_reset`, `kw_arch_park`; `kw_arch_secondary_entry`, `kw_arch_start` | 5 |
| C | `arch/arm/kw_arm_vectors.S` | vector table, `kw_arm_irq_entry`, ROM forwarder, `kw_boot_exception` | 5 |
| C | `arch/arm/kw_arm_v6m.S`, `kw_arm_v7m.S` | `PendSV_Handler`, fault entries | 6 |
| C | `arch/arm/kw_arm_irq.c` | NVIC lines, IPI handler | 5 |
| C | `arch/arm/kw_arm_fault.c`, `kw_arm_fault_text.c` | record and kill path; `kw_fault_reason()`, `kw_fault_print()` (moved; the simulation compiles this file too) | 6 |
| C | `arch/arm/kw_arm_mpu.c`, `kw_arm_cache.c`, `kw_arm_scs.h` | stack guard; Cortex-M7 caches; register addresses | 6 |
| C | `arch/riscv/include/kw_arch_cpu.h`, `kw_rv_reset.S`, `kw_rv_boot.c`, `kw_rv_trap.S`, `kw_rv_port.c`, `kw_rv_plic.c`, `kw_rv_fault.c` | RV32 port, not assembled (4.8) | 7 |
| M | `arch/sim/include/kw_arch_cpu.h`, `arch/sim/kw_arch_sim.c`; C `arch/sim/include/kw_sim.h` | contract half; token, delivery of lines, lock cell (4.9); test control (3.8); package H as for Arm | H, 3 |
| M | `soc/{sim,emu_m0,kwref_arm,kwref_arm_r1}/kw_soc.h`; C `soc/kwref_rv32/kw_soc.h`, `soc/{emu_m0,kwref_arm,kwref_rv32}/kw_soc_asm.inc` | SoC hooks (3.5) | 5, 7 |
| C | `soc/kwref_arm/soc_release.c`, `soc_remap.c` | C hooks, one per file | 5 |
| D | `soc/kwref_arm/soc.c`, `arch/arm/kw_arm_start.c`, `arch/arm/include/kw_board.h`, `tests/target/layout/start.S` | replaced by the files above | 5 |
| M | `samples/smp_demo/main.c`, `samples/{smp_demo,modhost}/CMakeLists.txt` | `kw_arch_start_secondaries()` instead of `board_init()`, `board_start_secondary_cores()`, `secondary_main()`; `arch arch_kernel arch_common`; `modhost`: `PIN ${KW_PINS_ONE_CORE}`. `modhost` stays on the two-pass link of stage 1 until F6 (`shared.md` 19, tree-build 4.12; amended 2026-12-24, cross-area) | 5 |
| M | `boards/{ref_m0,emu_m0}/board.cmake`; `boards/emu_m0_s/board.cmake` | `KW_BOARD_SKIP_IMAGES` goes; the derived board gets its own, `modhost` (its data RAM is too small) | 5 |
| M (I) | `cmake/kw_test.cmake`; `cmake/kw_config.cmake` | `KW_TEST_COMPONENTS` + `arch_common`, `KW_TEST_BACKEND_VARIANTS` filled as its comment says; `KW_CFG_FPU=0` joins `KW_KIND_PINS_bl0` | 4; 6 |
| M | `tests/target/layout/{CMakeLists.txt,main.c}` | links the real start code (6.3) | 5 |
| C | `tests/kernel/test_regress.c`, `tests/kernel/test_arch.c` | defects (a) to (f); masking and lines, atomics, clean-up (6.2): `test_arch.c` grows with the packages | 1; 3, 4, 8 |
| C | `tests/build/order_patterns.c`, `order_patterns.py`; M (I) `tests/build/CMakeLists.txt` (text: `EXP/t/tests/build/chk_order.cmake`), `tests/kernel/CMakeLists.txt` | the two ordering patterns (6.4), sets `chk_order_up`, `chk_order_sw`; host tests `regress`, `arch` | 4; 2, 3 |
| C | `tests/emu/kwlockmc.py`, `kwlockmc.expect` | model checker, expected table (3.13, 6.1) | 0 |
| C | `tests/target/kernel/` | `CMakeLists.txt`, `bl0.c app.c guard.c sat.c setrace.c sync.c ipi.c first.c boot.c`, `cpus3.overlay.dts cpus4.overlay.dts shared.overlay.dts` (6.3) | 5, 6 |
| C | `tests/emu/kernel/` | `kwrun.py run_kernel.py run_sat.py run_guard.py run_checks.py test_conform.py` (3.13) | 5, 6 |

---

## 3. Interfaces

### 3.1 The contract: `include/kw/kw_arch.h`

Contexts: **T** thread, **I** interrupt handler (switch and fault handler included), **B** boot (before `kw_arch_start()` on that core).
"masked" = interrupts masked on the calling core by `kw_arch_irq_save()`, or I. K = the kernel lock may be held. "inline" entries are
macros or inline functions of `kw_arch_cpu.h`.

| Symbol | Form | Context | Contract |
|---|---|---|---|
| `kw_key_t kw_arch_irq_save(void)` | inline | T I B, nests | masks every interrupt that may call a `kw_` function on THIS core |
| `void kw_arch_irq_restore(kw_key_t)` | inline | T I B | puts the state back. If that unmasks in T and a switch is pended on this core, the switch is taken before the caller's next instruction, all registers preserved. No spinlock may be held |
| `KW_ARCH_KEY_UNMASKED(key)` | macro | any | non-zero if interrupts were enabled before the matching save; boot context counts as masked in every build (4.6) |
| `uint32_t kw_arch_core_id(void)` | inline | masked | 0 .. `KW_CFG_NUM_CORES` - 1; the constant `0u` with one core. Does not depend on a thread field |
| `int kw_arch_in_isr(void)` | inline | any | non-zero in every handler, also inside `kw_sched_swap()` |
| `void kw_arch_pend_switch(void)` | inline | masked; K | latches a switch request for THIS core; idempotent; never lost; legal in B |
| `void kw_arch_ipi(uint32_t core)` | inline | masked; K | `core` (online, not the caller) runs `kw_ipi_isr()`; latched; it arrives at some later time (rule 9). Several cores only |
| `void kw_arch_cpu_relax(void)` | inline | any | body of a spin loop |
| `void kw_arch_mb(void)` | inline | any | every earlier load and store of this core is ordered before every later one, as seen by other cores, bus masters and device registers |
| `kw_arch_load(p)`, `kw_arch_store(p, v)` | macro | any | exactly one 32-bit access, no ordering |
| `uint32_t kw_arch_cycles_local(void)`, `uint64_t kw_arch_cycles_to_us(uint64_t)` | inline | masked | free-running counter of this core, or the constant 0 (ARMv6-M) |
| `uint64_t kw_arch_clock_ticks(void)` | inline | any, no lock | `KW_CFG_TICKLESS`: shared monotonic tick count |
| `void kw_arch_alarm_set(uint64_t tick)` | inline | K, any core | one-shot alarm; all ones cancels, a past time fires at once; its handler calls `kw_alarm_isr()` and wakes a sleeping core |
| `void kw_arch_clock_skip(uint32_t)` | inline | T | tickless test hook; nothing on hardware |
| `void kw_arch_idle(void)` | function | T (idle), unmasked | waits for an interrupt; may return early; tickless: stops this core's periodic tick meanwhile |
| `void kw_arch_busy_wait(uint32_t us)` | function | any | at least `us` microseconds, no division at run time; `us` x MHz must fit 32 bits |
| `uint64_t kw_arch_time_us(void)` | function | any | microseconds since boot; takes no kernel lock |
| `void *kw_arch_stack_init(t, stack_top)` | function | T I | builds the first context, `kw_thread_trampoline(t)` with interrupts enabled; returns `t->sp`. `stack_top`: one past the last word |
| `void kw_arch_start(idle)` | function, no return | B, masked, switch pended, kernel lock released | becomes this core's idle thread; starts tick, interrupt priorities, IPI line; unmasks; calls `kw_idle_loop()` |
| `uint32_t kw_arch_start_secondaries(void)` | function | B, core 0, after `kw_kernel_init()` | starts the cores 1 .. `kw_boot_cores()` - 1 (4.7; boot-firmware F2: the smaller of the cores of the information block and `KW_CFG_NUM_CORES`; OP-01); returns the mask of cores that answered, bit 0 always set |
| `void kw_arch_reset(void)` | inline, no return | any, fault handlers and a held kernel lock included | asks the chip for a reset of all cores. With `KW_CFG_ARM_DCACHE` it first cleans the whole data cache by set and way, so that everything written so far is in RAM for the next start (OP-22) |
| `int kw_arch_irq_enable(line, prio)` | function | T B | priority, then enable, on core `KW_CFG_IRQ_CORE`. `prio`: devicetree level, 0 = most urgent (3.7). `KW_EINVAL`: no such line, the IPI line, `prio` not representable or not maskable, boot context while `KW_CFG_IRQ_CORE` != 0, the interrupt core not online (4.9) |
| `void kw_arch_irq_disable(line)` | function | T I B | masks. On the interrupt core in effect on return; from another core at the latest when `kw_arch_irq_sync()` returns. Enable again only after a sync |
| `void kw_arch_irq_sync(line)` | function | T B | after disable: no handler of the line runs or starts on any core |
| `void kw_arch_dcache_clean(a, n)` | inline / function | any | writes cached data of the range to memory (before a device reads it) |
| `void kw_arch_dcache_invalidate(a, n)` | inline / function | any | forgets cached data (before and after a device writes). `a`, `n`: multiples of `KW_ARCH_CACHE_LINE` |
| `void kw_arch_code_sync(a, n)` | inline / function | T | after code was written: no core executes stale instructions of the range |
| `int kw_arch_fault_data_addr(f, &addr)` | function | any | 1 and the data address the fault was about, or 0 |
| `KW_ARCH_POLL()` | macro | T | simulation: preemption point of paths that never mask; else nothing |
| `KW_ARCH_SWITCH_HOOK(next)` | optional macro | I, K | called when a core switches to another thread (stack guard) |
| `KW_ARCH_STACK_ALIGN`, `KW_ARCH_STACK_MIN_WORDS` | constants | | 8 / 16 / 4 bytes (Arm / RISC-V / simulation); 32 words, 72 with FPU, 64 on RISC-V |
| `KW_ARCH_CACHE_LINE`, `KW_ARCH_BUSY_CYCLES_MIN` | constants | | 32 with the D-cache on, else 0; 8 (M0, M0+, M3, M4), 3 (M7, RISC-V) |

Rules for every port and every caller:

1. The switch handler is the least urgent handler of its core and never preempts one. After `kw_sched_swap()` has returned it does not
   touch the outgoing thread's stack or control block.
2. Tick handler and switch handler of one core never interrupt each other.
3. A handler that the kernel mask cannot block calls no `kw_` function, atomics included.
4. NMI and fault handlers take no guard and no lock before the fault has been found recoverable.
5. The IPI is the least urgent external interrupt (the devicetree generator refuses a board where it is not).
6. After `kw_arch_irq_disable()` + `kw_arch_irq_sync()` no handler of that line runs on any core.
7. Before `kw_arch_start()` a secondary core touches no kernel object (exceptions: the self-test words of 4.7; the `online` flag of core 0, which it waits for).
8. The IPI handler acknowledges the hardware, then a barrier, then looks at what was asked.
9. An IPI arrives at some time after it was raised: no bound is assumed. A core that needs a switch of its own pends it itself, also when
   another core has already asked this core to reschedule.
10. No core schedules a thread before core 0 is online: `kw_kernel_start()` waits for it on every other core. Until then `kw_cores_online()` is 0,
    and that is how the architecture knows boot context. Boot context is masked for the kernel in every build.

`include/kw/kw_arch.h`:

```c
/* kw-rtos: the kernel <-> architecture contract (context and lock rules: design, section 3.1).
 * Assembly files include this header too: they see the constants only. */
#ifndef KW_ARCH_H
#define KW_ARCH_H

#include "kw/kw_config.h"
#include "kw/cpu_kind.h"

/* Images of the boot stages have no kernel: they use reset, vectors, busy wait and barriers only. */
#if defined(KW_IMAGE_BL0) || defined(KW_IMAGE_BL1)
#define KW_ARCH_KERNEL 0
#else
#define KW_ARCH_KERNEL 1
#endif

/* Lines of the interrupt controller this image has vectors for. */
#if defined(KW_DT_IPI_IRQ) && KW_CFG_NUM_CORES > 1 && KW_DT_IPI_IRQ >= KW_DT_NUM_IRQS
#define KW_ARCH_NUM_IRQS (KW_DT_IPI_IRQ + 1)
#else
#define KW_ARCH_NUM_IRQS KW_DT_NUM_IRQS
#endif

#ifndef __ASSEMBLER__
#include <stdint.h>
struct kw_thread;
struct kw_fault_info;
typedef uint32_t kw_key_t;              /* previous interrupt-mask state; opaque */
#ifndef kw_barrier
#define kw_barrier() __asm__ volatile("" : : : "memory")       /* for the compiler only */
#endif
#endif

/* arch/<arch>/include: the inline half of the contract and the constants KW_ARCH_STACK_ALIGN,
 * KW_ARCH_STACK_MIN_WORDS, KW_ARCH_CACHE_LINE, KW_ARCH_BUSY_CYCLES_MIN. */
#include "kw_arch_cpu.h"

#ifndef __ASSEMBLER__
#include "kw/linker.h"                  /* KW_ARCH_SHARED_DATA, KW_NOINIT, KW_USED */

#ifndef KW_ARCH_POLL
#define KW_ARCH_POLL() ((void)0)        /* simulation: preemption point of paths that never mask */
#endif

/* ---- implemented by every architecture ---------------------------------------------------------- */
void     kw_arch_idle(void);
void     kw_arch_busy_wait(uint32_t us);
uint64_t kw_arch_time_us(void);
void    *kw_arch_stack_init(struct kw_thread *t, void *stack_top);
void     kw_arch_start(struct kw_thread *idle) __attribute__((noreturn));
#if KW_CFG_NUM_CORES > 1
uint32_t kw_arch_start_secondaries(void);
#else
static inline uint32_t kw_arch_start_secondaries(void) { return 1u; }
#endif

int      kw_arch_irq_enable(uint32_t line, uint32_t prio);
void     kw_arch_irq_disable(uint32_t line);
void     kw_arch_irq_sync(uint32_t line);

int      kw_arch_fault_data_addr(const struct kw_fault_info *f, uint32_t *addr);

#if KW_CFG_ATOMIC_SELFTEST
void     kw_arch_atomic_selftest(uint32_t my_bit);      /* arch/common */
#endif

/* ---- implemented by soc/<soc>/soc_*.c, one per file (the inline hooks are in kw_soc.h) ---------- */
void     kw_soc_early_init(void);       /* core 0, before main(); weak, empty */
void     kw_soc_core_release(uint32_t core);    /* take a core out of reset; weak, empty */
void     kw_soc_vector_remap(const void *table);        /* KW_VECTOR_REMAP only */

/* ---- used by the architecture ------------------------------------------------------------------- */
void *kw_sched_swap(void *sp);          /* switch handler only */
void  kw_thread_trampoline(struct kw_thread *t);
void  kw_idle_loop(void);
void  kw_tick_isr(void);
void  kw_ipi_isr(void);
void  kw_alarm_isr(void);
void  kw_irq_dispatch(uint32_t line);   /* drivers/core; weak default: mask the line */
void  kw_kernel_start(void);
void  kw_fatal_hook(int code, struct kw_thread *thread);
#endif /* !__ASSEMBLER__ */
#endif /* KW_ARCH_H */
```

`kw/drv_arch.h` (devicetree area) repeats four of these prototypes for drivers.

### 3.2 `arch/arm/include/kw_arch_cpu.h`

```c
/* kw-rtos: Arm Cortex-M (ARMv6-M, ARMv7-M, ARMv7E-M) half of kw/kw_arch.h, which includes it. */
#ifndef KW_ARCH_CPU_H
#define KW_ARCH_CPU_H

#ifndef KW_MODULE_BUILD                 /* a module sees the CPU, not the SoC */
#include <kw_soc.h>
#endif

#if defined(__ARM_ARCH_6M__)
#define KW_ARM_V6M 1
#define KW_ARM_PRIO_BITS 2
#elif defined(__ARM_ARCH_7M__) || defined(__ARM_ARCH_7EM__)
#define KW_ARM_V6M 0
#define KW_ARM_PRIO_BITS KW_DT_IRQ_PRIO_BITS
#else
#error "arch/arm supports ARMv6-M, ARMv7-M and ARMv7E-M"
#endif
/* No compiler macro tells a Cortex-M7 from a Cortex-M4. */
#if defined(__ARM_ARCH_7EM__) && KW_CPU_KIND != KW_CPU_KIND_CM4 && KW_CPU_KIND != KW_CPU_KIND_CM4F
#define KW_ARM_M7 1
#else
#define KW_ARM_M7 0
#endif

#ifndef KW_MODULE_BUILD
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE && KW_CFG_NUM_CORES > 1 && !defined(KW_SOC_HAS_GLOBAL_MONITOR)
#error "KW_ATOMIC_NATIVE on several cores needs a global exclusive monitor (KW_SOC_HAS_GLOBAL_MONITOR in kw_soc.h)"
#endif
#if !KW_CFG_SMP_BARRIER && KW_ARM_M7
#error "KW_CFG_SMP_BARRIER=0 is for Cortex-M0, M0+, M3 and M4"
#endif
#if KW_CFG_TICKLESS && !defined(KW_SOC_HAS_SHARED_COUNTER)
#error "KW_CFG_TICKLESS=1 needs a free-running counter that all cores share (KW_SOC_HAS_SHARED_COUNTER in kw_soc.h)"
#endif
#if KW_CFG_NUM_CORES > 1 && defined(KW_SOC_CORE_ID_FROM_MSP) && (KW_CFG_HANDLER_STACK_SIZE & (KW_CFG_HANDLER_STACK_SIZE - 1))
#error "KW_SOC_CORE_ID_FROM_MSP: KW_CFG_HANDLER_STACK_SIZE must be a power of two"
#endif
#if KW_CFG_MPU_STACK_GUARD && (KW_CPU_KIND == KW_CPU_KIND_CM0 || !defined(KW_SOC_HAS_MPU))
#error "KW_CFG_MPU_STACK_GUARD=1 needs an MPU: a Cortex-M0 has none, elsewhere it is optional (KW_SOC_HAS_MPU in kw_soc.h)"
#endif
#endif /* !KW_MODULE_BUILD */

#define KW_ARCH_STACK_ALIGN      8
#if KW_CFG_FPU
#define KW_ARCH_STACK_MIN_WORDS  72
#else
#define KW_ARCH_STACK_MIN_WORDS  32
#endif
#if KW_CFG_ARM_DCACHE
#define KW_ARCH_CACHE_LINE       32
#else
#define KW_ARCH_CACHE_LINE       0      /* no data cache in use */
#endif
#if KW_ARM_M7
#define KW_ARCH_BUSY_CYCLES_MIN  3      /* lower bound of one turn of kw_arch_busy_wait() */
#else
#define KW_ARCH_BUSY_CYCLES_MIN  8
#endif

#if defined(__ASSEMBLER__) && defined(__ARM_PCS_VFP)
    .eabi_attribute 28, 1       /* Tag_ABI_VFP_args: the build checks the float ABI of every object */
#endif

#ifndef __ASSEMBLER__
/* Not static (13:25): the KW_THIN functions of kw/kw.h and kw/kw_atomic.h have external linkage and use these, and C11 6.7.4p3
 * forbids them a static function (GCC stops). always_inline: no copy of the body exists that a linker could miss. */
#define KW_ARM_INLINE inline __attribute__((always_inline))

#if KW_CFG_KERNEL_IRQ_PRIO              /* BASEPRI: 0 masks nothing, a larger value masks less */
#define KW_ARCH_KEY_UNMASKED(key) ((key) == 0u || (key) > (uint32_t)KW_CFG_KERNEL_IRQ_PRIO)
#else                                   /* PRIMASK */
#define KW_ARCH_KEY_UNMASKED(key) (((key) & 1u) == 0u)
#endif

KW_ARM_INLINE kw_key_t kw_arch_irq_save(void)
{
    uint32_t key;
#if KW_CFG_KERNEL_IRQ_PRIO              /* basepri_max: a nested save never lowers a stricter mask */
    uint32_t mask = KW_CFG_KERNEL_IRQ_PRIO;
#if KW_CFG_ARM_M7_BASEPRI_ERRATUM       /* raise it with interrupts off, then put PRIMASK back: boot code runs with PRIMASK set */
    uint32_t pm;
    __asm volatile("mrs %0, basepri\n mrs %1, primask\n cpsid i\n msr basepri_max, %2\n msr primask, %1"
                   : "=&r"(key), "=&r"(pm) : "r"(mask) : "memory");
#else
    __asm volatile("mrs %0, basepri\n msr basepri_max, %1" : "=&r"(key) : "r"(mask) : "memory");
#endif
#else
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(key) : : "memory");
#endif
    return key;
}

/* isb: a pended switch (PendSV) is taken before the caller's next instruction. */
KW_ARM_INLINE void kw_arch_irq_restore(kw_key_t key)
{
#if KW_CFG_KERNEL_IRQ_PRIO
    __asm volatile("msr basepri, %0\n isb" : : "r"(key) : "memory");
#else
    __asm volatile("msr primask, %0\n isb" : : "r"(key) : "memory");
#endif
}

/* One stack for handlers per core, block 0 at the lowest address. Boot code of a core runs on its
 * block as well, so MSP never leaves it. */
extern uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE];

#if KW_CFG_NUM_CORES == 1
#define kw_arch_core_id() 0u
#else
#ifdef KW_SOC_CORE_ID_FROM_MSP          /* no known core-number register: the block MSP is in */
KW_ARM_INLINE uint32_t kw_arm_core_id_msp(void)
{
    uint32_t msp;
    __asm volatile("mrs %0, msp" : "=r"(msp));
    return (msp - 1u - (uint32_t)(uintptr_t)kw_arch_hstack) / KW_CFG_HANDLER_STACK_SIZE;   /* a shift */
}
#define kw_arch_core_id() kw_arm_core_id_msp()
#else
#define kw_arch_core_id() kw_soc_core_id()
#endif
#define kw_arch_ipi(core) kw_soc_ipi_send(core)
#endif

KW_ARM_INLINE int kw_arch_in_isr(void)
{
    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    return ipsr != 0;
}
KW_ARM_INLINE void kw_arch_pend_switch(void)
{
    *(volatile uint32_t *)0xE000ED04u = 1u << 28;       /* ICSR.PENDSVSET */
#if KW_ARM_M7                           /* the architecture promises the effect only after DSB (then the ISB of the unmask) */
    __asm volatile("dsb sy" : : : "memory");
#endif
}
KW_ARM_INLINE void kw_arch_cpu_relax(void) { __asm volatile("nop"); }
KW_ARM_INLINE void kw_arch_mb(void) { __asm volatile("dmb sy" : : : "memory"); }
#define kw_arch_load(p)     (*(const volatile uint32_t *)(p))
#define kw_arch_store(p, v) ((void)(*(volatile uint32_t *)(p) = (v)))

#if KW_ARM_V6M                          /* no DWT: thread CPU time is not measured */
#define kw_arch_cycles_local() 0u
static inline uint64_t kw_arch_cycles_to_us(uint64_t cycles) { (void)cycles; return 0; }
#else
KW_ARM_INLINE uint32_t kw_arch_cycles_local(void) { return *(volatile uint32_t *)0xE0001004u; }
static inline uint64_t kw_arch_cycles_to_us(uint64_t cycles) { return cycles / (KW_CFG_CPU_HZ / 1000000u); }
#endif

#if KW_CFG_TICKLESS
#define kw_arch_clock_ticks()   kw_soc_clock_ticks()
#define kw_arch_alarm_set(tick) kw_soc_alarm_set(tick)
#define kw_arch_clock_skip(n)   ((void)(n))
#endif

#if KW_CFG_MPU_STACK_GUARD
void kw_arm_mpu_init(uint32_t core);
void kw_arm_mpu_guard(struct kw_thread *t);
#define KW_ARCH_SWITCH_HOOK(next) kw_arm_mpu_guard(next)
#endif

#if KW_CFG_ARM_DCACHE
void kw_arch_dcache_clean(const void *addr, uint32_t len);
void kw_arch_dcache_invalidate(void *addr, uint32_t len);
#else
static inline void kw_arch_dcache_clean(const void *addr, uint32_t len) { (void)addr; (void)len; }
static inline void kw_arch_dcache_invalidate(void *addr, uint32_t len) { (void)addr; (void)len; }
#endif
#if KW_CFG_ARM_CACHE
void kw_arm_cache_init(void);
void kw_arch_code_sync(const void *addr, uint32_t len);
#else   /* no instruction cache: only the write buffer and the prefetched instructions */
static inline void kw_arch_code_sync(const void *addr, uint32_t len)
{
    (void)addr;
    (void)len;
    __asm volatile("dsb sy\n isb" : : : "memory");
}
#endif

#ifndef kw_soc_core_init                /* SoC hook, every core at its start: register writes that an erratum needs per core */
#define kw_soc_core_init() ((void)0)
#endif

/* Between the files of arch/arm. */
extern const uint32_t kw_vectors[];
void kw_reset(void);
void kw_arch_secondary_entry(uint32_t core);
void kw_arm_cpu_init(void);
uint32_t *kw_arm_start_prepare(void);           /* returns the top of this core's idle stack */
uint32_t *kw_arm_hstack_top(void);
extern uint32_t kw_arm_istack[KW_CFG_NUM_CORES][KW_CFG_IDLE_STACK_SIZE / 4];
void kw_arm_irq_init(void);                     /* every core: the IPI line */
uint32_t kw_arm_fault(uint32_t *frame, uint32_t exc_return);
void kw_boot_exception(void);                   /* images without a kernel: weak, endless loop */
#endif /* !__ASSEMBLER__ */
#endif /* KW_ARCH_CPU_H */
```

### 3.3 Context frames (byte offsets from `t->sp`)

| CPU | Layout |
|---|---|
| Arm without FPU, 64 B, ARMv6-M = ARMv7-M | 0 r4, 4 r5, 8 r6, 12 r7, 16 r8, 20 r9, 24 r10, 28 r11, then the hardware frame: 32 r0, 36 r1, 40 r2, 44 r3, 48 r12, 52 lr, 56 pc, 60 xpsr |
| Arm, `KW_CFG_FPU=1` | 0..28 r4-r11, 32 EXC_RETURN, then ONLY IF its bit 4 is 0: 36..96 s16-s31; then the hardware frame of 8 words, or 26 words (s0-s15, fpscr, pad) when bit 4 is 0 |
| RV32I, 128 B | 0 ra, 4 t0, 8 t1, 12 t2, 16 s0, 20 s1, 24..52 a0-a7, 56..92 s2-s11, 96..108 t3-t6, 112 mepc, 116 mstatus, 120, 124 unused |

First context: all registers 0 except Arm r0 = `t`, lr = trap function, pc = `kw_thread_trampoline`, xpsr = 0x01000000, EXC_RETURN =
0xFFFFFFFD; RISC-V a0 = `t`, ra = trap function, mepc = `kw_thread_trampoline`, mstatus = 0x1880.

### 3.4 Atomic operations: `include/kw/kw_atomic.h`

```c
/* kw-rtos atomic operations on 32-bit words, between threads, interrupt handlers and cores.
 *
 * Every public kw_atomic_* operation is sequentially consistent with every other one and is a
 * compiler barrier, also in one-core builds. A word must be initialised before it is shared. A
 * spinlock word is released only by its owner.
 * Not for NMI and fault handlers, nor for handlers that the kernel mask does not block.
 *
 * Compiler atomics (__atomic_*, __sync_*, _Atomic, atomic_flag) are allowed only here and in arch/:
 * on Cortex-M0 they are calls to functions that do not exist, or silently not atomic. */
#ifndef KW_ATOMIC_H
#define KW_ATOMIC_H

#include <stdint.h>
#include "kw/kw_config.h"
#include "kw/linker.h"                  /* KW_THIN */

typedef uint32_t kw_atomic_t;

#ifndef kw_barrier
#define kw_barrier() __asm__ volatile("" : : : "memory")
#endif

/* (thin-layers) With one core the interrupt mask is the whole guard: built-in code has the three functions
 * below in place. Everywhere else, and for every module, they are ordinary functions. */
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_UP
#define KW_ATOMIC_FN KW_THIN            /* kw/linker.h; empty in a module build */
#else
#define KW_ATOMIC_FN
#endif

/* The real functions lie in arch/common/kw_atomic_emul.c. A firmware with KW_CFG_MODULES holds all three
 * whatever its backend: they are the only atomic operations a module file contains. Any context.
 *   load     returns *a
 *   rmw      *a = ((old & and_mask) ^ xor_mask) + add; returns old
 *   cas_val  stores `desired` only if *a == expect; returns the value found */
KW_ATOMIC_FN uint32_t kw_atomic_load(const kw_atomic_t *a);
KW_ATOMIC_FN uint32_t kw_atomic_rmw(kw_atomic_t *a, uint32_t and_mask, uint32_t xor_mask, uint32_t add);
KW_ATOMIC_FN uint32_t kw_atomic_cas_val(kw_atomic_t *a, uint32_t expect, uint32_t desired);

#ifndef KW_MODULE_BUILD
#include "kw/kw_arch.h"
/* Barrier that only other cores need (always a real one in the simulation). */
#if (KW_CFG_NUM_CORES > 1 && KW_CFG_SMP_BARRIER) || defined(KW_ARCH_MB_ALWAYS)
#define kw_smp_mb() kw_arch_mb()
#else
#define kw_smp_mb() kw_barrier()
#endif
#endif

#ifdef KW_MODULE_BUILD
static inline uint32_t kw_atomic_get(const kw_atomic_t *a) { return kw_atomic_load(a); }
#else
static inline uint32_t kw_atomic_get(const kw_atomic_t *a)
{
    uint32_t v;
    kw_barrier();
    v = kw_arch_load(a);
    kw_smp_mb();
    return v;
}
#endif

#if !defined(KW_MODULE_BUILD) && KW_CFG_ATOMIC_BACKEND <= KW_ATOMIC_UP
/* NATIVE, UP: a plain store cannot fall between the load and the store of another operation. */
static inline void kw_atomic_set(kw_atomic_t *a, uint32_t v)
{
    kw_smp_mb();
    kw_arch_store(a, v);
    kw_smp_mb();
}
#else
/* SWLOCK, SYNCLOCK, modules: it could, and would be lost. The store takes the guard as well. */
static inline void kw_atomic_set(kw_atomic_t *a, uint32_t v) { (void)kw_atomic_rmw(a, 0u, v, 0u); }
#endif

#if !defined(KW_MODULE_BUILD) && KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_UP     /* (thin-layers) */
KW_ATOMIC_FN uint32_t kw_atomic_load(const kw_atomic_t *a)     /* kw_atomic_get(), which is static and may not be used here */
{
    uint32_t v;
    kw_barrier();
    v = kw_arch_load(a);
    kw_smp_mb();
    return v;
}
KW_ATOMIC_FN uint32_t kw_atomic_rmw(kw_atomic_t *a, uint32_t and_mask, uint32_t xor_mask, uint32_t add)
{
    kw_key_t key = kw_arch_irq_save();
    uint32_t old = kw_arch_load(a);

    kw_arch_store(a, ((old & and_mask) ^ xor_mask) + add);
    kw_arch_irq_restore(key);
    return old;
}
KW_ATOMIC_FN uint32_t kw_atomic_cas_val(kw_atomic_t *a, uint32_t expect, uint32_t desired)
{
    kw_key_t key = kw_arch_irq_save();
    uint32_t old = kw_arch_load(a);

    if (old == expect)
        kw_arch_store(a, desired);
    kw_arch_irq_restore(key);
    return old;
}
#endif

/* xchg, add, sub, or, and, xor return the PREVIOUS value. */
#if !defined(KW_MODULE_BUILD) && KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE
static inline uint32_t kw_atomic_xchg(kw_atomic_t *a, uint32_t v) { return __atomic_exchange_n(a, v, __ATOMIC_SEQ_CST); }
static inline uint32_t kw_atomic_add(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_add(a, v, __ATOMIC_SEQ_CST); }
static inline uint32_t kw_atomic_sub(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_sub(a, v, __ATOMIC_SEQ_CST); }
static inline uint32_t kw_atomic_or(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_or(a, v, __ATOMIC_SEQ_CST); }
static inline uint32_t kw_atomic_and(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_and(a, v, __ATOMIC_SEQ_CST); }
static inline uint32_t kw_atomic_xor(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_xor(a, v, __ATOMIC_SEQ_CST); }
/* Set to new_v only if it equals old_v. Returns 1 on success. */
static inline int kw_atomic_cas(kw_atomic_t *a, uint32_t old_v, uint32_t new_v)
{
    return __atomic_compare_exchange_n(a, &old_v, new_v, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
#else
static inline uint32_t kw_atomic_xchg(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, 0u, v, 0u); }
static inline uint32_t kw_atomic_add(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, ~0u, 0u, v); }
static inline uint32_t kw_atomic_sub(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, ~0u, 0u, 0u - v); }
static inline uint32_t kw_atomic_or(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, ~v, v, 0u); }
static inline uint32_t kw_atomic_and(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, v, 0u, 0u); }
static inline uint32_t kw_atomic_xor(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, ~0u, v, 0u); }
static inline int kw_atomic_cas(kw_atomic_t *a, uint32_t old_v, uint32_t new_v)
{
    return kw_atomic_cas_val(a, old_v, new_v) == old_v;
}
#endif
static inline uint32_t kw_atomic_inc(kw_atomic_t *a) { return kw_atomic_add(a, 1u); }
static inline uint32_t kw_atomic_dec(kw_atomic_t *a) { return kw_atomic_sub(a, 1u); }

/* Bit arrays: `a` points to enough words for the bit index. test_and_* return the previous bit. */
static inline int kw_atomic_test_bit(const kw_atomic_t *a, uint32_t bit)
{
    return (kw_atomic_get(&a[bit / 32]) >> (bit % 32)) & 1u;
}
static inline void kw_atomic_set_bit(kw_atomic_t *a, uint32_t bit)
{
    (void)kw_atomic_or(&a[bit / 32], 1u << (bit % 32));
}
static inline void kw_atomic_clear_bit(kw_atomic_t *a, uint32_t bit)
{
    (void)kw_atomic_and(&a[bit / 32], ~(1u << (bit % 32)));
}
static inline int kw_atomic_test_and_set_bit(kw_atomic_t *a, uint32_t bit)
{
    return (kw_atomic_or(&a[bit / 32], 1u << (bit % 32)) >> (bit % 32)) & 1u;
}
static inline int kw_atomic_test_and_clear_bit(kw_atomic_t *a, uint32_t bit)
{
    return (kw_atomic_and(&a[bit / 32], ~(1u << (bit % 32))) >> (bit % 32)) & 1u;
}

#ifndef KW_MODULE_BUILD
/* ---- kernel and architecture internal: not for drivers, subsystems or applications ------------- */

/* "tas word": 0 or 1, taken with kw_atomic_tas(), given back with kw_atomic_release(), touched by
 * nothing else. tas stores 1 only after it has read 0; that is why the release may be plain. */
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE
static inline uint32_t kw_atomic_tas(uint32_t *word)    /* returns the old value: 0 = taken */
{
    return __atomic_exchange_n(word, 1u, __ATOMIC_SEQ_CST);
}
#else
uint32_t kw_atomic_tas(uint32_t *word);
#endif
static inline void kw_atomic_release(uint32_t *word)
{
    kw_smp_mb();
    kw_arch_store(word, 0u);
}

/* Lock words between cores. The caller has interrupts masked. One core: the mask is the lock. */
#if KW_CFG_NUM_CORES > 1
void kw_spin_acquire(uint32_t *word);
#define kw_spin_try(word)     (kw_atomic_tas(word) == 0u)
#define kw_spin_release(word) kw_atomic_release(word)
#else
#define kw_spin_acquire(word) ((void)(word))
#define kw_spin_try(word)     ((void)(word), 1)
#define kw_spin_release(word) ((void)(word))
#endif
#endif /* !KW_MODULE_BUILD */

#endif /* KW_ATOMIC_H */
```

| Operation | NATIVE | UP | SWLOCK, SYNCLOCK | modules |
|---|---|---|---|---|
| get | load, `kw_smp_mb()` | load between compiler barriers | load, `kw_smp_mb()` | `kw_atomic_load()` |
| set | store between barriers | store between compiler barriers | through the guard | `kw_atomic_rmw()` |
| read-modify-write, cas | compiler builtin | interrupts masked, in place (thin-layers) | interrupts masked + guard | `kw_atomic_rmw()`, `kw_atomic_cas_val()` |
| blocking | no | no | spins for the guard, bounded with TURN | as the firmware |

All are linearizable with respect to each other and usable in every context that the kernel mask covers.

### 3.5 SoC hooks

`soc/<soc>/kw_soc.h` is included as `<kw_soc.h>` by assembly too: C parts stand inside `#ifndef __ASSEMBLER__`, numbers have no
suffix, the include guard holds the SoC's name. Hooks are macros, or inline functions behind a macro, so that a derived SoC can
`#undef` one (4.14). In sets without a devicetree the header must still compile.

| Hook | When | Contract |
|---|---|---|
| `kw_soc_core_id()`, or `#define KW_SOC_CORE_ID_FROM_MSP 1` | Arm, several cores | number of the calling core, `uint32_t` |
| `kw_soc_ipi_send(core)`, `kw_soc_ipi_ack()` | Arm, several cores | latch the IPI line of `core`; I: acknowledge the caller's line (may be empty) |
| `kw_soc_synclock_try(cell, core)` | SYNCLOCK | masked; one bounded attempt; non-zero iff THIS call made `core` the owner; of simultaneous attempts exactly one succeeds |
| `kw_soc_synclock_release(cell, core)` | SYNCLOCK | masked, by the owner |
| `KW_SOC_HAS_GLOBAL_MONITOR`; `KW_SOC_HAS_MPU` | NATIVE, several Arm cores; stack guard | defined if LDREX / STREX work between cores on kernel RAM; if the core was built with an MPU |
| `KW_SOC_HAS_SHARED_COUNTER`, `kw_soc_clock_ticks()`, `kw_soc_alarm_set(tick)` | tickless on Arm | contract of `kw_arch_clock_ticks()`, `kw_arch_alarm_set()`; owner: timer area |
| `kw_soc_clock_start()` | optional macro; a counter that has to be started, or a tick that is no CPU timer | called once by `kw_kernel_start()` on core 0, masked, before any core schedules (4.7; INT-02) |
| `KW_SOC_ERRATUM_<NAME>` | known errata | 0, 1, or an expression; tested with `if ()` in `soc/` and `arch/` only |
| `kw_soc_core_init()` | optional macro; default: nothing | every core at its start, masked, before its first interrupt (Arm: `kw_arm_start_prepare()`, RISC-V: `kw_arch_start()`): register writes that an erratum needs on every core |
| `KW_SOC_CLINT_MSIP_BASE`, `_MTIMECMP_BASE`, `_MTIME_ADDR`, `KW_SOC_MTIME_PER_TICK`, `_TICK_SHIFT`, `KW_SOC_PLIC_BASE`, `KW_SOC_MTVEC_ALIGN`, `kw_soc_hart_index(core)`, `kw_soc_plic_context(core)` | RISC-V | `soc/kwref_rv32/kw_soc.h`, all values TEMPORARY |
| `kw_soc_core_id_asm rd, rtmp` in `kw_soc_asm.inc` | several CPUs | assembler macro: number of the calling core before a stack exists; changes `rd`, `rtmp` only |
| `void kw_soc_early_init(void)` | `soc_*.c`; weak, empty | core 0, before `main()`, `.data` and `.bss` ready: may read the silicon revision and set the word that errata expressions test |
| `void kw_soc_core_release(uint32_t core)` | same | take `core` out of reset |
| `void kw_soc_vector_remap(const void *table)` | `KW_VECTOR_REMAP` | make `table` visible at address 0 (stub: register unknown) |

`soc/kwref_arm/kw_soc.h`:

```c
/* TEMPORARY template SoC of the Arm reference boards. There is no chip behind it: every address and
 * number is a PLACEHOLDER. Included as <kw_soc.h>, from assembly too.
 *
 * Every hook is a macro (or an inline function behind a macro), so that the kw_soc.h of a derived SoC,
 * which starts with #include <kwref_arm/kw_soc.h>, can #undef it and define its own. */
#ifndef KW_SOC_KWREF_ARM_H
#define KW_SOC_KWREF_ARM_H

/* The block of the devicetree node labelled "ipi". A derived chip that moves it changes its .dtsi only. */
#ifdef KW_DT_IPI_REG_BASE
#define KW_SOC_CTRL_BASE          KW_DT_IPI_REG_BASE
#else
#define KW_SOC_CTRL_BASE          0x40000000    /* compile-only sets have no devicetree: any number */
#endif
/* TEMPORARY, all six: invented registers. */
#define KW_SOC_CORE_ID_ADDR       (KW_SOC_CTRL_BASE + 0x00)     /* number of the reading core */
#define KW_SOC_IPI_SET_ADDR       (KW_SOC_CTRL_BASE + 0x04)     /* write 1 << core: raise its IPI line */
#define KW_SOC_IPI_CLR_ADDR       (KW_SOC_CTRL_BASE + 0x08)     /* write 1 << core: clear it */
#define KW_SOC_CORE_RUN_ADDR      (KW_SOC_CTRL_BASE + 0x0C)     /* write 1 << core: release it from reset */
#define KW_SOC_SYNCLOCK_ADDR      (KW_SOC_CTRL_BASE + 0x10)     /* lock IP: register and behaviour unknown */
#define KW_SOC_REMAP_ADDR         (KW_SOC_CTRL_BASE + 0x14)     /* address of the table to show at 0 */
/* The core-number register is read only in the reset code (kw_soc_asm.inc). C code takes the number from the
 * stack pointer; a chip with a known register undefines this and defines kw_soc_core_id(). */
#define KW_SOC_CORE_ID_FROM_MSP   1
/* KW_SOC_HAS_GLOBAL_MONITOR, KW_SOC_HAS_MPU, KW_SOC_HAS_SHARED_COUNTER: not defined, because not known. */

/* Errata: 0 here, 1 in the kw_soc.h of the silicon revision that has it, or an expression that reads a
 * word set by kw_soc_early_init() when one image serves several revisions. if (), never #if. */
#define KW_SOC_ERRATUM_IPI_CLEAR  0             /* invented: one write does not always clear an IPI */

#ifndef __ASSEMBLER__
#include <stdint.h>
#define KWREF_ARM_REG(addr) (*(volatile uint32_t *)(addr))

#define kw_soc_ipi_send(core) ((void)(KWREF_ARM_REG(KW_SOC_IPI_SET_ADDR) = 1u << (core)))
#define kw_soc_ipi_ack() do { \
        KWREF_ARM_REG(KW_SOC_IPI_CLR_ADDR) = 1u << kw_arch_core_id(); \
        if (KW_SOC_ERRATUM_IPI_CLEAR) \
            KWREF_ARM_REG(KW_SOC_IPI_CLR_ADDR) = 1u << kw_arch_core_id(); \
    } while (0)

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SYNCLOCK
#if !KW_CFG_SYNCLOCK_STUB
#error "kwref_arm: the synclock registers are unknown; KW_CFG_SYNCLOCK_STUB=1 builds a placeholder"
#endif
/* STUB: assumes that a read claims the free cell (non-zero) or fails (0) and that a write frees it. */
#define kw_soc_synclock_try(cell, core)     ((void)(cell), (void)(core), KWREF_ARM_REG(KW_SOC_SYNCLOCK_ADDR) != 0u)
#define kw_soc_synclock_release(cell, core) ((void)(cell), (void)(core), (void)(KWREF_ARM_REG(KW_SOC_SYNCLOCK_ADDR) = 0u))
#endif
#endif /* !__ASSEMBLER__ */
#endif /* KW_SOC_KWREF_ARM_H */
```

`soc/kwref_arm/kw_soc_asm.inc`:

```asm
/* TEMPORARY: the only place where a placeholder SoC reads its (invented) core-number register.
 * \rd = number of the calling core; may change \rd and \rtmp only (low registers); no stack. */
    .macro kw_soc_core_id_asm rd, rtmp
    ldr   \rtmp, =KW_SOC_CORE_ID_ADDR
    ldr   \rd, [\rtmp, #0]
    .endm
```

`soc_release.c` writes `1u << core` to `KW_SOC_CORE_RUN_ADDR`, `soc_remap.c` the table address to `KW_SOC_REMAP_ADDR`. `soc/emu_m0/kw_soc.h`
is the same with the simulator's registers and `#define kw_soc_core_id() EMU_M0_REG(KW_SOC_CORE_ID_ADDR)`.

### 3.6 `include/kw/boot_share.h`

```c
/* kw-rtos: the first bytes of data RAM, at one address and with one layout in BL0, BL1 and
 * firmware. Start code neither initialises nor clears it, except as stated. Frozen with the ROM.
 * Usable from assembly: the numbers have no suffix. */
#ifndef KW_BOOT_SHARE_H
#define KW_BOOT_SHARE_H

/* Changes whenever the layout, a constant or the protocol of the relay word or of the gates changes.
 * BL0 records the value it was built with (boot area); see design arch-locks 4.14. */
#define KW_BOOT_SHARE_VERSION 1
#define KW_BOOT_SHARE_BASE   KW_DT_DATA_RAM_BASE
#define KW_BOOT_GATE_OFFSET  48             /* gate[0] */
#define KW_BOOT_GATE_SIZE    12
#define KW_BOOT_STOP         0x53544F50     /* gate.cmd: core 0 is here, answer */
#define KW_BOOT_SEEN         0x5345454E     /* gate.ack: the core of the gate is alive and parked */
#define KW_BOOT_GO           0x474F4F4F     /* gate.cmd: jump to gate.entry */

#ifndef __ASSEMBLER__
#include <stddef.h>
#include <stdint.h>
struct kw_boot_gate {                       /* 12 bytes */
    volatile uint32_t cmd;                  /* +0 written by core 0: KW_BOOT_STOP, KW_BOOT_GO */
    volatile uint32_t ack;                  /* +4 written by the gate's core: KW_BOOT_SEEN; cleared by core 0 */
    void (*volatile entry)(uint32_t core);  /* +8 valid while cmd == KW_BOOT_GO */
};
struct kw_boot_share {
    volatile uint32_t vectors;              /*  0: relay word of CPUs without VTOR: 0 = BL0 handles
                                             *     exceptions itself, else address of the running
                                             *     image's vector table */
    uint32_t info[8];                       /*  4: struct kw_boot_info (boot area) */
    uint32_t req[3];                        /* 36: struct kw_boot_req (boot area) */
#if defined(KW_DT_NUM_CPUS) && KW_DT_NUM_CPUS > 1
    struct kw_boot_gate gate[KW_DT_NUM_CPUS - 1];   /* 48: core c (1..) uses gate[c - 1] */
#endif
};
#define KW_BOOT_SHARE ((struct kw_boot_share *)KW_BOOT_SHARE_BASE)
#if defined(KW_DT_NUM_CPUS) && KW_DT_NUM_CPUS > 1
_Static_assert(offsetof(struct kw_boot_share, gate) == KW_BOOT_GATE_OFFSET &&
               sizeof(struct kw_boot_gate) == KW_BOOT_GATE_SIZE, "boot share layout");
#endif
#endif
#endif /* KW_BOOT_SHARE_H */
```

Size 48 for one CPU, else 48 + 12 x (`KW_DT_NUM_CPUS` - 1) rounded up to 8. BL0 and BL1 never write a gate. The header compiles in sets that
have no `KW_DT_NUM_CPUS` (host sets without a board file). The boot area keeps the version at a place of `info[]` that never moves (section 8). A firmware that runs
with the data cache on (one-core Cortex-M7) and leaves a request in `req[]` for the next boot calls `kw_arch_dcache_clean()` on the block before the reset: else the request stays in the cache and is lost.

### 3.7 Interrupt lines

`KW_ARCH_NUM_IRQS` = max(`KW_DT_NUM_IRQS`, `KW_DT_IPI_IRQ` + 1 with several cores). Arm: line n = exception 16 + n; RISC-V: line = PLIC
source id, no IPI line. The entry calls `void kw_irq_dispatch(uint32_t line)` of the driver core in handler context; a weak default
masks the line, so an image without the driver core links. The IPI line (`KW_DT_IPI_IRQ`, `KW_DT_IPI_IRQ_PRIO`) belongs to the
architecture, which enables it on every core. Lines of other hardware without a driver (`KW_DT_NUM_HW_IRQS` > 0) take the same way: SoC code enables
them with `kw_arch_irq_enable()`, the driver core asks `int kw_soc_irq(uint32_t line)`. Priorities are devicetree levels; the
architecture converts: ARMv7-M `prio << (8 - KW_DT_IRQ_PRIO_BITS)`, ARMv6-M `prio << 6`, PLIC `KW_DT_IRQ_PRIO_LEVELS - prio`.

### 3.8 Simulation: `arch/sim/include/`

`arch/sim/include/kw_arch_cpu.h`:

```c
/* kw-rtos: host simulation (POSIX threads) half of kw/kw_arch.h, which includes it.
 *
 * Every kw thread is a host thread; a "core" is a slot that lets exactly one of them run. The kernel
 * runs unmodified and truly in parallel, so races between cores are exercised.
 * Differences from hardware: a pended switch or interrupt is taken where the running thread unmasks
 * (at its next kernel call), not at any instruction; a handler excludes the MASKED sections of the
 * thread on its core, but not its unmasked code, which goes on in parallel. */
#ifndef KW_ARCH_CPU_H
#define KW_ARCH_CPU_H

#include <stddef.h>
#define KW_ARCH_STACK_ALIGN      4
#define KW_ARCH_STACK_MIN_WORDS  32
#define KW_ARCH_CACHE_LINE       0
#define KW_ARCH_BUSY_CYCLES_MIN  1
#define KW_ARCH_KEY_UNMASKED(key) ((key) == 0u)

kw_key_t kw_arch_irq_save(void);
void     kw_arch_irq_restore(kw_key_t key);
#if KW_CFG_NUM_CORES == 1
#define kw_arch_core_id() 0u
#else
uint32_t kw_sim_core(void);
#define kw_arch_core_id() kw_sim_core()
void     kw_arch_ipi(uint32_t core);
#endif
int      kw_arch_in_isr(void);
void     kw_arch_pend_switch(void);
void     kw_arch_cpu_relax(void);
uint32_t kw_arch_cycles_local(void);            /* host microseconds */
static inline uint64_t kw_arch_cycles_to_us(uint64_t cycles) { return cycles; }
#define KW_ARCH_POLL() kw_arch_irq_restore(kw_arch_irq_save())

/* A plain access of the target is a relaxed one here, so a missing kw_smp_mb() can be seen on a
 * weakly ordered host. The barrier is real with one core too: a handler is another host thread. */
#define kw_arch_load(p)     __atomic_load_n((p), __ATOMIC_RELAXED)
#define kw_arch_store(p, v) __atomic_store_n((p), (v), __ATOMIC_RELAXED)
#ifdef KW_SIM_NO_BARRIER                        /* negative control of the test suite */
#define kw_arch_mb() kw_barrier()
#else
#define kw_arch_mb() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif
#define KW_ARCH_MB_ALWAYS 1

static inline void kw_arch_dcache_clean(const void *addr, uint32_t len) { (void)addr; (void)len; }
static inline void kw_arch_dcache_invalidate(void *addr, uint32_t len) { (void)addr; (void)len; }
void kw_arch_code_sync(const void *addr, uint32_t len);          /* weak, empty: a loader test may watch it */

/* Tickless: a virtual clock shared by all simulated cores. */
uint64_t kw_arch_clock_ticks(void);
void     kw_arch_alarm_set(uint64_t tick);
void     kw_arch_clock_skip(uint32_t ticks);

#include <kw_soc.h>
#endif /* KW_ARCH_CPU_H */
```

`arch/sim/include/kw_sim.h`:

```c
/* kw-rtos host simulation: control of the simulated chip, for tests and models only. */
#ifndef KW_SIM_H
#define KW_SIM_H
#include <stdint.h>

/* Launch `ncores` host threads that each call kw_kernel_start(); returns when all are online. */
void kw_sim_boot(uint32_t ncores);
/* Deliver one tick interrupt to every core that takes ticks. */
void kw_sim_tick(void);
/* Start a host thread that calls kw_sim_tick() every `usec` microseconds. */
void kw_sim_start_ticker(uint32_t usec);
/* Run fn(arg) as an interrupt handler of `core`, on the calling host thread. Waits while that core
 * has interrupts masked or runs another handler, and keeps its thread out of masked sections while
 * fn runs. fn has returned when this returns. The caller must not have interrupts masked for
 * another core (aborts). */
void kw_sim_isr(uint32_t core, void (*fn)(void *), void *arg);

/* The lock cell of <kw_soc.h>. Aborts when a core takes it twice or releases what it does not own. */
int  kw_sim_synclock_try(uint32_t cell, uint32_t core);
void kw_sim_synclock_release(uint32_t cell, uint32_t core);

void kw_sim_die(const char *why) __attribute__((noreturn));
#endif
```

Defined by `kw_sim_bus.c` (devicetree area), not here: `kw_arch_irq_enable`, `_disable`, `_sync`, `kw_arch_busy_wait`,
`kw_sim_irq_raise`, `kw_sim_irq_next`, `kw_sim_time_advance`, `kw_sim_bus_set_irq_poll`. Weak here: `kw_irq_dispatch`, and `kw_arch_code_sync`, which the
loader's test replaces. What the port promises the bus: it calls `kw_sim_irq_next()` in interrupt context on the interrupt core, always
until it returns -1, wherever that core unmasks, at its tick and in idle; one `kw_sim_time_advance(1000000 / KW_CFG_TICK_HZ)` per tick;
it registers its poll function at every tick, so that `kw_sim_bus_reset()` may forget it. `kw_sim_irq_next()` runs no handler.

### 3.9 Fault record: `include/kw/kw_fault.h`

Arm and the simulation keep today's `kw_fault_info_t` (ARMv6-M: `cfsr = hfsr = mmfar = bfar = 0`, `frame_valid` from a range test of the frame
address) and add `char name[KW_THREAD_NAME_LEN]` at the end (68 -> 84 B): `thread` in `kw_last_fault` may point into released memory later. RISC-V, selected by `#if defined(__riscv)`:

`include/kw/kw_fault.h`, part:

```c
#if defined(__riscv)
typedef struct kw_fault_info {
    uint32_t ra, a[8], pc;      /* at the fault */
    uint32_t sp;                /* stack pointer before the trap */
    uint32_t mcause, mtval, mstatus;
    kw_thread_t *thread;        /* thread that was running, NULL in early boot */
    uint8_t vector;             /* low 8 bits of mcause */
    uint8_t core;
    uint8_t frame_valid;        /* always 1: the trap entry does not check sp (design 4.8) */
    uint8_t from_thread;        /* 1: thread code, 0: an interrupt handler */
    uint8_t stack_overflow;     /* the thread ran out of stack */
    uint8_t recoverable;        /* killing the thread is possible */
    char name[KW_THREAD_NAME_LEN];  /* copy of the thread's name: `thread` may be gone later */
} kw_fault_info_t;
```

`kernel/kw_fault.c` uses only `pc`, `sp`, the members from `thread` on, fills `name` and `kw_arch_fault_data_addr()`; `kw_fault_reason()` and
`kw_fault_print()` move to the architecture. `kw_fatal_hook()` codes: 1 stack overflow, 2 kernel misuse, 3 heap block freed twice, 4 CPU
fault, 5 the chip lacks what the image was built for (atomic operations between cores, an MPU, the core that takes the ticks or the device interrupts). The hook runs on the failing core, perhaps with the kernel lock held, and must
not call the kernel; the other cores then spin masked, and the hardware watchdog is the recovery.

### 3.10 Kernel headers

`include/kw/kw.h`: `#define KW_EISR (-4)` now means "blocking is not allowed here: interrupt handler, interrupts masked, or a spinlock held".
`kw_sem_t` gets `kw_spinlock_t lock;` as last member (28 -> 32 B). `kw_thread_t` gets `uint8_t abort_req; uint16_t mutexes;` in the padding behind
`sched_lock` (size unchanged). `kw_thread_info_t.name` and `kw_core_info_t.current_name` become `char [KW_THREAD_NAME_LEN]` (16; 56 -> 64 B and 32 -> 40 B on Cortex-M0): a copy, cut to fit, ""
without a name. New:

`include/kw/kw.h`, part:

```c
#if KW_CFG_MODULES
/* ---- for the module loader: clean up a memory range [lo, hi) ------------ */
/* Returns the number of threads whose control block or stack lies in the range
 * and that are not yet both dead and off their core, plus the number of other
 * threads that are inside a blocking call on an object in it: still waiting,
 * or woken (or timed out) and not yet back from the kernel's last access to
 * the object. flags bit 0: abort those of the first kind that hold no mutex,
 * contended or not; never the caller. One that runs on another core is only
 * asked to go: repeat the call every tick until it returns 0. Not seen: a
 * thread that owns a mutex or read-write lock of the range, or that calls an
 * object of the range without waiting. Thread context. */
uint32_t kw_thread_scan_range(uintptr_t lo, uintptr_t hi, uint32_t flags);
/* On return no timer whose object or callback lies in the range is armed and no
 * callback of the range runs on any core. Returns the number of timers stopped.
 * Thread context; spins while timer callbacks run on other cores. */
uint32_t kw_timer_purge_range(uintptr_t lo, uintptr_t hi);
#endif
```

**One core, built-in code (thin-layers).** The prototypes of six functions get the word `KW_THIN_UP`, and their bodies stand in the header behind the type `kw_thread_t`:

`include/kw/kw.h`, part:

```c
#include "kw/linker.h"                  /* KW_THIN */
/* One core and neither lock statistics nor lock checks: built-in code has the body of a KW_THIN_UP function
 * in place. A module sees a plain prototype on every firmware. */
#if KW_CFG_NUM_CORES == 1 && !KW_CFG_LOCK_STATS && !KW_CFG_LOCK_DEBUG
#define KW_LOCKS_IN_PLACE 1
#define KW_THIN_UP KW_THIN
#else
#define KW_LOCKS_IN_PLACE 0
#define KW_THIN_UP
#endif

KW_THIN_UP uint32_t kw_irq_lock(void);
KW_THIN_UP void kw_irq_unlock(uint32_t key);
KW_THIN_UP int kw_is_in_isr(void);
KW_THIN_UP uint32_t kw_spin_lock(kw_spinlock_t *l);
KW_THIN_UP void kw_spin_unlock(kw_spinlock_t *l, uint32_t key);
KW_THIN_UP kw_thread_t *kw_thread_self(void);

#if KW_LOCKS_IN_PLACE && !defined(KW_MODULE_BUILD)
#include "kw/kw_arch.h"
extern kw_thread_t *kw_cur_up;          /* the running thread; the kernel alone writes it */
KW_THIN_UP uint32_t kw_irq_lock(void) { return (uint32_t)kw_arch_irq_save(); }
KW_THIN_UP void kw_irq_unlock(uint32_t key) { kw_arch_irq_restore((kw_key_t)key); }
KW_THIN_UP int kw_is_in_isr(void) { return kw_arch_in_isr(); }
KW_THIN_UP uint32_t kw_spin_lock(kw_spinlock_t *l) { (void)l; return (uint32_t)kw_arch_irq_save(); }
KW_THIN_UP void kw_spin_unlock(kw_spinlock_t *l, uint32_t key) { (void)l; kw_arch_irq_restore((kw_key_t)key); }
KW_THIN_UP kw_thread_t *kw_thread_self(void) { return kw_cur_up; }     /* one aligned word: no mask needed */
#endif
```

`kernel/kw_kernel.c`, in the place of today's bodies, which stay for `!KW_LOCKS_IN_PLACE`, each followed there by its `KW_EXPORT(kernel, ...)` line:

```c
#if KW_LOCKS_IN_PLACE
kw_thread_t *kw_cur_up;                 /* kw_current() of kw_internal.h is this word on one core */
#if KW_CFG_MODULES                      /* the real copies, for modules */
KW_EXPORT_THIN(kernel, kw_irq_lock);
KW_EXPORT_THIN(kernel, kw_irq_unlock);
KW_EXPORT_THIN(kernel, kw_is_in_isr);
KW_EXPORT_THIN(kernel, kw_spin_lock);
KW_EXPORT_THIN(kernel, kw_spin_unlock);
KW_EXPORT_THIN(kernel, kw_thread_self);
#endif
#endif
```

`kw_key_t kw_arch_irq_save(void)` and `void kw_arch_irq_restore(kw_key_t key)` keep their names and types: inline in `kw_arch_cpu.h` on the targets, real functions on the host port, where this form saves
only the call layer above them. On the targets they and `kw_arch_in_isr()` lose the word `static` (3.2): with it GCC 13.3 stops in every file that includes the header ("is static but used in inline function ...
which is not static"); only a file that also holds the real copies compiles, and that was the file the design check had tried. A kernel function that only passes its arguments on is inline, an alias (`KW_EXPORT_AS`), or does not exist (`kwlint.py --thin`; thin-layers.md 7, K4).

**Ring buffer (thin-layers.md 6.1),** two functions for a consumer that hands the bytes on in place (the transmit ring of the serial class):

`include/kw/kw.h`, part:

```c
/* For the one consumer: the bytes that can be read in one piece, without taking them out. Returns their address
 * and stores their number in *len: 0 when the ring is empty, fewer than kw_ring_used() when they wrap at the end
 * of the buffer. They stay valid until kw_ring_skip(). Any context. */
const uint8_t *kw_ring_span(const kw_ring_t *r, uint32_t *len);
/* For the one consumer: take out n bytes that it has read through kw_ring_span(); n is at most the number that
 * call gave. Any context. */
void kw_ring_skip(kw_ring_t *r, uint32_t n);
```

`kernel/kw_ipc.c`, part:

```c
const uint8_t *kw_ring_span(const kw_ring_t *r, uint32_t *len)
{
    uint32_t used = kw_atomic_get_relaxed(&r->head) - r->tail;
    uint32_t off = r->tail & (r->size - 1u);

    kw_smp_mb();                        /* the index before the data behind it */
    *len = used < r->size - off ? used : r->size - off;
    return r->buf + off;
}

void kw_ring_skip(kw_ring_t *r, uint32_t n)
{
    kw_smp_mb();                        /* the data has been read before the space is free */
    kw_arch_store(&r->tail, r->tail + n);
}
```

New at the end of `kw_workq_t`, and a function:

`include/kw/kw_work.h`, part:

```c
#if KW_CFG_MODULES
    /* Kernel use: what the worker executes now (running == NULL: nothing, or it is between two items). */
    const kw_work_t *volatile item;
    kw_work_fn volatile running;
#endif
```

`include/kw/kw_work.h`, part:

```c
#if KW_CFG_MODULES
/* For the module loader: cancel queued work whose object or handler lies in
 * [lo, hi), and all work on queues that lie in it. Returns the number cancelled,
 * or -1 from the moment an item of the range leaves its queue until its handler
 * has returned: call again. Thread context, does not block. */
int kw_work_purge_range(uintptr_t lo, uintptr_t hi);
#endif
```

`kernel/kw_internal.h`: the comment that lists the port functions goes; the lock helpers become

`kernel/kw_internal.h`, part:

```c
/* True where a call must not wait: in an interrupt handler, or in a thread
 * that had interrupts masked (kw_irq_lock(), kw_spin_lock()) when it took the
 * kernel lock with `key`. */
#define kw_noblock(key) (kw_arch_in_isr() || !KW_ARCH_KEY_UNMASKED(key))
```

`kernel/kw_internal.h`, part:

```c
/* One word load without any ordering. Kernel only: the design lists every use. */
static inline uint32_t kw_atomic_get_relaxed(const uint32_t *p) { return kw_arch_load(p); }

/* ---- kernel lock: interrupts masked + global spinlock ------------------ */
kw_key_t kw_lock(void);
void kw_unlock(kw_key_t key);
#if KW_CFG_LOCK_DEBUG
extern uint32_t kw_klock_owner;         /* core + 1 of the holder, 0: free. Also in one-core builds */
#define KW_ASSERT_KLOCK() \
    do { if (kw_klock_owner != kw_arch_core_id() + 1u) kw_fatal_hook(2, NULL); } while (0)
#else
#define KW_ASSERT_KLOCK() ((void)0)
#endif
```

`kernel/kw_internal.h`, part:

```c
#define kw_raw_lock(l)   kw_spin_acquire(&(l)->locked)  /* interrupts already masked */
#define kw_raw_unlock(l) kw_spin_release(&(l)->locked)
#define kw_nwait(nwait)  kw_atomic_get_relaxed(nwait)

/* Waiter counts are written under the kernel lock only, so plain stores do. */
static inline void kw_nwait_inc(uint32_t *nwait) { KW_ASSERT_KLOCK(); kw_arch_store(nwait, *nwait + 1u); }
static inline void kw_nwait_dec(uint32_t *nwait) { KW_ASSERT_KLOCK(); kw_arch_store(nwait, *nwait - 1u); }

/* Slow path entry / exit; the kernel lock is held around both. The release of
 * the object lock is the last access of a slow path to the object. */
void kw_slow_enter(kw_spinlock_t *l, uint32_t *nwait);
void kw_slow_leave(kw_spinlock_t *l, uint32_t *nwait);
```

`kernel/kw_internal.h`, part:

```c
/* Slow path exit by blocking, after kw_wait_prepare(). Both release the object
 * lock (l may be NULL) and the kernel lock and wait.
 * kw_wait_block() comes back with the kernel lock held again (*key) and the
 * caller still counted in *nwait. The caller finishes its work on the object in
 * this hold and lowers the count in it (kw_nwait_dec(), kw_slow_leave()), or
 * blocks again.
 * kw_wait_finish() lowers the count at once and returns with no lock held: its
 * caller does not touch the object afterwards.
 * Rule that kw_thread_scan_range() relies on: from the start of a wait to the
 * last access of the call, the waiting thread is on the object's wait queue or
 * has wait_counter set, or it holds the kernel lock. */
int kw_wait_block(kw_key_t *key, kw_spinlock_t *l, uint32_t *nwait);
int kw_wait_finish(kw_key_t key, kw_spinlock_t *l, uint32_t *nwait);
```

### 3.11 `arch/riscv/include/kw_arch_cpu.h`

The complete file is in EXP (front end only). What differs in kind from Arm:

`arch/riscv/include/kw_arch_cpu.h`, part:

```c
/* Trap frame on the interrupted stack, 32 words: ra t0-t2 s0 s1 a0-a7 s2-s11 t3-t6 mepc mstatus - - */
#define KW_RV_FRAME       128
#define KW_RV_F_MEPC      112
#define KW_RV_F_MSTATUS   116
/* struct kw_rv_hart: offsets used by assembly */
#define KW_RV_H_ISTACK    0
#define KW_RV_H_SCRATCH   4
#define KW_RV_H_CORE      24
#define KW_RV_H_NEST      25
#define KW_RV_H_PEND      26
#define KW_RV_HART_SIZE   32

#ifndef __ASSEMBLER__
/* One per hart. tp points to it for the life of the hart; tp and gp are never saved or restored. */
struct kw_rv_hart {
    void    *istack_top;        /*  0 top of this hart's row of kw_arch_hstack */
    uint32_t scratch;           /*  4 target of the dummy sc.w (KW_ATOMIC_NATIVE) */
    uint64_t alarm;             /*  8 alarm this hart programmed last, mtime counts; all ones: none */
    uint64_t next_tick;         /* 16 next periodic tick, mtime counts */
    uint8_t  core;              /* 24 kernel core number */
    uint8_t  nest;              /* 25 trap nesting depth, 0 in thread code */
    uint8_t  pend;              /* 26 a switch is requested on this hart */
    uint8_t  ticking;           /* 27 the periodic tick is armed */
    uint32_t pad;
};
```

`arch/riscv/include/kw_arch_cpu.h`, part:

```c
void kw_rv_yield(void);                         /* ecall; ret */
/* There is no PendSV: a switch requested while masked is taken here, by a synchronous trap that saves
 * every register. The thread may come back on another hart. */
inline __attribute__((always_inline)) void kw_arch_irq_restore(kw_key_t key)     /* not static, as on Arm (3.2); so is kw_rv_hart() */
{
    if (key & 8u) {
        if (kw_rv_hart()->pend)
            kw_rv_yield();
        __asm__ volatile("csrsi mstatus, 8" : : : "memory");
    }
}
```

### 3.12 CMake

`arch/common/CMakeLists.txt`:

```cmake
# Code that architectures share: atomic operations made of plain accesses, the two guards, start of the
# other cores. Every firmware and host image with a kernel lists it. image.ld.in needs no rule here.
kw_component(arch_common
  SOURCES kw_atomic_emul.c kw_smp_start.c
  SOURCES_IF KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK   kw_swlock.c
  SOURCES_IF KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SYNCLOCK kw_synclock.c
  KINDS   firmware host)
```

`arch/arm/CMakeLists.txt`:

```cmake
# Cortex-M. Every file tests the CPU and the configuration itself. include/ is on the path of every set.
# arch: every image, also BL0 and BL1. No kernel: in a firmware the vector table names handlers of arch_kernel.
kw_component(arch SOURCES kw_arm_reset.S kw_arm_vectors.S kw_arm_boot.c)
kw_component(arch_kernel
  SOURCES
    kw_arm_start.S kw_arm_v6m.S kw_arm_v7m.S
    kw_arm_port.c kw_arm_irq.c kw_arm_fault.c kw_arm_fault_text.c
  SOURCES_IF KW_CFG_MPU_STACK_GUARD kw_arm_mpu.c
  SOURCES_IF KW_CFG_ARM_CACHE kw_arm_cache.c
  KINDS firmware host)
```

`arch/riscv`: `arch` = `kw_rv_reset.S kw_rv_boot.c`, `arch_kernel` = the other files. `arch/sim`, `KINDS host`: `arch` = `kw_sim_bus.c`, `arch_kernel` = `kw_arch_sim.c
../arm/kw_arm_fault_text.c`. A firmware lists `arch arch_kernel arch_common soc`; BL0 and BL1 list `arch soc`. `arch` gets no kernel headers and none of its files
includes one. In `cmake/kw_config.cmake` step F4 adds `KW_CFG_FPU=0` to `KW_KIND_PINS_bl0`.

### 3.13 Tools

Complete in `EXP/t/tests/`; each was run as written here [M].

```
python3 tests/emu/kwlockmc.py [--algo LIST] [--cores LIST] [--expect FILE] [--print]
    Explicit-state check, one shared access per step. --algo: turn,asym,turn-byte,asym-byte,literal,asym-nowait;
    default all. --cores: default 2,3,4. One line per pair, compared with FILE (default: kwlockmc.expect beside it):
      algo=<name> n=<N> states=<count> me=<0|1> df=<0|1> sf=<N digits> bb=<number|inf> ll_fixed=<k>/<N!> ll_any=<0|1>
    me mutual exclusion; df no fair cycle without an entry; sf digit i = 1: core i cannot starve; bb most entries of
    others while one core tries; ll lockstep livelock (one step of every core per tick) for k fixed orders / for an order
    chosen anew per tick. Exit status 0 iff every line is as expected, 1 otherwise, 2 usage.
python3 tests/emu/kernel/run_kernel.py <bl0.elf> <fw.elf> <cores> {lockstep,cycles,random} <seed>
    [plain|stale_go|stale_stop|late|absent] [max_steps]
    Memory map and devices: kwrun.py. Pends device line 3 every 700 steps. Exit status 0 iff the program wrote exit code
    0, the expected cores started and no handler or idle stack was used by more than 75 %.
python3 tests/emu/kernel/run_guard.py <bl0.elf> <guard.elf> <cores>    Cortex-M0+ with MPU and VTOR
python3 tests/emu/kernel/run_sat.py <bl0.elf> <sat.elf> <cores> {lockstep,cycles} [pauses] [steps]
    Exit status 0 iff no core got less than 25 % of the mean and no count was lost.
python3 tests/emu/kernel/test_conform.py <bl0.elf> <sat.elf> <cores> [steps]
    sat.elf linked with KW_DT_SHARED_RAM_BASE=0x30000000: the guard's words lie in a device region, and every access (core,
    R|W, flag|want|turn, index, value) must be the one that the model of kwlockmc.py takes next.
python3 tests/emu/kernel/run_checks.py <bl0.elf> <fw.elf> <cores> {lockstep,cycles,random} <seed> [name=value ...]
    ipi=<steps>: every IPI arrives that many steps late. line=<gap>: device line 3 is pended again and again, gap/2 to 3 gap/2
    steps apart. absent=<core>. exit=<code> or exit=any (default 0). expect=<symbol>:<value>[,...]; ":+" = not 0. steps=<max>.
    Exit status 0 iff the firmware wrote the exit code and every named variable has its value.
python3 tests/build/order_patterns.py <objdump> <object>...    the two patterns of 6.4
```

The bans on compiler atomics outside `include/kw/kw_atomic.h` and `arch/`, and on undefined `__atomic_*` / `__sync_*` symbols in target objects, are
rules of `kwcheck.py` (tree-build); this area's sources pass [M].

---

## 4. Algorithms

### 4.1 Atomic operations made of plain accesses

`arch/common/kw_guard.h`, part:

```c
#include "kw/kw_atomic.h"
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SWLOCK || KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SYNCLOCK
void kw_guard_lock(uint32_t me);        /* kw_swlock.c or kw_synclock.c */
void kw_guard_unlock(uint32_t me);
#define KW_GUARD_ME() kw_arch_core_id()
#else                                   /* one core: the interrupt mask is the guard */
#define kw_guard_lock(me)   ((void)(me))
#define kw_guard_unlock(me) ((void)(me))
#define KW_GUARD_ME() 0u
```

`arch/common/kw_atomic_emul.c`:

```c
/* kw-rtos: atomic operations made of plain loads and stores. The guard excludes the other cores,
 * the interrupt mask excludes the handlers of this core. */
#include "kw_guard.h"
#include "kw/kw_export.h"

#if KW_CFG_NUM_CORES > 1
void kw_spin_acquire(uint32_t *word)
{
    while (kw_atomic_tas(word))             /* one attempt ... */
        while (kw_arch_load(word))          /* ... then wait with plain loads */
            kw_arch_cpu_relax();
}
#endif

#if KW_CFG_ATOMIC_BACKEND != KW_ATOMIC_NATIVE

uint32_t kw_atomic_tas(uint32_t *word)
{
    kw_key_t key = kw_arch_irq_save();      /* first: the guard slot belongs to the core */
    uint32_t me = KW_GUARD_ME(), old;

    kw_guard_lock(me);
    old = kw_arch_load(word);
    if (!old)
        kw_arch_store(word, 1u);            /* stores ONLY when the word was free */
    kw_guard_unlock(me);
    kw_arch_irq_restore(key);
    return old;
}
#endif

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SWLOCK || KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SYNCLOCK   /* UP: in kw_atomic.h (thin-layers) */

uint32_t kw_atomic_rmw(kw_atomic_t *a, uint32_t and_mask, uint32_t xor_mask, uint32_t add)
{
    kw_key_t key = kw_arch_irq_save();
    uint32_t me = KW_GUARD_ME(), old;

    kw_guard_lock(me);
    old = kw_arch_load(a);
    kw_arch_store(a, ((old & and_mask) ^ xor_mask) + add);
    kw_guard_unlock(me);
    kw_arch_irq_restore(key);
    return old;
}

uint32_t kw_atomic_cas_val(kw_atomic_t *a, uint32_t expect, uint32_t desired)
{
    kw_key_t key = kw_arch_irq_save();
    uint32_t me = KW_GUARD_ME(), old;

    kw_guard_lock(me);
    old = kw_arch_load(a);
    if (old == expect)
        kw_arch_store(a, desired);
    kw_guard_unlock(me);
    kw_arch_irq_restore(key);
    return old;
}

#elif KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE && KW_CFG_MODULES     /* only modules call these two */

uint32_t kw_atomic_rmw(kw_atomic_t *a, uint32_t and_mask, uint32_t xor_mask, uint32_t add)
{
    uint32_t old = __atomic_load_n(a, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(a, &old, ((old & and_mask) ^ xor_mask) + add, 1,
                                        __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) { }
    return old;
}

uint32_t kw_atomic_cas_val(kw_atomic_t *a, uint32_t expect, uint32_t desired)
{
    (void)__atomic_compare_exchange_n(a, &expect, desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expect;
}
#endif

#if KW_CFG_MODULES                          /* export lines of the group kernel (thin-layers) */
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_UP
KW_EXPORT_THIN(kernel, kw_atomic_load);     /* this file holds the real copies of the bodies in kw_atomic.h */
KW_EXPORT_THIN(kernel, kw_atomic_rmw);
KW_EXPORT_THIN(kernel, kw_atomic_cas_val);
#else
uint32_t kw_atomic_load(const kw_atomic_t *a) { return kw_atomic_get(a); }
KW_EXPORT(kernel, kw_atomic_load);
KW_EXPORT(kernel, kw_atomic_rmw);
KW_EXPORT(kernel, kw_atomic_cas_val);
#endif
#endif
```

Invariants. The interrupt mask comes first: the guard slot belongs to the core, and a handler that found it taken by its own core would
wait for ever. The guard is a leaf: no call and no other lock inside, and its holder is never preempted. On Cortex-M0 the compiler emits nothing
but loads, stores and DMB: no `__atomic_*` symbol in any object [M].

### 4.2 Which stores may stay plain

An emulated operation is `load; compute; store`. A plain store of another core that lands between that load and that store is
overwritten and lost. Rule: **a store to a word goes through the guard unless the word is in class P1 or P2.**

- **P1: never the target of a guarded read-modify-write.** All writers are plain stores that are already serialised: a lock they all
  hold, or one writer by protocol. Readers see the value before or after a store.
- **P2: a "tas word".** Its only guarded operation is `kw_atomic_tas()`, its only plain store the 0 written by the owner of the 1. `tas`
  stores only after it has read 0, so while the word is 1 no guarded operation stores and the release cannot be overwritten; when it read
  0 there is no owner, and a late 0 changes nothing. An unconditional exchange would break this: "read 1; the owner stores 0; store
  1; return 1" leaves the word taken with no owner.

| Word | Class | Writers |
|---|---|---|
| `klock`, every `kw_spinlock_t.locked` | P2 | `kw_spin_acquire()`; `kw_spin_release()` by the holder |
| `kw_work_t.pending` | P2 | `kw_work_submit()`; the worker after it took the item, `kw_work_cancel()` after it removed it |
| `klock_next` | guard | `kw_atomic_add()` |
| `klock_serving` | P1 | the holder of the kernel lock |
| every `nwait`, `now_seq`, `kw_now`, `expire_hint` | P1 | under the kernel lock |
| ring `head`, `tail` | P1 | the one consumer, the one producer |
| `call_pending[c]` | P1 | the caller of `kw_smp_call()` sets it (holds `call_mutex`, flag is 0); core `c` clears it |
| `swl_flag[]`, `swl_want[]` / `swl_turn` | P1 | the core of the entry / the holder of the guard |
| `off_req[]`, `nactors`, `subscribers[]` | guard | `kw_atomic_*` only |

Barriers (`kw_smp_mb()`, nothing on one core) stand: before the 0 of a release; after "odd" and before "even" in `set_now()`; between the three
loads of `kw_tick_get()`; before the index store and after the index load of a ring; after `call_fn` / `call_arg` and after each flag of
`kw_smp_call()`; after the flag load and before the flag clear in `kw_ipi_isr()`. `nwait + 1` needs none: every increment is followed by a
spinlock acquire, a full barrier, before the state is looked at.

Two more traps: in the simulation the guard slot must follow the core, not the host thread (4.9: the token); flags must not lie in cached
RAM (`.kw_shared` goes to the uncached region when the SoC has one; D-cache off with several cores).

### 4.3 The software lock

`arch/common/kw_swlock.c`, part:

```c
#if KW_CFG_SWLOCK_WORD_FLAGS
/* One word per core, written only by that core. */
static volatile uint32_t swl_flag[KW_CFG_NUM_CORES] KW_ARCH_SHARED_DATA;
#define SWL_MINE(me) swl_flag[me]

static void flags_lock(uint32_t me)
{
    uint32_t j;
retry:
    swl_flag[me] = 1u;                              /* (1) */
    kw_smp_mb();                                    /* (a) my flag is visible before I look */
    for (j = 0; j < me; j++)                        /* (2) */
        if (swl_flag[j]) {                          /* a lower-numbered core contends */
            swl_flag[me] = 0u;                      /* (4) give up myself */
            while (swl_flag[j])                     /* wait for it: without this wait the lock can livelock */
                kw_arch_cpu_relax();
            goto retry;                             /* take again, re-check everything */
        }
    for (j = me + 1u; j < KW_CFG_NUM_CORES; j++)
        while (swl_flag[j])                         /* a higher-numbered core gives up */
            kw_arch_cpu_relax();
}                                                   /* (3) alone */
```

With `KW_CFG_SWLOCK_WORD_FLAGS=0` one load sees every flag; the literal protocol exists in this form only:

`arch/common/kw_swlock.c`, part:

```c
/* One byte per core in one word: one load sees every flag. Little endian, at most 4 cores. */
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "KW_CFG_SWLOCK_WORD_FLAGS=0 is written for a little-endian CPU"
#endif
static volatile union { uint32_t all; uint8_t of[4]; } swl_flag KW_ARCH_SHARED_DATA;
#define SWL_MINE(me) swl_flag.of[me]

static void flags_lock(uint32_t me)
{
    uint32_t others = ~(0xFFu << (8u * me));
#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_LITERAL
    for (;;) {
        swl_flag.of[me] = 1u;
        kw_smp_mb();
        if (!(swl_flag.all & others))
            return;
        swl_flag.of[me] = 0u;                       /* not alone: everyone gives up */
    }
#else
    uint32_t lower = (1u << (8u * me)) - 1u, s;
    for (;;) {
        swl_flag.of[me] = 1u;
        kw_smp_mb();
        while (!((s = swl_flag.all) & lower)) {
            if (!(s & others))
                return;
            kw_arch_cpu_relax();
        }
        swl_flag.of[me] = 0u;
        while (swl_flag.all & lower)
            kw_arch_cpu_relax();
    }
#endif
}
```

Around both forms stands the turn wrapper:

`arch/common/kw_swlock.c`, part:

```c
#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_TURN
#if KW_CFG_SWLOCK_WORD_FLAGS
static volatile uint32_t swl_want[KW_CFG_NUM_CORES] KW_ARCH_SHARED_DATA;
#else
static volatile uint8_t swl_want[KW_CFG_NUM_CORES] KW_ARCH_SHARED_DATA;
#endif
static volatile uint32_t swl_turn KW_ARCH_SHARED_DATA;      /* written only inside the lock */
#endif

void kw_guard_lock(uint32_t me)
{
#if KW_CFG_LOCK_DEBUG
    if (SWL_MINE(me))
        kw_fatal_hook(2, 0);                        /* recursion, or interrupts were not masked */
#endif
#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_TURN
    swl_want[me] = 1u;
    kw_smp_mb();
    for (;;) {                                      /* let the core go first whose turn it is */
        uint32_t t = swl_turn;
        if (t == me || !swl_want[t])
            break;
        kw_arch_cpu_relax();
    }
#endif
    flags_lock(me);
    kw_smp_mb();                                    /* (b) the look before the protected accesses */
}

void kw_guard_unlock(uint32_t me)
{
#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_TURN
    uint32_t t;

    kw_smp_mb();
    swl_want[me] = 0u;
    kw_smp_mb();
    t = swl_turn;
    if (!swl_want[t])                               /* that core does not want, or it was me */
        swl_turn = t + 1u == KW_CFG_NUM_CORES ? 0u : t + 1u;
#endif
    kw_smp_mb();                                    /* (c) the protected store before the release */
    SWL_MINE(me) = 0u;
}
```

**Memory.** `N` = `KW_CFG_NUM_CORES`, 1 to 32: `swl_flag[N]`, `swl_want[N]`, `swl_turn`, all words, all zero at start (`.kw_shared`, cleared by core 0
before another core runs) and never re-initialised. Real shared RAM: no bit-band alias, no TCM, not cached. A store that a barrier
has completed must be visible to the next load of every other core: a write buffer between a core and this RAM that DMB does not drain would
break the exclusion argument below (section 10, question 16).

**Exclusion, any variant and any N.** Assume cores i and k are both inside. Each entered through "last store of 1 to its own flag (W), barrier (a),
a load that showed the other's flag as 0 (R), inside until its store of 0". R_i(k) returned 0 although k is inside afterwards, so
R_i(k) < W_k; likewise R_k(i) < W_i. With W_i < R_i(k) and W_k < R_k(i): W_i < R_i(k) < W_k < R_k(i) < W_i, a contradiction. Used are only
the store-to-load order of one core, atomic word accesses, and one writer per flag. What a core does when it sees another flag
(give up, wait, turn word) cannot break it.

**Progress under every schedule, lockstep included.** Suppose cores try for ever and nobody enters. Let m be the lowest-numbered of them. Cores below m
are not trying: from some point on their flags are 0, m never gives up again and its flag stays 1. Every other trying core k > m
sees m's flag at its next look, lowers its own and stays in the wait loop. So all flags but m's become 0 and m's next look finds it
alone: m enters. Nothing here depends on timing. Without the wait loop the argument fails, and the model finds the livelock.

**Fairness.** ASYM alone: only core 0 can never be passed for ever. TURN: after it announced itself a core lets in at most N(N-1) - 1 others.
Tickets drawn under that guard make the kernel lock first come, first served, so a wait for the kernel lock is bounded by N - 1 critical
sections plus N bounded guard operations. Object spinlocks are not fair.

| Model checker, one access per step [M] | N = 2 / 3 / 4 states | exclusion | progress | who cannot starve | others that pass |
|---|---|---|---|---|---|
| `turn` (default) | 174 / 3,844 / 95,132 | yes | yes | all | 1 / 5 / 11 |
| `asym` | 17 / 197 / 2,828 | yes | yes | core 0 | no bound |
| `turn-byte` | 174 / 2,753 / 41,756 | yes | yes | all | 1 / 5 / 11 |
| `asym-byte` | 17 / 94 / 512 | yes | yes | core 0 | no bound |
| `asym-nowait` (without the wait loop) | 14 / 124 / 1,309 | yes | NO | none | - |
| `literal` | 24 / 112 / 512 | yes | NO: also in lockstep, for every fixed order | none | - |

The compiled code follows the model: 473,231 accesses of the Cortex-M0 guard to its words in 21 runs (2 to 4 cores, lockstep, cycle-accurate, 5 random
schedules) were each the access the model takes next [M].

**Cost of one lock + unlock without contention**, in accesses to the flag RAM:

| Variant | Stores | Loads | Barriers |
|---|---|---|---|
| ASYM, words / bytes | 2 | N - 1 / 1 | 3 |
| TURN around either | + 2, + 1 when the turn moves | + 3 | + 3 |

| Cortex-M0, cycle model, nobody else active [M] | `kw_atomic_add` | `kw_lock` + `kw_unlock` | `kw_spin_lock` + `unlock` | semaphore give + take |
|---|---|---|---|---|
| 1 core, UP | 32 | 19 | 19 | 133 |
| 2 cores, default | 169 | 232 | 211 | 523 |
| 4 cores, default | 205 | 267 | 252 | 595 |
| 4 cores, ASYM + word kernel lock | 155 | 201 | 197 | 489 |
| 4 cores, byte flags | 172 | 233 | 218 | 528 |
| 4 cores, SYNCLOCK | 90 | 147 | 132 | 359 |

A core that stops alone while its flag is up stops all others: cores must be reset together (section 10, question 9).

### 4.4 Locks above the guard; cross-core call

`kernel/kw_kernel.c`, part:

```c
/* ---- kernel lock and object locks -------------------------------------- */
#if KW_CFG_NUM_CORES > 1 && KW_CFG_KLOCK_FAIR
/* First come, first served: a core draws a ticket and waits for its number. */
static uint32_t klock_next KW_ARCH_SHARED_DATA;
static uint32_t klock_serving KW_ARCH_SHARED_DATA;

static void klock_acquire(void)
{
    uint32_t my = kw_atomic_add(&klock_next, 1u);
    while (kw_atomic_get_relaxed(&klock_serving) != my)
        kw_arch_cpu_relax();
    kw_smp_mb();
}

static void klock_release(void)
{
    kw_smp_mb();
    kw_arch_store(&klock_serving, klock_serving + 1u);  /* only the holder writes it */
}
#elif KW_CFG_NUM_CORES > 1
static uint32_t klock KW_ARCH_SHARED_DATA;
#define klock_acquire() kw_spin_acquire(&klock)
#define klock_release() kw_spin_release(&klock)
#else
#define klock_acquire() ((void)0)
#define klock_release() ((void)0)
#endif
#if KW_CFG_LOCK_DEBUG
uint32_t kw_klock_owner;
#endif

kw_key_t kw_lock(void)
{
    kw_key_t key = kw_arch_irq_save();
#if KW_CFG_LOCK_DEBUG
    if (kw_klock_owner == kw_arch_core_id() + 1u)
        kw_fatal_hook(2, NULL);         /* this core holds it: it would wait for itself */
#endif
    klock_acquire();
#if KW_CFG_LOCK_DEBUG
    kw_klock_owner = kw_arch_core_id() + 1u;
#endif
#if KW_CFG_LOCK_STATS
    kw_lock_stat++;
#endif
    return key;
}

/* The lock, not the interrupt mask. */
static void klock_drop(void)
{
#if KW_CFG_LOCK_DEBUG
    kw_klock_owner = 0;
#endif
    klock_release();
}

void kw_unlock(kw_key_t key)
{
    klock_drop();
    kw_arch_irq_restore(key);
}

void kw_slow_enter(kw_spinlock_t *l, uint32_t *nwait)
{
    kw_nwait_inc(nwait);
    kw_raw_lock(l);
}

void kw_slow_leave(kw_spinlock_t *l, uint32_t *nwait)
{
    kw_nwait_dec(nwait);
    kw_raw_unlock(l);           /* last: whoever gets the lock next may destroy the object */
}
```

`kw_slow_leave()` lowers `nwait` BEFORE it releases the object lock: the release is the last access to the object (defect (e)). Object locks are
`kw_raw_lock` / `kw_raw_unlock` of 3.10. Lock order: kernel lock -> object lock -> guard.

`kernel/kw_smp.c`, several cores (one core: `fn(arg)` with interrupts masked):

`kernel/kw_smp.c`, part:

```c
/* IPI interrupt entry, on the target core. */
void kw_ipi_isr(void)
{
    uint32_t core = kw_arch_core_id();

    if (kw_atomic_get_relaxed(&call_pending[core])) {
        kw_smp_mb();                    /* the flag was written after fn and arg */
        call_fn(call_arg);
        kw_smp_mb();
        kw_arch_store(&call_pending[core], 0u);
    }
    kw_arch_pend_switch();              /* a switch that finds nothing to do is harmless */
}

int kw_smp_call(uint32_t core_mask, void (*fn)(void *), void *arg)
{
    kw_key_t key;
    uint32_t self, c;
    int r;

    if (!fn)
        return KW_EINVAL;
    if (kw_arch_in_isr())
        return KW_EISR;
    r = kw_mutex_lock(&call_mutex, KW_FOREVER);
    if (r != KW_OK)
        return r;

    core_mask &= kw_cores_online();
    if (!core_mask) {
        (void)kw_mutex_unlock(&call_mutex);
        return KW_EINVAL;
    }
    call_fn = fn;
    call_arg = arg;
    kw_smp_mb();

    /* Our own core runs it directly; the others get an IPI. Interrupts are
     * masked so we cannot migrate between reading the core id and using it. */
    key = kw_arch_irq_save();
    self = kw_arch_core_id();
    for (c = 0; c < KW_CFG_NUM_CORES; c++)
        if ((core_mask & (1u << c)) && c != self) {
            kw_arch_store(&call_pending[c], 1u);
            kw_smp_mb();
            kw_arch_ipi(c);
        }
    if (core_mask & (1u << self))
        fn(arg);
    kw_arch_irq_restore(key);

    /* Wait with interrupts enabled, so this core keeps serving IPIs. */
    for (c = 0; c < KW_CFG_NUM_CORES; c++)
        while (kw_atomic_get_relaxed(&call_pending[c])) {
            kw_arch_irq_restore(kw_arch_irq_save());
            kw_arch_cpu_relax();
        }
    return kw_mutex_unlock(&call_mutex);
}
```

`call_mutex` keeps callers apart. A caller that waits keeps its interrupts on, so it serves its own IPI.

### 4.5 Synclock

`arch/common/kw_synclock.c`, part:

```c
#define GUARD_CELL 0u

void kw_guard_lock(uint32_t me)
{
    while (!kw_soc_synclock_try(GUARD_CELL, me))
        kw_arch_cpu_relax();
    kw_smp_mb();                                    /* the claim before the protected load */
}

void kw_guard_unlock(uint32_t me)
{
    kw_smp_mb();                                    /* the protected store before the release */
    kw_soc_synclock_release(GUARD_CELL, me);
}
```

The IP may answer in either way: "a read claims the free cell" (`try` = one read, non-zero = mine) or "write my id, read it back" (`try` = write
`core + 1`, read, compare). Both are modelled on the host (`KW_CFG_SIM_SYNCLOCK_STYLE` 1, 2); the model aborts when a core takes the cell
twice (a missing interrupt mask) or releases what it does not own.

### 4.6 Cortex-M: reset, vectors, switch

`arch/arm/kw_arm_reset.S`:

```asm
/* kw-rtos, Cortex-M: entry of every image and parking of the other cores. ARMv6-M instructions, used on
 * every Cortex-M. */
#include "kw/kw_arch.h"
#include "kw/boot_share.h"
#include <kw_soc_asm.inc>
    .syntax unified
    .thumb

    .section .text.kw_reset, "ax", %progbits
    .global kw_reset
    .thumb_func
kw_reset:                               @ every core, from reset or from the previous image; no stack yet
    cpsid i
#if KW_DT_NUM_CPUS > 1
    kw_soc_core_id_asm r0, r1           @ r0 = number of this core
    cmp   r0, #0
    bne   kw_arch_park
#endif
#if defined(KW_IMAGE_BL0) && KW_CFG_VECTOR_MODE == KW_VECTOR_RELAY
    movs  r0, #0                        @ no image has installed a vector table: the ROM handles
    ldr   r1, =KW_BOOT_SHARE_BASE       @ exceptions itself. Core 0 only: a core that leaves reset
    str   r0, [r1, #0]                  @ later must not wipe the word of the running image
#endif
    ldr   r0, =kw_arch_hstack + KW_CFG_HANDLER_STACK_SIZE
    mov   sp, r0                        @ core 0: top of its handler stack
    ldr   r0, =__kw_data_start
    ldr   r1, =__kw_data_end
    ldr   r2, =__kw_data_load
1:  cmp   r0, r1
    bhs   2f
    ldmia r2!, {r3}
    stmia r0!, {r3}
    b     1b
2:  ldr   r0, =__kw_bss_start
    ldr   r1, =__kw_bss_end
    bl    fill_zero
    ldr   r0, =__kw_shared_start
    ldr   r1, =__kw_shared_end
    bl    fill_zero                     @ lock words: no other core runs this image yet
#if KW_CFG_VECTOR_MODE == KW_VECTOR_VTOR
    ldr   r1, =0xE000ED08               @ VTOR belongs to the core that writes it
    ldr   r2, =kw_vectors
    str   r2, [r1, #0]
    dsb
#elif KW_CFG_VECTOR_MODE == KW_VECTOR_REMAP
    ldr   r0, =kw_vectors
    bl    kw_soc_vector_remap
#elif !defined(KW_IMAGE_BL0)
    ldr   r1, =KW_BOOT_SHARE_BASE       @ relay: the ROM forwards exceptions to this table
    ldr   r2, =kw_vectors
    str   r2, [r1, #0]
#endif
#if KW_ARCH_KERNEL && defined(__ARM_ARCH_7EM__)
    bl    kw_arm_cpu_init               @ FPU on or off before the first C code that may use it
#endif
#if KW_ARCH_KERNEL && KW_CFG_KERNEL_IRQ_PRIO
    movs  r0, #KW_CFG_KERNEL_IRQ_PRIO   @ boot context counts as masked in every build: KW_ARCH_KEY_UNMASKED()
    msr   basepri, r0                   @ looks at BASEPRI only (ARMv7-M; kw_arch_start() clears it)
#endif
    bl    kw_soc_early_init
    bl    main                          @ does not return
    b     .

    .thumb_func
fill_zero:                              @ [r0, r1) := 0, word aligned
    movs  r2, #0
1:  cmp   r0, r1
    bhs   2f
    stmia r0!, {r2}
    b     1b
2:  bx    lr

#if KW_DT_NUM_CPUS > 1
    .global kw_arch_park
    .thumb_func
kw_arch_park:                           @ r0 = core (1..). Registers only: this image may have no stack for it
    cmp   r0, #KW_DT_NUM_CPUS           @ a core the devicetree does not know stays here
    bhs   .
    subs  r1, r0, #1
    movs  r2, #KW_BOOT_GATE_SIZE
    muls  r1, r2, r1
    ldr   r2, =KW_BOOT_SHARE_BASE + KW_BOOT_GATE_OFFSET
    adds  r1, r1, r2                    @ &KW_BOOT_SHARE->gate[core - 1]
    ldr   r3, =KW_BOOT_STOP
1:  ldr   r2, [r1, #0]                  @ phase 1: see core 0 act in THIS boot
    cmp   r2, r3
    bne   1b
    ldr   r3, =KW_BOOT_GO
    ldr   r4, =KW_BOOT_SEEN
2:  str   r4, [r1, #4]                  @ phase 2: answer until released
    ldr   r2, [r1, #0]
    cmp   r2, r3
    bne   2b
    dmb                                 @ entry was written before GO
    ldr   r2, [r1, #8]
    bx    r2                            @ entry(core): r0 still holds the core
#endif
    .ltorg

    .weak kw_soc_early_init
    .thumb_func
kw_soc_early_init:
    bx    lr
```

`arch/arm/kw_arm_start.S`:

```asm
/* kw-rtos, Cortex-M: entry of a released core, and the step from boot code to the idle thread. ARMv6-M
 * instructions, used on every Cortex-M. */
#include "kw/kw_arch.h"
    .syntax unified
    .thumb

#if KW_CFG_NUM_CORES > 1
    .section .text.kw_arch_secondary_entry, "ax", %progbits
    .global kw_arch_secondary_entry
    .thumb_func
kw_arch_secondary_entry:                @ r0 = core, interrupts masked, from kw_arch_park (of any image)
    ldr   r1, =kw_arch_hstack
    adds  r2, r0, #1
    ldr   r3, =KW_CFG_HANDLER_STACK_SIZE
    muls  r2, r3, r2
    adds  r1, r1, r2
    mov   sp, r1                        @ top of this core's handler stack in THIS image
#if KW_CFG_VECTOR_MODE == KW_VECTOR_VTOR
    ldr   r1, =0xE000ED08               @ VTOR belongs to the core that writes it
    ldr   r2, =kw_vectors
    str   r2, [r1, #0]
    dsb
#endif
#if defined(__ARM_ARCH_7EM__)
    bl    kw_arm_cpu_init
#endif
#if KW_CFG_ATOMIC_SELFTEST
    movs  r0, #2
    bl    kw_arch_atomic_selftest
#endif
    bl    kw_kernel_start               @ does not return
    b     .
    .ltorg
#endif

    .section .text.kw_arch_start, "ax", %progbits
    .global kw_arch_start
    .thumb_func
kw_arch_start:                          @ interrupts masked, a switch is pended; thread mode on MSP
    bl    kw_arm_start_prepare          @ r0 = top of this core's idle stack
    msr   psp, r0
    movs  r0, #2
    msr   control, r0                   @ thread mode on PSP, privileged, no FP context
    isb
    bl    kw_arm_hstack_top             @ (on the idle stack now)
    msr   msp, r0                       @ the boot call chain is dead: handlers get the whole stack
#if !KW_ARM_V6M
    movs  r0, #0
    msr   basepri, r0
#endif
    cpsie i
    isb                                 @ the pended PendSV is taken here: the first ready thread runs
    bl    kw_idle_loop
    b     .
```

`arch/arm/kw_arm_vectors.S`:

```asm
/* kw-rtos, Cortex-M: vector table of an image, common entry of the device interrupts, and the
 * exception forwarder of the ROM for CPUs without VTOR. */
#include "kw/kw_arch.h"
#include "kw/boot_share.h"
    .syntax unified
    .thumb

    .section .kw_vectors, "a", %progbits
#if KW_ARCH_NUM_IRQS > 112
    .balign 1024
#elif KW_ARCH_NUM_IRQS > 48
    .balign 512
#else
    .balign 256                         /* VTOR: a power of two not below the size; 256 on Cortex-M0+ */
#endif
    .global kw_vectors
kw_vectors:
    .word kw_arch_hstack + KW_CFG_HANDLER_STACK_SIZE    @ stack of core 0 (other cores set their own)
    .word kw_reset
#if defined(KW_IMAGE_BL0) && KW_CFG_VECTOR_MODE == KW_VECTOR_RELAY
#if KW_ARM_V6M
    .rept 14 + 32                       @ ROM: every line an ARMv6-M controller can have, whatever chip and image come later
#else
    .rept 14 + KW_DT_IRQ_LINES
#endif
    .word kw_arm_rom_forward
    .endr
#elif !KW_ARCH_KERNEL
    .rept 14 + KW_ARCH_NUM_IRQS
    .word kw_boot_exception
    .endr
#else
    .word HardFault_Handler             @ 2 NMI: reported as a fault, never recoverable
    .word HardFault_Handler             @ 3
#if KW_ARM_V6M
    .word 0, 0, 0
#else
    .word MemManage_Handler, BusFault_Handler, UsageFault_Handler
#endif
    .word 0, 0, 0, 0
#if KW_CFG_USERSPACE
    .word kw_arm_svc                    @ 11 (isolation area)
#else
    .word HardFault_Handler
#endif
    .word HardFault_Handler, 0          @ 12 DebugMonitor, 13
    .word PendSV_Handler
#if KW_CFG_ARM_SYSTICK
    .word SysTick_Handler
#else
    .word HardFault_Handler
#endif
    .set  line, 0
    .rept KW_ARCH_NUM_IRQS              @ 16 + line
#if KW_CFG_NUM_CORES > 1
    .if line == KW_DT_IPI_IRQ
    .word kw_arm_ipi_isr
    .else
    .word kw_arm_irq_entry
    .endif
#else
    .word kw_arm_irq_entry
#endif
    .set  line, line + 1
    .endr

    .section .text.kw_arm_irq_entry, "ax", %progbits
    .thumb_func
kw_arm_irq_entry:                       @ every device line; r0-r3 are free, lr = EXC_RETURN
    mrs   r0, ipsr
    subs  r0, #16
    ldr   r1, =kw_irq_dispatch          @ void kw_irq_dispatch(uint32_t line)
    bx    r1                            @ its return is the exception return
    .ltorg
#endif

#if defined(KW_IMAGE_BL0) && KW_CFG_VECTOR_MODE == KW_VECTOR_RELAY
    .section .text.kw_arm_rom_forward, "ax", %progbits
    .thumb_func
kw_arm_rom_forward:                     @ 32 bytes, about 15 cycles; lr and r4-r11 stay untouched
    mrs   r0, ipsr
    lsls  r0, r0, #2
    ldr   r1, =KW_BOOT_SHARE_BASE
    ldr   r1, [r1, #0]                  @ vector table of the running image, 0 = none yet
    cmp   r1, #0
    beq   1f
    ldr   r0, [r1, r0]
    bx    r0
1:  ldr   r0, =kw_boot_exception
    bx    r0
    .ltorg
#endif

#if !KW_ARCH_KERNEL
    .section .text.kw_boot_exception, "ax", %progbits
    .weak kw_boot_exception             @ the boot area may replace it (report, reset)
    .thumb_func
kw_boot_exception:
    b     .
#endif
```

`arch/arm/kw_arm_v6m.S`, part:

```asm
    .section .text.PendSV_Handler, "ax", %progbits
    .global PendSV_Handler
    .thumb_func
PendSV_Handler:                 @ thread frame on PSP, low to high:
    mrs   r0, psp               @   r4 r5 r6 r7 r8 r9 r10 r11 | r0 r1 r2 r3 r12 lr pc xpsr
    subs  r0, #32               @ room for r4-r11 below the hardware frame
    stmia r0!, {r4-r7}
    mov   r4, r8
    mov   r5, r9
    mov   r6, r10
    mov   r7, r11
    stmia r0!, {r4-r7}
    subs  r0, #32               @ r0 = saved sp: the context is complete
    push  {r3, lr}              @ EXC_RETURN stays on MSP (a constant without FPU)
    bl    kw_sched_swap         @ r0 = sp of the thread to resume; only MSP is used from here on
    adds  r0, #16
    ldmia r0!, {r4-r7}          @ saved r8-r11; r0 = address of the hardware frame
    mov   r8, r4
    mov   r9, r5
    mov   r10, r6
    mov   r11, r7
    msr   psp, r0
    subs  r0, #32
    ldmia r0!, {r4-r7}          @ saved r4-r7
    pop   {r3, pc}              @ EXC_RETURN into PC in handler mode = exception return

    .section .text.HardFault_Handler, "ax", %progbits
    .global HardFault_Handler
    .thumb_func
HardFault_Handler:
    mov   r1, lr                @ EXC_RETURN
    movs  r0, #4
    tst   r0, r1                @ bit 2: 0 = frame on MSP, 1 = frame on PSP
    bne   1f
    mrs   r0, msp
    b     2f
1:  mrs   r0, psp
2:  ldr   r2, =kw_arm_fault
    blx   r2                    @ uint32_t kw_arm_fault(uint32_t *frame, uint32_t exc_return)
    bx    r0                    @ leave with the EXC_RETURN it chose
    .ltorg
```

`arch/arm/kw_arm_v7m.S`, part:

```asm
PendSV_Handler:
#if KW_CFG_FPU
    mrs      r0, psp            @ r4-r11, EXC_RETURN, [s16-s31] | hardware frame of 8 or 26 words
    tst      lr, #0x10          @ bit 4 clear: the thread has an FP context
    it       eq
    vstmdbeq r0!, {s16-s31}     @ also performs the pending lazy save of s0-s15, fpscr
    stmdb    r0!, {r4-r11, lr}  @ EXC_RETURN is part of the thread context
    bl       kw_sched_swap
    ldmia    r0!, {r4-r11, lr}
    tst      lr, #0x10
    it       eq
    vldmiaeq r0!, {s16-s31}
    msr      psp, r0
    bx       lr
#else
    mrs   r0, psp               @ r4-r11 | r0 r1 r2 r3 r12 lr pc xpsr
    stmdb r0!, {r4-r11}         @ the context is complete
    push  {r3, lr}              @ EXC_RETURN; keeps MSP 8-byte aligned
    bl    kw_sched_swap         @ r0 = sp of the thread to resume
    pop   {r3, lr}
    ldmia r0!, {r4-r11}
    msr   psp, r0
    bx    lr
#endif
```

ARMv7-M has one fault entry with four labels (HardFault, MemManage, BusFault, UsageFault): `tst lr, #4; ite eq; mrseq r0, msp; mrsne r0, psp; mov r1, lr;
bl kw_arm_fault; bx r0`.

- **Order at start.** `kw_arch_start()` runs with interrupts masked and a switch pended (by `kw_kernel_start()`). `kw_arm_start_prepare()` sets PendSV and SysTick
  to the lowest urgency before either can fire, switches fault exceptions and cycle counter on (ARMv7-M), then caches, IPI line,
  stack guard, SysTick, and returns the top of the idle stack. After `cpsie i; isb` the pended PendSV saves the idle context and
  resumes the first thread.
- **Unmask point.** `msr primask` (or `msr basepri`) followed by `isb`: a pended PendSV is taken before the next instruction of the caller. On a
  Cortex-M7 `kw_arch_pend_switch()` adds `dsb` behind its write to ICSR: the architecture promises the effect of such a write only after DSB, and
  the note that allows to leave it out covers M0, M0+, M3 and M4 only [N]. 4 B at each use. [C]
- **Boot context is masked.** `kw_reset` sets PRIMASK and nothing before `kw_arch_start()` clears it, so the PendSV that `kw_kernel_start()` pends
  cannot run while its priority is still the reset value. `kw_arch_irq_save()` must therefore never end with `cpsie i`: its form for the
  Cortex-M7 erratum reads PRIMASK and puts it back (3.2). In an image with `KW_CFG_KERNEL_IRQ_PRIO` the reset code also raises BASEPRI to that
  level, so that a key taken in boot context says "masked" and a blocking call there returns `KW_EISR` as in every other build; `kw_arch_start()`
  clears BASEPRI before it unmasks. 6 B. [C]
- **What ARMv6-M lacks:** BASEPRI, fault status registers, DWT, VTOR (M0), LDREX / STREX, IT blocks. There is only HardFault: the cause cannot be read;
  `frame_valid` comes from the frame's address.
- **MSP.** Boot code of a core runs on its handler stack; when the core becomes idle MSP returns to the top. MSP never leaves the core's
  block, which is what `KW_SOC_CORE_ID_FROM_MSP` relies on.
- **Stack for one frame** of a thread: 64 B; with an FP context 64 + 4 + 64 + 72 = 204 B.
- **Priorities.** SysTick and PendSV share the lowest urgency: they never preempt each other, and SysTick never preempts a device handler.

### 4.7 Starting the other cores

`arch/common/kw_smp_start.c`, part:

```c
/* Core 0, after kw_kernel_init(), before kw_kernel_start(). Bit c of the result: core c answered
 * and has been sent into this image. Bit 0 is always set. */
uint32_t kw_arch_start_secondaries(void)
{
    uint32_t started = 1u, c, n;

    for (c = 1; c < kw_boot_cores(); c++) {         /* kw/boot.h: never above KW_CFG_NUM_CORES (OP-01) */
        struct kw_boot_gate *g = &KW_BOOT_SHARE->gate[c - 1u];

        g->ack = 0;
        kw_arch_mb();
        g->cmd = KW_BOOT_STOP;
        kw_arch_mb();
        kw_soc_core_release(c);                     /* a core that hardware still holds in reset */
        for (n = KW_CFG_SMP_START_POLLS; n && g->ack != KW_BOOT_SEEN; n--)
            kw_arch_cpu_relax();
        if (!n)
            continue;                               /* absent or silent: it stays parked */
        g->entry = kw_arch_secondary_entry;
        kw_arch_mb();
        g->cmd = KW_BOOT_GO;
        started |= 1u << c;
#if KW_CFG_ATOMIC_SELFTEST
        kw_arch_atomic_selftest(1u);
#endif
    }
#if KW_CFG_TICK_CORE != 0 || KW_CFG_IRQ_CORE != 0
    /* Kernel time and the device interrupts each live on one core: without it the image cannot work. */
    if (~started & ((1u << KW_CFG_TICK_CORE) | (1u << KW_CFG_IRQ_CORE)))
        kw_fatal_hook(5, 0);
#endif
    return started;
}
```

Counterpart: `kw_arch_park` in 4.6. Invariants: (G1) a core jumps only after it saw STOP and later GO; (G2) core 0 writes GO only after it saw SEEN following
its own `ack = 0`; (G3) only a core in phase 2 writes SEEN. So a GO left in RAM by an earlier boot starts nobody, a SEEN left in RAM
releases nobody, a core that hardware releases late still finds STOP, and a core that never answers costs `KW_CFG_SMP_START_POLLS` polls and
is left out (`kw_cores_online()` tells). Cores must wait in ROM (BL0), not in an image whose memory is reused later (BL1).

**Order of going online.** A released core runs `kw_arch_secondary_entry()` and then `kw_kernel_start()`, which waits there until core 0 is online; core 0
goes online when `main()` calls `kw_kernel_start()` after `kw_arch_start_secondaries()` has returned. So no thread runs while core 0 is still starting cores
(the time-out for an absent core and the self-test are long), `kw_cores_online()` is 0 during the whole boot context, and the first thread finds core 0
online whichever core runs it. Without the rule the first thread ran on core 1 with cores 0x2 online and `kw_arch_irq_enable()` returned `KW_EINVAL`, in the
thread and in boot context after `kw_arch_start_secondaries()`; with it both return 0, on 3 and 4 cores, with the self-test and with an absent core [M].

**Start of a shared time base** (INT-02; bus-class R-AL-1). `kw_kernel_start()` on core 0 calls `kw_soc_clock_start()`, if `kw_soc.h` defines it and the image has `KW_CFG_TICKLESS` or `KW_CFG_TICK_FROM_SYSTIMER`, before it takes the kernel lock and marks the
core online:

```c
#if defined(kw_soc_clock_start) && (KW_CFG_TICKLESS || KW_CFG_TICK_FROM_SYSTIMER)
    if (kw_arch_core_id() == 0u)
        kw_soc_clock_start();       /* kw_soc.h maps it to kw_systimer_start() (bus-class 3.5) */
#endif
```

So the clock runs before any core schedules and before the tick of core 0 is programmed. It cannot stand in `kw_arch_start()`: core 0 is online by then and the others may read the clock. It ends in `kw_fatal_hook(5)` when `main()` has not called `kw_dev_init(0)`.

**Cores the image cannot do without.** Kernel time lives on core `KW_CFG_TICK_CORE`, the device interrupts on core `KW_CFG_IRQ_CORE`. If one of the two is
not core 0 and did not answer, `kw_arch_start_secondaries()` ends in `kw_fatal_hook(5)`: a kernel without time would hang without a word (3 cores, tick core 1
absent: no end after 30,000,000 steps before, the hook after 7,012,130 now [M]). 12 B, only in such an image.

**Self-test** (`KW_CFG_ATOMIC_SELFTEST`, default 1 for NATIVE on several cores):

`arch/common/kw_smp_start.c`, part:

```c
static int st_wait(uint32_t *word)                  /* until both cores have set their bit */
{
    uint32_t n;
    for (n = KW_CFG_SMP_START_POLLS; n && kw_atomic_get(word) != 3u; n--)
        kw_arch_cpu_relax();
    return n != 0;
}

KW_USED void kw_arch_atomic_selftest(uint32_t my_bit)       /* 1 on core 0, 2 on the core being started */
{
    uint32_t round = kw_arch_load(&st_rounds), i, d;
    int ok;

    (void)kw_atomic_or(&st_ready, my_bit);
    ok = st_wait(&st_ready);
    for (i = 0; i < 4096u; i++) {
        (void)kw_atomic_add(&st_word, 1u);
        for (d = my_bit == 2u ? i & 15u : 0u; d; d--)
            kw_arch_cpu_relax();                    /* cores in step: move through every phase */
    }
    (void)kw_atomic_or(&st_done, my_bit);
    if (my_bit == 2u) {
        while (kw_arch_load(&st_rounds) == round)   /* for ever if core 0 has found an error */
            kw_arch_cpu_relax();
        return;
    }
    if (!st_wait(&st_done) || !ok || kw_atomic_get(&st_word) != 8192u)
        kw_fatal_hook(5, 0);                        /* atomic operations do not work between cores */
    st_word = st_ready = st_done = 0;
    kw_arch_mb();
    kw_arch_store(&st_rounds, round + 1u);
}
```

Core 0 is the only judge; the started core moves through 16 phases against it, because two cores in step may otherwise never collide. Proof that it
works: with the guard's body removed, 10 of 10 runs on 2 and 4 simulated cores end in `kw_fatal_hook(5)`; with the real guard 10 of 10 pass [M].

### 4.8 RISC-V

`arch/riscv/kw_rv_trap.S`, part:

```asm
    .section .text.kw_rv_trap, "ax", @progbits
    .global kw_rv_trap
kw_rv_trap:                             # MIE = 0; on the stack of whatever was interrupted
    addi  sp, sp, -KW_RV_FRAME
    sw    t0,   4(sp)
    frame sw
    csrr  t0, mepc
    sw    t0, KW_RV_F_MEPC(sp)
    csrr  t0, mstatus
    sw    t0, KW_RV_F_MSTATUS(sp)
    mv    s0, sp                        # s0 = frame; survives the C calls
    lbu   t0, KW_RV_H_NEST(tp)
    addi  t1, t0, 1
    sb    t1, KW_RV_H_NEST(tp)
    bnez  t0, 1f                        # nested: already on the interrupt stack
    lw    sp, KW_RV_H_ISTACK(tp)
1:  csrr  a0, mcause
    mv    a1, s0
    call  kw_rv_trap_c                  # void kw_rv_trap_c(uint32_t mcause, uint32_t *frame)
    mv    a0, s0
    lbu   t0, KW_RV_H_NEST(tp)
    addi  t0, t0, -1
    bnez  t0, 3f                        # back into an interrupted handler: no switch
2:  lbu   t1, KW_RV_H_PEND(tp)          # nest stays 1: the switch runs as a handler
    beqz  t1, 3f
    sb    zero, KW_RV_H_PEND(tp)
    call  kw_sched_swap                 # a0 = frame of the thread to resume
    li    t0, 0
    j     2b                            # the scheduler may have pended a switch for this hart again
3:  sb    t0, KW_RV_H_NEST(tp)
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE
    addi  t0, tp, KW_RV_H_SCRATCH
    sc.w  t1, zero, (t0)                # drop any LR reservation of the old thread
#endif
    mv    sp, a0                        # the old stack is not used from here on
    lw    t0, KW_RV_F_MEPC(sp)
    csrw  mepc, t0
    lw    t0, KW_RV_F_MSTATUS(sp)
    csrw  mstatus, t0                   # MIE is 0 in a saved mstatus: no trap before mret
    frame lw
    lw    t0,   4(sp)
    addi  sp, sp, KW_RV_FRAME
    mret

    .global kw_rv_yield
kw_rv_yield:                            # thread context, interrupts masked, a switch is pended
    ecall
    ret
```

`frame sw` / `frame lw` stores or loads every register but `sp`, `gp`, `tp`, `t0` at the offsets of 3.3.

- `tp` points to the hart's record for the life of the hart; `gp` is never loaded. Nesting: `nest` stays 1 during `kw_sched_swap()`, so
  `kw_arch_in_isr()` is true there, as on Arm.
- **There is no PendSV.** `kw_arch_pend_switch()` sets `pend`; the outermost trap exit takes it; `kw_arch_irq_restore()` takes it with `ecall` while interrupts
  are still masked and unmasks afterwards. A self software interrupt is not used: `msip` reaches `mip` "eventually" [N]. For the same reason nothing waits for the IPI of
  another hart: `resched_core()` sets `pend` for its own hart whenever that hart needs a switch (3.1 rule 9); this also takes the thread away that a fault handler has killed.
- `mtvec` points to 32 jumps of 4 bytes with MODE = direct: a core that is vectored only works as well.
- Dispatcher `kw_rv_trap_c(mcause, frame)`: 0x80000003 software interrupt: write 0 to the own `msip`, `fence o, rw`, `kw_ipi_isr()`; 0x80000007 timer;
  0x8000000B PLIC: claim, `kw_irq_dispatch(id)`, complete, until the claim reads 0 (a line that was masked meanwhile is enabled for the
  completion: a completion for a disabled source is ignored and the line would stay silent); 11 `ecall`: mepc += 4; anything else: fault.
- Timer: per hart `alarm` and `next_tick` as 64-bit `mtime` values; `mtimecmp` is written as "low = all ones, high, low", never below both the old and
  the new value. Tickless: an idle hart stops its tick, `wfi` with interrupts masked, starts it again.
- `kw_arch_code_sync()`: `fence rw,rw`, then `fence.i` on every hart through `kw_smp_call()`. Reset, parking and gate as on Arm; `kw_arch_start()` calls `kw_soc_core_init()` first.

- **A bad `sp` is not survived.** The entry stores the frame through the interrupted `sp` before anything else. If that store faults (a stack that ran into
  memory that is not there, a destroyed `sp`), the hart traps into the same entry again, for ever, and no record is written: the watchdog is the recovery.
  Where a record exists `frame_valid` is therefore 1. The first version that is assembled and run gets the guard, which cannot be tested here: one byte of the
  hart record that is set while the frame is being stored; an entry that finds it set goes on at the top of the interrupt stack and reports a fault that is
  not recoverable, with `frame_valid` 0 (about ten instructions, six of them on the normal path). Arm needs none: its hardware reports a failed stacking as a
  fault on the handler stack.

Status: written, not assembled, not run. C files: 4 configurations pass `clang -fsyntax-only --target=riscv32-unknown-elf` with the project's warnings [M]. Trap text:
10 x 400 traps with nested traps, migration between harts and switches pended again inside the switch, NATIVE and not; two planted errors
were found [M].

### 4.9 Interrupt lines and the simulated interrupts

`arch/arm/kw_arm_irq.c`, part:

```c
static void nvic_mask(uint32_t word, uint32_t bits)     /* on the interrupt core */
{
    NVIC_ICER[word] = bits;
    kw_arm_dsb();
    kw_arm_isb();                       /* no handler of these lines starts after this */
}

static void nvic_set_prio(uint32_t line, uint32_t prio) /* line disabled, interrupts masked */
{
    uint32_t shift = 8u * (line % 4u);
    uint32_t v = NVIC_IPR[line / 4u] & ~(0xFFu << shift);
    NVIC_IPR[line / 4u] = v | (prio << (8 - KW_ARM_PRIO_BITS)) << shift;
}

static void nvic_enable(void *arg)      /* arg: line | prio << 16; on the interrupt core, masked */
{
    uint32_t v = (uint32_t)(uintptr_t)arg, line = v & 0xFFFFu;
    nvic_mask(line / 32u, 1u << (line % 32u));
    nvic_set_prio(line, v >> 16);
    NVIC_ISER[line / 32u] = 1u << (line % 32u);
}

int kw_arch_irq_enable(uint32_t line, uint32_t prio)
{
    if (line >= KW_ARCH_NUM_IRQS || prio >= (1u << KW_ARM_PRIO_BITS))
        return KW_EINVAL;
#if KW_CFG_KERNEL_IRQ_PRIO
    if ((prio << (8 - KW_ARM_PRIO_BITS)) < KW_CFG_KERNEL_IRQ_PRIO)
        return KW_EINVAL;               /* the kernel could not mask it */
#endif
#if KW_CFG_NUM_CORES > 1
    if (line == KW_DT_IPI_IRQ)
        return KW_EINVAL;
    if (kw_cores_online()) {            /* threads run: core 0 is online (kw_kernel_start()) */
#if KW_CFG_IRQ_CORE != 0
        uint32_t n;                     /* the interrupt core answered at start and is about to arrive */
        for (n = KW_CFG_SMP_START_POLLS; n && !(kw_cores_online() & (1u << KW_CFG_IRQ_CORE)); n--)
            kw_arch_cpu_relax();
#endif
        return kw_smp_call(1u << KW_CFG_IRQ_CORE, nvic_enable, (void *)(uintptr_t)(line | prio << 16));
    }
#if KW_CFG_IRQ_CORE != 0
    return KW_EINVAL;                   /* boot context runs on core 0: too early for another core */
#endif
#endif
    {
        kw_key_t key = kw_arch_irq_save();
        nvic_enable((void *)(uintptr_t)(line | prio << 16));
        kw_arch_irq_restore(key);
    }
    return KW_OK;
}
#else
int kw_arch_irq_enable(uint32_t line, uint32_t prio) { (void)line; (void)prio; return KW_EINVAL; }
```

`arch/arm/kw_arm_irq.c`, part:

```c
/* Lines that other cores want masked. The interrupt core serves them in its IPI handler. */
static uint32_t off_req[(KW_ARCH_NUM_IRQS + 31) / 32];

static void serve_off_req(void)         /* on the interrupt core, interrupts masked or in a handler */
{
    uint32_t w;
    for (w = 0; w < sizeof(off_req) / sizeof(off_req[0]); w++)
        if (kw_arch_load(&off_req[w]))
            nvic_mask(w, kw_atomic_xchg(&off_req[w], 0u));
}

void kw_arch_irq_disable(uint32_t line)
{
    kw_key_t key;

    if (line >= KW_ARCH_NUM_IRQS || line == KW_DT_IPI_IRQ)
        return;
    key = kw_arch_irq_save();
    if (kw_arch_core_id() == KW_CFG_IRQ_CORE) {
        nvic_mask(line / 32u, 1u << (line % 32u));
    } else {
        (void)kw_atomic_or(&off_req[line / 32u], 1u << (line % 32u));
        kw_arch_ipi(KW_CFG_IRQ_CORE);
    }
    kw_arch_irq_restore(key);
}

static void serve_here(void *arg) { (void)arg; serve_off_req(); }      /* the request was made before the call */

void kw_arch_irq_sync(uint32_t line)
{
    kw_key_t key = kw_arch_irq_save();
    int here = kw_arch_core_id() == KW_CFG_IRQ_CORE;

    (void)line;
    if (here)                           /* a thread runs here: no handler does */
        serve_off_req();                /* requests made on another core before this thread moved */
    kw_arch_irq_restore(key);
    if (!here && kw_cores_online())     /* the IPI cannot preempt a device handler; boot context: no line is on there */
        (void)kw_smp_call(1u << KW_CFG_IRQ_CORE, serve_here, NULL);
}

void kw_arm_irq_init(void)              /* every core, from kw_arm_start_prepare() */
{
    nvic_set_prio(KW_DT_IPI_IRQ, KW_DT_IPI_IRQ_PRIO);
    NVIC_ISER[KW_DT_IPI_IRQ / 32u] = 1u << (KW_DT_IPI_IRQ % 32u);
}

void kw_arm_ipi_isr(void);              /* vector of line KW_DT_IPI_IRQ */
KW_USED void kw_arm_ipi_isr(void)
{
    kw_soc_ipi_ack();                   /* first: a request raised from here on interrupts again */
    kw_arch_mb();
    if (kw_arch_core_id() == KW_CFG_IRQ_CORE)
        serve_off_req();
    kw_ipi_isr();
}
```

One core: disable = `nvic_mask()`, sync = nothing. **Why sync is right.** The caller has set its bit in `off_req` before it makes the cross-call, and the
function of the cross-call, `serve_here()`, masks on the interrupt core every line that `off_req` names. The IPI is the least urgent external line: its
handler runs only when no device handler is active below it, and a handler that interrupts it has ended before it goes on. So when `serve_here()` has
returned, the line is masked (`nvic_mask()` ends with DSB and ISB) and no handler of it runs, and that is what the caller waits for. It is not enough that
the IPI handler serves `off_req` at its start: a device handler can interrupt it between that look and the cross-call, and a disable + sync made in that
time was answered while the line was still on. With an empty function in the cross-call 15 to 58 handlers started after the sync in 3,000 rounds; with
`serve_here()` none in four runs [M]. On RISC-V the caller clears the enable bit of the PLIC itself and handlers do not nest, so the cross-call there carries no work.

**Boot context and the first threads.** While `kw_cores_online()` is 0 the caller is core 0 in boot context (4.7): enable acts directly (`KW_EINVAL` if
`KW_CFG_IRQ_CORE` != 0) and sync has nothing to wait for. Later enable is a cross-call to the interrupt core. If that is not core 0 it may still be on its way
into `kw_kernel_start()`: the caller polls for it, at most `KW_CFG_SMP_START_POLLS` times, and only then does the call return `KW_EINVAL` (`first.c` with
`KW_CFG_IRQ_CORE=2` on 3 cores returns 0 [M]).

**Simulation.** `irq_tok[core]` is 1 while the core is masked or runs a handler. `kw_arch_irq_save()` takes it (and waits while a handler runs), `kw_sim_isr()`
takes it for the length of a handler; a context switch hands it to the incoming thread. So a handler excludes the masked sections of the thread on
its core, and the guard slot `me` is unique. What is pending is taken where the occupying thread unmasks:

`arch/sim/kw_arch_sim.c`, part:

```c
/* The thread that occupies a core is about to unmask and holds the core's token: take what is
 * pending like the hardware would, most urgent first: device lines, IPI, context switch. */
static void take_pending(void)
{
    struct sim_ctx *me = tls_ctx;

    for (;;) {
        struct sim_ctx *next;
        uint32_t core = me->t->cpu;

        tls_isr_core = (int)core;               /* handler context, the switch handler included: the */
        if (core == KW_CFG_IRQ_CORE)            /* core number must not follow t->cpu in there */
            deliver_lines(NULL);
        if (__atomic_exchange_n(&ipi_line[core], 0, __ATOMIC_ACQ_REL))
            kw_ipi_isr();
        if (!__atomic_exchange_n(&pend[core], 0, __ATOMIC_ACQ_REL)) {
            tls_isr_core = -1;
            return;
        }
        next = (struct sim_ctx *)kw_sched_swap(me);
        tls_isr_core = -1;
        if (next != me) {
            ctx_signal(next);                   /* the core and its token are the next thread's now */
            ctx_wait(me);                       /* resumes with the token of the core it resumes on */
        }
    }
}

void kw_arch_irq_restore(kw_key_t key)
{
    if (key || tls_isr_core >= 0)
        return;                                 /* still masked: nested, or inside a handler */
    if (!tls_irq_off) {                         /* unmask while not masked: only a poll point */
        tok_acquire(kw_sim_core());
        tls_irq_off = 1;
    }
    if (tls_ctx)
        take_pending();                         /* may return on another core */
    tls_irq_off = 0;
    tok_release(kw_sim_core());
}
```

`deliver_lines()` is the loop of 3.8. `tls_isr_core` keeps the core number fixed inside `kw_sched_swap()`, where `t->cpu` changes. A raised line is only latched, so a register model may
raise it from inside a driver's access while the driver holds a spinlock on the interrupt core.

### 4.10 The six kernel defects

Confirmed in the source. "Before": today's sources under the code readers' programs and under `test_regress.c`, whose tests (c), (e) event flags and (f) hang there; "after": the final sources, 4 cores [M].

| # | Defect | Before | After |
|---|---|---|---|
| a | `kw_wait_prepare_abs()` writes BLOCKED over DEAD (`kw_kernel.c:402`): an abort from another core is undone | 42 to 58 % of aborts lost | 0 |
| b | `advance_locked()` ends with a target computed before a callback (`:559`, `:588`): time runs backwards | 1002, then 7 | 1002, then 1009 |
| c | `kw_wait_commit()` cannot switch when the caller had interrupts masked (`:421-426`) | call returns 0, thread stays BLOCKED | `KW_EISR` at once, state RUNNING, `nwait` 0 |
| d | `kw_poll()` looks a second time without the object lock (`kw_ipc.c:561-563`) | 40 of 40 polls slept through a message | 0 |
| e | `kw_sem_give()` and `kw_evt_set()` touch the object after the waiter has returned (`kw_sync.c:75-87`) | 63 to 158 (semaphore), 1,073 (event flags) writes into re-used memory in 300,000 rounds | 0 of 300,000 each: semaphore, event flags, queue, stack, message queue |
| f | `kw_sem_give()` refuses at `max` while takers are blocked (`kw_sync.c:73`) | up to 57 % of double gives refused | 0 |
| g | `resched_core()` returns at once when the flag of the own core is set (`kw_kernel.c:110`): a thread that blocks while the IPI of another core's request is still on its way pends no switch, returns from the call while BLOCKED and is switched out for ever a little later. Found by the design review; "before" = the reference tree before it, Cortex-M0, 2 cores | thread blocked for ever when the IPI arrives 220 to 260 steps late or later | 0 with 300 to 1,500 steps |
| h | every core schedules as soon as it has started, while core 0 is still in `main()`. Found by the design review | `kw_arch_irq_enable()` = `KW_EINVAL` in the first thread and in boot context | `KW_OK` |

**(a)** In `kw_wait_prepare_abs()`, before `cur->state = KW_ST_BLOCKED;`:

```c
    if (cur->state == KW_ST_DEAD) {     /* kw_thread_abort() on another core got in first */
        kw_arch_pend_switch();          /* leave at the unlock, whether or not its IPI is here */
        return;
    }
```

The clean-up of a dying waiter (`kw_poll_cancel(t)` and the `wait_counter` block) moves from `kw_thread_abort()` (`:1086-1090`) to the start of `thread_reap()`: until its
core reaps it the victim may still register poll events or set `wait_counter`; reaping happens before `kw_thread_join()` returns.

**(b)** `:588`: `set_now(target);` -> `if (target > kw_now) set_now(target);`. The larger target wins.

**(c)** `kw_wait_commit()`, before `kw_unlock(key)`:

```c
    if (!KW_ARCH_KEY_UNMASKED(key) && cur->state == KW_ST_BLOCKED)
        kw_unblock(cur, KW_EISR);   /* no switch can happen: undo the wait */
```

Calls that only wait are undone there and return `KW_EISR`: queue, stack, mutex (its give-up path takes the priority boost back), read-write lock, mailbox,
`kw_thread_join()`, `kw_thread_notify_wait()`, `kw_thread_sleep()`, `kw_thread_sleep_until()`. Loops that would try again for ever, and calls that change something before they
wait, test `kw_noblock(key)` first: semaphore, event flags, message queue, pipe, poll, heap, `kw_cond_wait()`, `kw_timer_status_sync()`, `kw_workq_flush()`. In
`kw_cond_wait()` the test comes before the mutex is released, and a failed re-lock returns without writing `m->nest`. `NULL`-returning calls return
`NULL`, `kw_pipe_read()` what it has or `KW_ETIMEOUT`.

**(d)** `kw_poll()` decides with `poll_cond_sync()`: the kernel lock is held, `nwait` is raised, the look happens under the object's own lock. A sender either sees
`nwait` or has finished before the look. The change is in the diff of `kw_ipc.c` (4.13).

**(e), (f)** `kernel/kw_sync.c`: the count is changed only under the semaphore's own lock.

`kernel/kw_sync.c`, part:

```c
/* ---- semaphore --------------------------------------------------------- */
void kw_sem_init(kw_sem_t *s, uint32_t initial, uint32_t max)
{
    kw_list_init(&s->waitq);
    kw_list_init(&s->pollq);
    s->nwait = 0;
    s->lock.locked = 0;
    s->max = max ? max : 0xFFFFFFFFu;
    s->count = initial > s->max ? s->max : initial;
}

/* Like every other object: the count changes under the semaphore's own lock,
 * and on the fast path only while nobody waits (nwait == 0). When somebody
 * does, give and take meet under the kernel lock and a token goes straight to
 * the first blocked taker. So a give is refused only when the count is at its
 * maximum and no taker is blocked. */
int kw_sem_take(kw_sem_t *s, uint32_t timeout)
{
    uint32_t skey = kw_spin_lock(&s->lock);
    kw_key_t key;

    if (!kw_nwait(&s->nwait)) {         /* no giver is handing a token over */
        int res = 1;                    /* empty: have to wait */
        if (s->count) {
            s->count--;
            res = KW_OK;
        } else if (timeout == KW_NO_WAIT) {
            res = KW_EAGAIN;
        }
        if (res <= 0) {
            kw_spin_unlock(&s->lock, skey);
            return res;
        }
    }
    kw_spin_unlock(&s->lock, skey);

    key = kw_lock();
    kw_slow_enter(&s->lock, &s->nwait);
    if (s->count) {
        s->count--;
    } else if (timeout == KW_NO_WAIT || kw_noblock(key)) {
        kw_slow_leave(&s->lock, &s->nwait);
        kw_unlock(key);
        return timeout == KW_NO_WAIT ? KW_EAGAIN : KW_EISR;
    } else {
        kw_wait_prepare(&s->waitq, timeout);
        return kw_wait_finish(key, &s->lock, &s->nwait);    /* KW_OK: a giver handed us a token */
    }
    kw_slow_leave(&s->lock, &s->nwait);
    kw_unlock(key);
    return KW_OK;
}

int kw_sem_give(kw_sem_t *s)
{
    uint32_t skey = kw_spin_lock(&s->lock);
    kw_thread_t *w;
    kw_key_t key;
    int r = KW_OK;

    if (!kw_nwait(&s->nwait)) {         /* nobody to wake */
        if (s->count < s->max)
            s->count++;
        else
            r = KW_EAGAIN;
        kw_spin_unlock(&s->lock, skey);
        return r;
    }
    kw_spin_unlock(&s->lock, skey);

    key = kw_lock();
    kw_slow_enter(&s->lock, &s->nwait);
    w = kw_waitq_first(&s->waitq);
    if (w) {
        kw_unblock(w, KW_OK);           /* the token is the taker's: count unchanged */
    } else if (s->count < s->max) {
        s->count++;
        kw_poll_notify(&s->pollq);
    } else {
        r = KW_EAGAIN;
    }
    kw_slow_leave(&s->lock, &s->nwait);
    kw_unlock(key);
    return r;
}
```

A give with waiters hands the unit over and never touches `count`, so `max` does not matter; the slow path re-tests under both locks. The release of
`s->lock` is the last access (`kw_slow_leave()`, 4.4), which also closes the defect for queues, stacks, message queues and event flags; `kw_evt_set()` reads the
result it returns before that release. So completion objects may live on the stack or in module memory.

**(g)** `resched_core()` (4.13, `@@ 107` to `@@ 113`): for another core the flag still saves a second IPI; for the own core the switch is always pended. A blocking call
relies on that switch at its unmask (`kw_wait_commit()` reads `wait_result` right behind it), and the flag may have been set by another core whose IPI has not
arrived yet: no arrival time of an IPI is assumed anywhere (3.1 rule 9). A switch that finds nothing to do is harmless. The function stays out of line
(`noinline`): the compiler would copy the shorter body into its ten callers, +118 B on one core. Cost 8 B with several cores, -8 B with one [M].

**(h)** `kw_kernel_start()` on a core other than 0 waits until core 0 is online (4.7). Cost 24 B with several cores [M].

### 4.11 Functions for the module loader

Contracts: 3.10 (sh-16). Code: diffs of `kw_kernel.c`, `kw_work.c` in 4.13. The loader calls all of them every tick until two passes in a row found nothing.

- `kw_thread_scan_range()`: one walk over all threads under the kernel lock. A dead thread that has left its core is no longer in the list. **Mutexes:** a thread counts its own in the
  critical section that makes it the owner; for a blocked thread the one that hands a mutex over does. So the count is right whenever the thread is off its core. A
  thread that runs on another core is therefore not judged by the caller: `abort_req` is set, its core is interrupted, and `kw_sched_swap()` there aborts it, or drops the request
  while the count is not 0. Control: with the test made by the caller, 5 of 5 runs of `test_scan_hot_mutex` leave a mutex locked by a dead thread [M].
- **Waiters.** A thread of somebody else is counted while a blocking call of it is at work on an object of the range: it is on a wait queue of the object (`t->waitq`), or
  registered for it in `kw_poll()` (`poll_ev`), or it has been woken, or its wait has timed out, and it is not yet back under the kernel lock (`t->wait_counter` still points
  to the waiter count of the object). The last case decides: `exit()` of a module wakes the threads that wait on its objects, and a woken thread that gets no CPU time for
  two ticks would otherwise lower the count, or look at the owner of a mutex, in memory that the loader has freed (before the review the waiter count of a freed semaphore
  became 0x5a5a5a59, and a freed mutex crashed the test [M]). Rule for every blocking call (comment in `kw_internal.h`, 3.10): **from the start of the wait to its last
  access to the object, the thread is on the wait queue, or has `wait_counter` set, or holds the kernel lock.** `kw_wait_finish()` keeps the rule for calls that return right
  after the wait. Three calls came back to the object later and were changed: the give-up work of `kw_mutex_lock()` and `kw_rwlock_write_lock()` and the loops of the pipe use
  `kw_wait_block()` and finish in the hold of the kernel lock in which the wait ends; a waiter of `kw_timer_status_sync()` gets the status from the one who wakes it
  (`timer_wake()`: expiry, `kw_timer_stop()` and so the purge; the first waiter takes the count, as before) and does not touch the timer again. Heap and `kw_poll()` kept the rule
  already. NOT seen by the scan, and the business of the module's pin count: a thread that owns a mutex or a read-write lock of the range (which includes every thread that
  comes back from `kw_cond_wait()` with a mutex of the range), and a thread that calls an object of the range without waiting on it. An example of the second kind: a thread that
  flushes a work queue of the range waits on a semaphore of its own, and its marker item is cancelled with the rest of the queue, so it would wait for ever. Cost: 16 / 12 B in the scan (one / four
  cores), 14 / 16 B for `kw_wait_block()`, -34 / -10 B in pipe, mutex and read-write lock, 14 / 8 B for the timer [M]. `test_scan_woken` holds six such waiters off their
  core: five stay counted until they have run; the block of the sixth, the timer's, is overwritten before it runs, and no word of it changes. On the tree before the
  review the test fails [M].
- `kw_timer_purge_range()`: stop the timers of the range one by one; return when no timer callback at all runs on another core. Callbacks are interrupt code and
  short, so whose they are is not recorded; one of the range may have armed its timer again, so the list is looked through once more. One core: a thread that runs proves
  that no callback does. (`kw_tick_advance()` runs callbacks on the caller's core: from a tick handler or a test, never from a thread that a purging thread may preempt.)
- `kw_work_purge_range()`: a work queue is found through its worker, the thread whose entry is `workq_main()`; there is no second list, and a queue of the range leaves with its thread.
  Matching items (on a queue of the range: all) are taken out with `kw_work_cancel()`. Then -1 if `running` or `item` lies in the range, or if `running == NULL` although the worker
  is not waiting on its queue: an item was handed to it, or it is between two items. `item` is written before `running`, with a barrier between them.
- `kw_thread_list()` copies all fields under one hold of the kernel lock. The stacks are scanned afterwards, `KW_STACK_SCAN_WORDS` (32) words per hold, and the thread is found
  again in the list under each hold: a thread that has ended is not touched, and interrupts are never masked for longer than about 500 cycles plus one walk over
  the list. One hold for a whole stack took 15,133 cycles for 4 KB, with every other core that wanted the kernel lock waiting [M]. Cost 56 / 64 B. `kw_thread_get_info()` scans
  without the lock, as before: its caller vouches for the thread.

### 4.12 Every existing atomic use and what it becomes

| Today | Was | Becomes |
|---|---|---|
| `kernel/kw_internal.h:77-79`, `:89`; `kw_kernel.c:829` | exchange loop, release store on `kw_klock` | `klock_acquire()`, `klock_release()` |
| `kw_internal.h:109-111`, `:117`; `kw_kernel.c:660-661`, `:669` | object and public spinlock | `kw_raw_lock`, `kw_raw_unlock` (P2) |
| `kw_internal.h:122`, `:128`, `:135`; `kw_kernel.c:439`, `:1088`; `kw_sync.c:431`; `kw_ipc.c:502`, `:557`; `kw_heap.c:103`, `:106`, `:114`, `:156` | load, add, sub of `nwait` | `kw_nwait`, `kw_nwait_inc`, `kw_nwait_dec` (P1) |
| `kw_kernel.c:34`, `:36`, `:756`, `:758` | `now_seq` | plain with barriers (P1) |
| `kw_kernel.c:366`, `:709` | `expire_hint` | `kw_arch_store`, `kw_atomic_get_relaxed` (P1) |
| `kw_smp.c:34`, `:42` | `ipi_pending` | gone |
| `kw_smp.c:48`, `:72`, `:83`, `:89` | `call_remaining` | `call_pending[core]` (P1) |
| `kw_sync.c:24-27`, `:47-77` | `count`, `s->nwait` | under `s->lock`, 4.10 |
| `kw_ipc.c:472` | load `count` | plain read; decided under the lock |
| `kw_ipc.c:614-615`, `:621`, `:631`, `:638`, `:648` | ring indices | `kw_atomic_get_relaxed` then `kw_smp_mb()`; `kw_smp_mb()` then `kw_arch_store` (P1) |
| `subsys/fw/kw_fw.c:59`, `:68-69` | 8-bit `ref` | under the pool's spinlock |
| `kw_fw.c:107`, `:135`, `:143`, `:158` | add, or, and, load | `kw_atomic_add`, `_or`, `_and`, `_get` |
| `kernel/kw_work.c:23`, `:52`, `:62` | `pending` | `kw_atomic_release`, `kw_atomic_tas` (P2) |

### 4.13 The kernel edits, line by line

Against the state after F2 (`tmp-judge-tree-build/final/proto/kernel`); `@@ n` = line there, `-` out, `+` in; a hunk
of `+` lines only goes behind line n. Not repeated: the lock block of 4.4, `kw_smp.c` (4.4), the semaphore (4.10), `kw_internal.h`
(3.10), the text that moves from `kw_fault.c` to `kw_arm_fault_text.c`. The result is `EXP/t/kernel`.
`[n]` behind a hunk = the work package of section 9 that makes the change; `[2, 4]` and the like: the lower package makes the part that fixes a defect, the higher one the rest.

Package 2 works on compiler atomics. Its hunks read as printed here, because it first gives `kernel/kw_internal.h` these names with the bodies of today; package 4
replaces the bodies by those of 3.10 and moves `kw_slow_enter()` and `kw_slow_leave()` into `kw_kernel.c`:

```c
static inline void kw_nwait_inc(uint32_t *nwait) { (void)__atomic_add_fetch(nwait, 1u, __ATOMIC_SEQ_CST); }
static inline void kw_nwait_dec(uint32_t *nwait) { (void)__atomic_sub_fetch(nwait, 1u, __ATOMIC_SEQ_CST); }
#define kw_noblock(key) (kw_arch_in_isr() || !KW_ARCH_KEY_UNMASKED(key))
/* and in the inline kw_slow_leave() of today: first the count, then kw_raw_unlock(l) */
```

One hunk of package 2 has another text there, because `kw_ipi_raise()` goes only with package 4:

```c
static void resched_core(uint32_t core)         /* package 2: defect (g) on the function of today */
{
    struct kw_cpu *cpu = kw_cpu_ptr(core);
    if (core == kw_arch_core_id()) {
        cpu->resched = 1;
        kw_arch_pend_switch();
    } else if (!cpu->resched) {
        cpu->resched = 1;
        kw_ipi_raise(core, KW_IPI_RESCHED);
    }
}
```

The semaphore of 4.10 uses only names that package 2 has. The hunks marked `[2, 8]` and `[4, 8]` hold one line of the lower package each (`kw_nwait_dec(nwait)`,
`kw_atomic_release(&w->pending)`).

`kernel/kw_kernel.c`:

```diff
@@ 17 [4]
-uint32_t kw_klock;
@@ 20 [8]
-static kw_list_t all_threads;
+kw_list_t kw_all_threads;
@@ 34 [4]
-    (void)__atomic_add_fetch(&now_seq, 1u, __ATOMIC_SEQ_CST);  /* odd: changing */
+    KW_ASSERT_KLOCK();
+    kw_arch_store(&now_seq, now_seq + 1u);      /* odd: changing */
+    kw_smp_mb();
@@ 36 [4]
-    (void)__atomic_add_fetch(&now_seq, 1u, __ATOMIC_SEQ_CST);
+    kw_smp_mb();
+    kw_arch_store(&now_seq, now_seq + 1u);
@@ 107 [2, 4]
-static void resched_core(uint32_t core)
+static __attribute__((noinline)) void resched_core(uint32_t core)      /* many callers: smaller out of line */
@@ 110 [2, 4]
-    if (cpu->resched)
+#if KW_CFG_NUM_CORES > 1
+    if (core != kw_arch_core_id()) {
+        if (!cpu->resched) {            /* one interrupt per request; it arrives at some later time */
+            cpu->resched = 1;
+            kw_arch_ipi(core);
+        }
@@ 111 [2, 4]
+    }
+#endif
+    /* The own core: pend the switch also when another core has asked already. Its interrupt may still
+     * be on the way, and the caller relies on the switch at its unmask (kw_wait_commit()). */
@@ 113 [2, 4]
-    if (core == kw_arch_core_id())
-        kw_arch_pend_switch();
-    else
-        kw_ipi_raise(core, KW_IPI_RESCHED);
+    kw_arch_pend_switch();
@@ 132 [4]
+#if KW_CFG_NUM_CORES == 1
+    return (exclude != 0u && core_can_take(kw_cpu_ptr(0), t->prio)) ? 0 : -1;
+#else
@@ 153 [4]
+#endif
@@ 188 [4]
+#if KW_CFG_NUM_CORES == 1
+    (void)c;
+    (void)best_load;
+    home = 0;
+#else
@@ 203 [4]
+#endif
@@ 208 [4]
+#if KW_CFG_NUM_CORES == 1
+#define steal(core, limit, equal_ok) ((kw_thread_t *)NULL)
+#define push_waiting(core)           ((void)0)
+#else
@@ 273 [4]
+#endif
@@ 280 [4]
+#if KW_CFG_NUM_CORES == 1
+    (void)core; (void)prio; (void)c;
+    return 0;
+#else
@@ 290 [4]
+#endif
@@ 366 [4]
-    __atomic_store_n(&expire_hint, hint, __ATOMIC_RELEASE);
+    kw_arch_store(&expire_hint, hint);
@@ 401 [2]
+    if (cur->state == KW_ST_DEAD) {     /* kw_thread_abort() on another core got in first */
+        kw_arch_pend_switch();          /* leave at the unlock, whether or not its IPI is here */
+        return;
+    }
@@ 423 [2]
+    if (!KW_ARCH_KEY_UNMASKED(key) && cur->state == KW_ST_BLOCKED)
+        kw_unblock(cur, KW_EISR);   /* no switch can happen: undo the wait */
@@ 428 [8]
-int kw_wait_finish(kw_key_t key, kw_spinlock_t *l, uint32_t *nwait)
+int kw_wait_block(kw_key_t *key, kw_spinlock_t *l, uint32_t *nwait)
@@ 433 [8]
-    cur->wait_counter = nwait;  /* so an abort can take us out of nwait */
+    /* Set until this thread is back under the kernel lock: an abort takes it out of nwait
+     * (thread_reap()), and kw_thread_scan_range() sees that it will come back to the object. */
+    cur->wait_counter = nwait;
@@ 436 [2, 8]
-    r = kw_wait_commit(key);
-    key = kw_lock();
-    if (cur->wait_counter) {
-        (void)__atomic_sub_fetch(nwait, 1u, __ATOMIC_SEQ_CST);
-        cur->wait_counter = NULL;
-    }
+    r = kw_wait_commit(*key);
+    *key = kw_lock();
+    cur->wait_counter = NULL;   /* the caller lowers *nwait itself, in this hold */
+    return r;
+}
+
+int kw_wait_finish(kw_key_t key, kw_spinlock_t *l, uint32_t *nwait)
+{
+    int r = kw_wait_block(&key, l, nwait);
+
+    kw_nwait_dec(nwait);        /* the last access to the object */
@@ 460 [2]
+    kw_poll_cancel(t);                  /* registered, then found itself dead */
+    if (t->wait_counter) {
+        kw_nwait_dec(t->wait_counter);
+        t->wait_counter = NULL;
+    }
@@ 466 [8]
+#if KW_CFG_MODULES && KW_CFG_NUM_CORES > 1
+static void abort_locked(kw_thread_t *t);
+#endif
+
@@ 480 [8]
+#if KW_CFG_MODULES && KW_CFG_NUM_CORES > 1
+    if (cur->abort_req && !cur->mutexes)    /* kw_thread_scan_range(): here it cannot be taking a mutex */
+        abort_locked(cur);
+    cur->abort_req = 0;
+#endif
@@ 555 [8]
+#if KW_CFG_MODULES && KW_CFG_NUM_CORES > 1
+static uint32_t running_cbs;    /* timer callbacks that are executing now, on any core (kernel lock) */
+#endif
+
@@ 556 [8]
+/* Kernel lock held. The waiters of kw_timer_status_sync() get the count here and do not come back to
+ * the timer: it may be gone when they run (kw_timer_purge_range()). */
+static void timer_wake(kw_timer_t *tm)
+{
+    while (!kw_list_empty(&tm->waitq)) {
+        kw_thread_t *w = kw_waitq_first(&tm->waitq);
+        w->wait_data = (void *)(uintptr_t)tm->status;   /* the first waiter takes the count, as before */
+        tm->status = 0;
+        kw_unblock(w, KW_OK);
+    }
+}
+
@@ 577 [8]
-            while (!kw_list_empty(&tm->waitq))
-                kw_unblock(kw_waitq_first(&tm->waitq), KW_OK);
+            timer_wake(tm);
@@ 581 [8]
+#if KW_CFG_MODULES && KW_CFG_NUM_CORES > 1
+                running_cbs++;
+#endif
@@ 584 [8]
+#if KW_CFG_MODULES && KW_CFG_NUM_CORES > 1
+                running_cbs--;
+#endif
@@ 588 [2]
-    set_now(target);
+    if (target > kw_now)                /* a callback may have let others go further */
+        set_now(target);
@@ 660 [4]
-    while (__atomic_exchange_n(&l->locked, 1u, __ATOMIC_ACQUIRE)) {
-        while (__atomic_load_n(&l->locked, __ATOMIC_RELAXED))
-            kw_arch_cpu_relax();
-    }
+    kw_raw_lock(l);
@@ 669 [4]
-    __atomic_store_n(&l->locked, 0u, __ATOMIC_RELEASE);
+    kw_raw_unlock(l);
@@ 709 [4]
-                  __atomic_load_n(&expire_hint, __ATOMIC_ACQUIRE)) >= 0) {
+                  kw_atomic_get_relaxed(&expire_hint)) >= 0) {
@@ 756 [4]
-        seq = __atomic_load_n(&now_seq, __ATOMIC_SEQ_CST);
+        seq = kw_atomic_get_relaxed(&now_seq);
+        kw_smp_mb();
@@ 758 [4]
-    } while ((seq & 1u) || seq != __atomic_load_n(&now_seq, __ATOMIC_SEQ_CST));
+        kw_smp_mb();
+    } while ((seq & 1u) || seq != kw_atomic_get_relaxed(&now_seq));
@@ 768 [4]
-    kw_klock = 0;
+#if KW_CFG_NUM_CORES > 1 && KW_CFG_KLOCK_FAIR
+    klock_next = klock_serving = 0;
+#elif KW_CFG_NUM_CORES > 1
+    klock = 0;
+#endif
@@ 773 [8]
-    kw_list_init(&all_threads);
+    kw_list_init(&kw_all_threads);
@@ 810 [8]
+        idle->mutexes = 0;
@@ 821 [2]
+#if KW_CFG_NUM_CORES > 1
+    /* The boot core first. Until it is online kw_cores_online() is 0, which is how the architecture
+     * tells boot context from threads, and no thread runs while core 0 is still in main(). */
+    if (kw_arch_core_id() != 0u)
+        while (!*(volatile uint8_t *)&kw_cpus[0].online)
+            kw_arch_cpu_relax();
+#endif
@@ 829 [4]
-    __atomic_store_n(&kw_klock, 0u, __ATOMIC_RELEASE);
-    kw_arch_start(&cpu->idle);
-    for (;;) { }
+    klock_drop();               /* interrupts stay masked */
+    kw_arch_start(&cpu->idle);  /* never returns */
@@ 855 [4]
-    if (!t || !entry || !stack || words < 32 || prio >= KW_CFG_PRIO_LEVELS ||
+    if (!t || !entry || !stack || words < KW_ARCH_STACK_MIN_WORDS || prio >= KW_CFG_PRIO_LEVELS ||
@@ 877 [8]
+    t->mutexes = 0;
+    t->abort_req = 0;
@@ 901 [8]
-    kw_list_insert_before(&all_threads, &t->all_node);
+    kw_list_insert_before(&kw_all_threads, &t->all_node);
@@ 945 [2]
-    (void)kw_wait_commit(key);
-    return KW_OK;
+    return kw_wait_commit(key) == KW_EISR ? KW_EISR : KW_OK;
@@ 960 [2]
-    (void)kw_wait_commit(key);
-    return KW_OK;
+    return kw_wait_commit(key) == KW_EISR ? KW_EISR : KW_OK;
@@ 1058 [8]
-int kw_thread_abort(kw_thread_t *t)
+/* A thread that is neither the caller nor dead. Its clean-up is in thread_reap(). */
+static void abort_locked(kw_thread_t *t)
@@ 1060 [8]
-    kw_key_t key;
@@ 1063 [8]
-    if (!t)
-        return KW_EINVAL;
-    key = kw_lock();
-    if (!kw_arch_in_isr() && t == kw_current()) {
-        kw_unlock(key);
-        kw_thread_exit();
-    }
-    if (t->prio == KW_PRIO_IDLE || t->state == KW_THREAD_INACTIVE) {
-        kw_unlock(key);
-        return KW_EINVAL;
-    }
-    if (t->state == KW_ST_DEAD) {
-        kw_unlock(key);
-        return KW_OK;
-    }
@@ 1085 [2]
-    kw_poll_cancel(t);
-    if (t->wait_counter) {      /* it will never leave the wait itself */
-        (void)__atomic_sub_fetch(t->wait_counter, 1u, __ATOMIC_SEQ_CST);
-        t->wait_counter = NULL;
-    }
@@ 1098 [8]
+}
+
+int kw_thread_abort(kw_thread_t *t)
+{
+    kw_key_t key;
+    int r = KW_OK;
+
+    if (!t)
+        return KW_EINVAL;
+    key = kw_lock();
+    if (!kw_arch_in_isr() && t == kw_current()) {
+        kw_unlock(key);
+        kw_thread_exit();
+    }
+    if (t->prio == KW_PRIO_IDLE || t->state == KW_THREAD_INACTIVE)
+        r = KW_EINVAL;
+    else if (t->state != KW_ST_DEAD)
+        abort_locked(t);
@@ 1100 [8]
-    return KW_OK;
+    return r;
+}
+
+#if KW_CFG_MODULES
+uint32_t kw_thread_scan_range(uintptr_t lo, uintptr_t hi, uint32_t flags)
+{
+    kw_key_t key = kw_lock();
+    kw_node_t *node = kw_all_threads.next;
+    uint32_t n = 0;
+
+    while (node != &kw_all_threads) {
+        kw_thread_t *t = KW_CONTAINER(node, kw_thread_t, all_node);
+        node = node->next;              /* before the thread may be reaped */
+        if (KW_IN_RANGE(t) || KW_IN_RANGE(t->stack_base)) {
+            n++;
+            if (!(flags & 1u) || t == kw_current())
+                continue;
+#if KW_CFG_NUM_CORES > 1
+            if (t->cpu != KW_CPU_NONE) {
+                t->abort_req = 1;       /* its own core decides, in kw_sched_swap() */
+                resched_core(t->cpu);
+                continue;
+            }
+#endif
+            if (!t->mutexes)
+                abort_locked(t);
+        } else {                        /* a thread of somebody else inside a blocking call on an object in there */
+            const kw_poll_event_t *ev = (const kw_poll_event_t *)t->poll_ev;
+            uint32_t i, hit = KW_IN_RANGE(t->waitq) | KW_IN_RANGE(t->wait_counter);     /* waits, or was woken and has not run */
+            for (i = 0; i < t->poll_n; i++)
+                hit |= KW_IN_RANGE(ev[i].obj);
+            n += hit;
+        }
+    }
+    kw_unlock(key);
+    return n;
@@ 1101 [8]
+#endif
@@ 1206 [8]
+void kw_copy_name(char *to, const char *name)   /* kernel lock held: the name may go with its thread */
+{
+    uint32_t i = 0;
+
+    for (; name && name[i] && i < KW_THREAD_NAME_LEN - 1u; i++)
+        to[i] = name[i];
+    to[i] = 0;
+}
+
@@ 1210 [8]
-    info->name = t->name;
+    kw_copy_name(info->name, t->name);
@@ 1249 [8]
+#define KW_STACK_SCAN_WORDS 32u  /* about 500 cycles on a Cortex-M0 */
+static uint32_t stack_scan(const kw_thread_t *t, uint32_t i, uint32_t most);
@@ 1256 [8]
-    for (node = all_threads.next; node != &all_threads && n < max;
+    for (node = kw_all_threads.next; node != &kw_all_threads && n < max;
@@ 1260 [8]
-    for (i = 0; i < n; i++)
-        buf[i].stack_unused = kw_thread_stack_unused(buf[i].thread);
+    /* The scan of a stack can be long: KW_STACK_SCAN_WORDS words per hold of the kernel lock, and the
+     * thread is found again in the list under each hold (not found: it has ended meanwhile). */
+    for (i = 0; i < n; i++) {
+        uint32_t w = 1, stop;
+        do {
+            stop = 0;
+            key = kw_lock();
+            for (node = kw_all_threads.next; node != &kw_all_threads; node = node->next)
+                if (KW_CONTAINER(node, kw_thread_t, all_node) == buf[i].thread) {
+                    stop = w + KW_STACK_SCAN_WORDS;
+                    w = stack_scan(buf[i].thread, w, KW_STACK_SCAN_WORDS);
+                    break;
+                }
+            kw_unlock(key);
+        } while (w == stop);    /* the slice was used up: go on */
+        buf[i].stack_unused = (w - 1u) * (uint32_t)sizeof(uint32_t);
+    }
@@ 1287 [8]
-    info->current_name = cpu->current->name;
+    kw_copy_name(info->current_name, cpu->current->name);
@@ 1298 [8]
-uint32_t kw_thread_stack_unused(const kw_thread_t *t)
+/* Index of the first used word of t's stack at or behind word i (word 0 is the overflow mark), looking at
+ * `most` words at most. */
+static uint32_t stack_scan(const kw_thread_t *t, uint32_t i, uint32_t most)
@@ 1301 [8]
-    uint32_t i = 1;
-    while (i < words && t->stack_base[i] == KW_STACK_FILL)
+    while (most-- && i < words && t->stack_base[i] == KW_STACK_FILL)
@@ 1304 [8]
-    return (i - 1) * (uint32_t)sizeof(uint32_t);
+    return i;
@@ 1306 [8]
+uint32_t kw_thread_stack_unused(const kw_thread_t *t)
+{
+    return (stack_scan(t, 1, ~0u) - 1u) * (uint32_t)sizeof(uint32_t);
+}
+
@@ 1342 [8]
-    while (!kw_list_empty(&t->waitq))
-        kw_unblock(kw_waitq_first(&t->waitq), KW_OK);
+    timer_wake(t);
@@ 1347 [8]
+#if KW_CFG_MODULES
+uint32_t kw_timer_purge_range(uintptr_t lo, uintptr_t hi)
+{
+    uint32_t n = 0, busy = 0;
+    kw_timer_t *found;
+
+    do {
+        kw_key_t key = kw_lock();
+        kw_node_t *node;
+        found = NULL;
+        for (node = timeouts.next; node != &timeouts && !found; node = node->next) {
+            kw_timer_t *tm = KW_CONTAINER(KW_CONTAINER(node, struct kw_timeout, node), kw_timer_t, to);
+            if (tm->to.kind == KW_TO_TIMER && (KW_IN_RANGE(tm) || KW_IN_RANGE(tm->cb)))
+                found = tm;
+        }
+#if KW_CFG_NUM_CORES > 1
+        /* Callbacks are interrupt code and short. Whose they are does not matter: wait until none runs on
+         * another core. One of the range may have started its timer again, so look once more. */
+        busy = running_cbs;
+#endif
+        kw_unlock(key);
+        if (found) {
+            (void)kw_timer_stop(found);
+            n++;
+        }
+    } while (found || busy);
+    return n;
+}
+#endif
+
@@ 1361 [2]
-    if (!t->status && t->to.active && !kw_arch_in_isr()) {
+    if (!t->status && t->to.active && !kw_noblock(key)) {
+        kw_thread_t *cur = kw_current();
@@ 1364 [8]
-        key = kw_lock();
+        return (uint32_t)(uintptr_t)cur->wait_data;     /* from timer_wake(): the timer is not touched again */
```

`kernel/kw_sync.c`:

```diff
@@ 127 [8]
+/* m->lock held. A thread counts its own mutexes; for a blocked thread the one that hands a mutex over does. */
+static void mutex_own(kw_mutex_t *m, kw_thread_t *t)
+{
+    m->owner = t;
+    m->nest = 1;
+    t->mutexes++;
+}
+
@@ 147 [8]
-            m->owner = cur;
-            m->nest = 1;
+            mutex_own(m, cur);
@@ 163 [8]
-        m->owner = cur;
-        m->nest = 1;
+        mutex_own(m, cur);
@@ 178 [8]
-    r = kw_wait_finish(key, &m->lock, &m->nwait);
+    r = kw_wait_block(&key, &m->lock, &m->nwait);
@@ 180 [8]
-        /* Gave up: the owner may no longer need the boosted priority. */
-        key = kw_lock();
-        kw_slow_enter(&m->lock, &m->nwait);
+        /* Gave up: the owner may no longer need the boosted priority. In the
+         * hold that ends the wait: afterwards the mutex may be gone. */
+        kw_raw_lock(&m->lock);
@@ 186 [8]
-        kw_unlock(key);
+    } else {
+        kw_nwait_dec(&m->nwait);
@@ 187 [8]
+    kw_unlock(key);
@@ 213 [8]
+        cur->mutexes--;
@@ 232 [8]
+    cur->mutexes--;
@@ 237 [8]
-        m->owner = w;
-        m->nest = 1;
+        mutex_own(m, w);
@@ 343 [8]
-    r = kw_wait_finish(key, &l->lock, &l->nwait);   /* on success we are the writer */
+    r = kw_wait_block(&key, &l->lock, &l->nwait);   /* on success we are the writer */
@@ 345 [8]
-        /* We gave up. Readers that queued behind us may enter now. */
-        key = kw_lock();
-        kw_slow_enter(&l->lock, &l->nwait);
+        /* We gave up. Readers that queued behind us may enter now. In the
+         * hold that ends the wait: afterwards the lock may be gone. */
+        kw_raw_lock(&l->lock);
@@ 351 [8]
-        kw_unlock(key);
+    } else {
+        kw_nwait_dec(&l->nwait);
@@ 352 [8]
+    kw_unlock(key);
@@ 421 [2]
-    if (m->owner != cur || timeout == KW_NO_WAIT) {
-        r = m->owner != cur ? KW_EPERM : KW_EAGAIN;
+    if (m->owner != cur || timeout == KW_NO_WAIT || kw_noblock(key)) {
+        r = m->owner != cur ? KW_EPERM : timeout == KW_NO_WAIT ? KW_EAGAIN : KW_EISR;
@@ 431 [2]
-    (void)__atomic_add_fetch(&c->nwait, 1u, __ATOMIC_SEQ_CST);
+    kw_nwait_inc(&c->nwait);
@@ 436 [2]
-    (void)kw_mutex_lock(m, KW_FOREVER);
+    if (kw_mutex_lock(m, KW_FOREVER) != KW_OK)
+        return KW_EISR;                 /* not ours: nothing to restore */
@@ 498 [2]
-    e->bits |= bits;
@@ 499 [2]
+        e->bits |= bits;
@@ 506 [2]
+    e->bits |= bits;
@@ 565 [2]
-    if (kw_arch_in_isr())
-        return KW_EISR;
@@ 570 [2]
-    if (evt_try(e, bits, opt, out)) {   /* set in the meantime */
+    r = evt_try(e, bits, opt, out);     /* set in the meantime? */
+    if (r || kw_noblock(key)) {
@@ 573 [2]
-        return KW_OK;
+        return r ? KW_OK : KW_EISR;
@@ 643 [2]
-    } else if (timeout == KW_NO_WAIT || kw_arch_in_isr()) {
+    } else if (timeout == KW_NO_WAIT || kw_noblock(key)) {
@@ 687 [2]
-    } else if (timeout == KW_NO_WAIT || kw_arch_in_isr()) {
+    } else if (timeout == KW_NO_WAIT || kw_noblock(key)) {
```

`kernel/kw_ipc.c`:

```diff
@@ 299 [2]
-        if (done == len || timeout == KW_NO_WAIT || kw_arch_in_isr() ||
+        if (done == len || timeout == KW_NO_WAIT || kw_noblock(key) ||
@@ 303 [8]
-        (void)kw_wait_finish(key, &p->lock, &p->nwait);
-        key = kw_lock();
-        kw_slow_enter(&p->lock, &p->nwait);
+        (void)kw_wait_block(&key, &p->lock, &p->nwait);     /* still counted: no moment in */
+        kw_raw_lock(&p->lock);                              /* which the pipe could go */
@@ 339 [2]
-        if (!len || timeout == KW_NO_WAIT || kw_arch_in_isr() ||
+        if (!len || timeout == KW_NO_WAIT || kw_noblock(key) ||
@@ 343 [8]
-        (void)kw_wait_finish(key, &p->lock, &p->nwait);
-        key = kw_lock();
-        kw_slow_enter(&p->lock, &p->nwait);
+        (void)kw_wait_block(&key, &p->lock, &p->nwait);     /* still counted: no moment in */
+        kw_raw_lock(&p->lock);                              /* which the pipe could go */
@@ 466 [2]
-/* Word-sized reads without the object lock: good enough to decide whether
- * to sleep, because kw_poll() looks again after counting itself in. */
+/* Lock of the object behind an event (NULL: the kernel lock covers it). */
+static kw_spinlock_t *poll_lock(const kw_poll_event_t *ev)
+{
+    switch (ev->type) {
+    case KW_POLL_SEM:   return &((kw_sem_t *)ev->obj)->lock;
+    case KW_POLL_MSGQ:  return &((kw_msgq_t *)ev->obj)->lock;
+    case KW_POLL_EVT:   return &((kw_evt_t *)ev->obj)->lock;
+    case KW_POLL_QUEUE: return &((kw_queue_t *)ev->obj)->lock;
+    }
+    return NULL;
+}
+
+/* Word-sized reads without the object lock: a hint. kw_poll() decides with
+ * poll_cond_sync() after it has counted itself in. */
@@ 472 [2]
-        return __atomic_load_n(&((kw_sem_t *)ev->obj)->count, __ATOMIC_SEQ_CST) != 0;
+        return ((kw_sem_t *)ev->obj)->count != 0;
@@ 480 [2]
+/* The look that decides whether kw_poll() sleeps: after nwait was raised,
+ * under the object's own lock (kernel lock held: order kernel -> object).
+ * A fast path that changes the object holds that lock from its nwait check
+ * to its change, so one of the two always sees the other. */
+static int poll_cond_sync(const kw_poll_event_t *ev)
+{
+    kw_spinlock_t *l = poll_lock(ev);
+    int r;
+
+    if (l)
+        kw_raw_lock(l);
+    r = poll_cond(ev);
+    if (l)
+        kw_raw_unlock(l);
+    return r;
+}
+
@@ 502 [2]
-            (void)__atomic_sub_fetch(nw, 1u, __ATOMIC_SEQ_CST);
+            kw_nwait_dec(nw);
@@ 542 [2]
-        if (kw_arch_in_isr()) {
+        if (kw_noblock(key)) {
@@ 557 [2]
-                (void)__atomic_add_fetch(poll_nwait(&ev[i]), 1u, __ATOMIC_SEQ_CST);
+                kw_nwait_inc(poll_nwait(&ev[i]));
@@ 562 [2]
-            if (poll_cond(&ev[i]))
+            if (poll_cond_sync(&ev[i]))
@@ 614 [4]
-    return __atomic_load_n(&r->head, __ATOMIC_ACQUIRE) -
-           __atomic_load_n(&r->tail, __ATOMIC_ACQUIRE);
+    uint32_t head = kw_atomic_get_relaxed(&r->head);
+    return head - kw_atomic_get_relaxed(&r->tail);
@@ 621 [4]
-    uint32_t space = r->size - (head - __atomic_load_n(&r->tail, __ATOMIC_ACQUIRE));
+    uint32_t space = r->size - (head - kw_atomic_get_relaxed(&r->tail));
@@ 623 [4]
+    kw_smp_mb();                /* the index before the data behind it */
@@ 631 [4]
-    __atomic_store_n(&r->head, head + len, __ATOMIC_RELEASE);
+    kw_smp_mb();                /* the data before the index */
+    kw_arch_store(&r->head, head + len);
@@ 638 [4]
-    uint32_t used = __atomic_load_n(&r->head, __ATOMIC_ACQUIRE) - tail;
+    uint32_t used = kw_atomic_get_relaxed(&r->head) - tail;
@@ 640 [4]
+    kw_smp_mb();
@@ 648 [4]
-    __atomic_store_n(&r->tail, tail + len, __ATOMIC_RELEASE);
+    kw_smp_mb();
+    kw_arch_store(&r->tail, tail + len);
```

`kernel/kw_heap.c`:

```diff
@@ 103 [2]
-        (void)__atomic_add_fetch(&h->nwait, 1u, __ATOMIC_SEQ_CST);
+        kw_nwait_inc(&h->nwait);
@@ 105 [2]
-        if (p || (timed && deadline <= kw_now_locked())) {
-            (void)__atomic_sub_fetch(&h->nwait, 1u, __ATOMIC_SEQ_CST);
+        if (p || kw_noblock(key) || (timed && deadline <= kw_now_locked())) {
+            kw_nwait_dec(&h->nwait);
@@ 114 [2]
-            (void)__atomic_sub_fetch(&h->nwait, 1u, __ATOMIC_SEQ_CST);
+            kw_nwait_dec(&h->nwait);
@@ 156 [2]
-    if (!__atomic_load_n(&h->nwait, __ATOMIC_SEQ_CST))
+    if (!kw_nwait(&h->nwait))
```

`kernel/kw_work.c`:

```diff
@@ 1 [2]
-/* kw-rtos work queues. Built only on the public kernel API. */
+/* kw-rtos work queues. */
+#include "kw_internal.h"
@@ 17 [8]
+        kw_work_fn fn;
@@ 19 [8]
+        fn = w->fn;
+#if KW_CFG_MODULES
+        wq->item = w;
+        kw_smp_mb();                    /* who sees this `running` sees this item or a later one */
+        wq->running = fn;
+#endif
@@ 22 [4, 8]
-        __atomic_store_n(&w->pending, 0u, __ATOMIC_RELEASE);
-        w->fn(w);
+        kw_atomic_release(&w->pending);
+        fn(w);
+#if KW_CFG_MODULES
+        kw_smp_mb();
+        wq->running = NULL;
+#endif
@@ 30 [8]
+#if KW_CFG_MODULES
+    wq->running = NULL;
+#endif
@@ 34 [8]
+#if KW_CFG_MODULES
+/* A work queue exists as long as its thread does: there is no second list. */
+int kw_work_purge_range(uintptr_t lo, uintptr_t hi)
+{
+    kw_key_t key = kw_lock();
+    kw_node_t *node;
+    int n = 0, busy = 0;
+
+    for (node = kw_all_threads.next; node != &kw_all_threads; node = node->next) {
+        kw_workq_t *wq = KW_CONTAINER(KW_CONTAINER(node, kw_thread_t, all_node), kw_workq_t, thread);
+        kw_work_t *w;
+        kw_work_fn fn;
+
+        if (wq->thread.entry != workq_main)
+            continue;
+        do {                            /* a queue of the range loses every item, others only its items */
+            kw_raw_lock(&wq->queue.lock);
+            for (w = (kw_work_t *)wq->queue.head; w; w = (kw_work_t *)w->link)
+                if (KW_IN_RANGE(wq) || KW_IN_RANGE(w) || KW_IN_RANGE(w->fn))
+                    break;
+            kw_raw_unlock(&wq->queue.lock);
+            if (w)
+                n += kw_work_cancel(wq, w);     /* 0: the worker was faster, see below */
+        } while (w);
+        /* The worker waits for work, runs a handler, or is between the two:
+         * then it may have an item of the range in its hands. */
+        fn = wq->running;
+        kw_smp_mb();
+        if (fn ? KW_IN_RANGE(fn) || KW_IN_RANGE(wq->item) : wq->thread.waitq != &wq->queue.waitq)
+            busy = 1;
+    }
+    kw_unlock(key);
+    return busy ? -1 : n;
+}
+#endif
+
@@ 51 [4]
-    if (__atomic_exchange_n(&w->pending, 1u, __ATOMIC_ACQ_REL))
+    if (kw_atomic_tas(&w->pending))
@@ 61 [4]
-    __atomic_store_n(&w->pending, 0u, __ATOMIC_RELEASE);
+    kw_atomic_release(&w->pending);
@@ 78 [2]
-    int r;
+    kw_key_t key = kw_arch_irq_save();
+    int r = kw_noblock(key) ? KW_EISR : KW_OK;
@@ 79 [2]
+    kw_arch_irq_restore(key);
+    if (r != KW_OK)
+        return r;                       /* before anything points into this frame */
```

`subsys/fw/kw_fw.c`: `event_ref()` = `m->ref++` under `kw_spin_lock(&pools[m->pool - 1].lock)`; `kw_event_gc()` = `last = m->ref == 0 || --m->ref == 0` under the same lock, then `kw_pool_free()` if `last`.
`subsys/shell/kw_shell.c`: `if (sh->threads[i].name && strcmp(...) == 0)` -> `if (strcmp(...) == 0)`; `t->name ? t->name : "?"` -> `t->name[0] ? t->name : "?"`.

### 4.14 Derived chips (`FRAME.md` 8a)

| Rule | Answer of this area |
|---|---|
| 1, 2 only differences; one search path | `<kw_soc.h>` and `<kw_soc_asm.inc>` come from the first directory of the chain (tree-build 4.11). A derived header starts with `#include <base/kw_soc.h>`, then `#undef` / `#define`: every hook is a macro. C hooks stand one per file (`soc_release.c`, ...), because files are replaced as a whole. The SoC block's address, the IPI line and the priority bits are devicetree facts: a moved block changes only the `.dtsi` |
| 3 options along the chain | all choices of this area are options: backend, vector mode, interrupt core, stacks. Fewer cores: `KW_CFG_NUM_CORES`; one core: the list `KW_PINS_ONE_CORE` |
| 4 no chip names in shared code | `kernel/` and `arch/` test options, `KW_DT_*` facts, `KW_SOC_HAS_*`, compiler macros. `kwcheck.py sources` passes [M] |
| 5 errata | `if (KW_SOC_ERRATUM_X)`. Built in: `#define` 1 in the revision's header, 0 B elsewhere (`kwref_arm_r1`: 16 B [M]). At run time: the macro reads a word that `kw_soc_early_init()`, the hook for the revision register, sets: 16 B per place + 4 B of RAM. It runs on core 0, before `main()` and before another core starts; reset code and vectors run earlier and cannot use the word. Register writes that every core needs stand in `kw_soc_core_init()` (3.5): 0 B when empty |
| 6 identity | nothing here depends on the chip's name; a module file calls three atomic functions and runs with every backend |
| 7 another ROM | a firmware relies on these parts of the ROM: relay word, gates, parking loop, `KW_BOOT_SHARE_BASE`. They change only together with `KW_BOOT_SHARE_VERSION`; the boot area stores the version of BL0 at a place that never moves and refuses or adapts. The ROM table of an ARMv6-M has all 32 lines, so more lines need no new ROM; cores that the ROM does not know stay parked (1.3, points 11 and 12) |
| CPU of the same family | M3 -> M4F: `KW_CPU_KIND` and compiler flags; frame, CPACR, FPU option follow. M0 -> M3: the vector mode follows |
| more or fewer cores than the image was built for | absent cores are left out after the time-out, unless it is the tick core or the interrupt core: `kw_fatal_hook(5)` (4.7); surplus cores stay parked |

In the joined build: `emu_m0_s` (one core, less RAM: links, start code runs), `kwref_arm_r1` (erratum in the IPI acknowledge), `ref_m3_s`. A trial SoC that replaces core number and IPI and makes
the erratum a run-time word compiled without a change outside its directory [M].

### 4.15 Faults, stack guard, caches, time

**Fault** (`kw_arm_fault.c`). `kw_arm_fault(frame, exc_return)` fills the record (frame on PSP or MSP by bit 2 of EXC_RETURN; ARMv7-M: `frame_valid` = no stacking error in CFSR;
`sp` = address behind the frame: 32 B, or 104 B when bit 4 of EXC_RETURN is 0, + 4 when bit 9 of xpsr is set). Then `kw_fault_handle(&f, masked)` decides; `masked` = the kernel mask was set at the
fault, or the vector is NMI. For `KW_FAULT_KILL_THREAD`:

`arch/arm/kw_arm_fault.c`, part:

```c
        uint32_t *park = (uint32_t *)(((uintptr_t)t->stack_base + t->stack_size) & ~(uintptr_t)7u) - 8;
        for (i = 0; i < 6; i++)
            park[i] = 0;
        park[6] = (uint32_t)(uintptr_t)parked & ~1u;
        park[7] = 0x01000000u;          /* xpsr: Thumb */
        __asm volatile("msr psp, %0" : : "r"(park));
#if KW_CFG_FPU
        SCB_FPCCR &= ~1u;               /* LSPACT: no lazy save into the dead frame */
#endif
#if !KW_ARM_V6M
        SCB_CFSR = f.cfsr;              /* write one to clear */
        SCB_HFSR = f.hfsr;
#endif
        (void)kw_thread_abort(t);       /* DEAD; pends the switch on this core */
        return 0xFFFFFFFDu;             /* thread mode, PSP, frame without FP registers */
    }
```

**Stack guard** (`kw_arm_mpu.c`). `g` = first 32-byte block above the magic word, `(base + 4 + 31) & ~31`. PMSAv7: region of 32 B at `g`, read-only, execute never. PMSAv6: region of 256 B at
`g & ~255` with only sub-region `(g >> 5) & 7` enabled. No MPU (`MPU_TYPE` says 0 regions): `kw_fatal_hook(5)`. Written in `kw_sched_swap()` through `KW_ARCH_SWITCH_HOOK`, region off while base and size do not belong together; background map on (`PRIVDEFENA`).

**Caches** (`kw_arm_cache.c`, Cortex-M7). At start of every core: invalidate (contents are random after reset), DSB, ISB, enable. Clean: DCCMVAC per line; invalidate: DCIMVAC; new code:
DCCMVAU and ICIMVAU per line, DSB, ISB, on every core through `kw_smp_call()`. No MPU map for private cached data with several cores is designed.

**BASEPRI** (`KW_CFG_KERNEL_IRQ_PRIO` != 0, ARMv7-M): save = `mrs basepri; msr basepri_max`; a line more urgent than that level is refused by `kw_arch_irq_enable()`. With `KW_CFG_ARM_M7_BASEPRI_ERRATUM` the save is
`mrs basepri; mrs primask; cpsid i; msr basepri_max; msr primask`: PRIMASK is put back, never cleared (4.6). [C]

**Idle, time.** `dsb; wfi`; tickless: `cpsid i`, SysTick off, `dsb; wfi`, SysTick on, `cpsie i; isb` (PRIMASK does not prevent the wake-up). `kw_arch_time_us()` = ticks x (1000000 / `KW_CFG_TICK_HZ`). Busy wait:

`arch/arm/kw_arm_boot.c`, part:

```c
#define KW_ARM_MHZ ((KW_CFG_CPU_HZ + 999999u) / 1000000u)       /* rounded up: never too short */
void kw_arch_busy_wait(uint32_t us)
{
    volatile uint32_t n = us * KW_ARM_MHZ / KW_ARCH_BUSY_CYCLES_MIN + 1u;
    while (n--)
        __asm volatile("nop");
}
```

---

## 5. Configuration

### 5.1 Options of this area

Already in the table of tree-build: `KW_CFG_NUM_CORES`, `KW_CFG_ATOMIC_BACKEND` (UP with one core, else the SoC must choose), `KW_CFG_HANDLER_STACK_SIZE`,
`KW_CFG_IDLE_STACK_SIZE`, `KW_CFG_CPU_HZ`, `KW_CFG_KERNEL_IRQ_PRIO`, `KW_CFG_MPU_STACK_GUARD`, `KW_CFG_TICKLESS`, `KW_CFG_LOCK_STATS`; from step F3 on, with default 0, `KW_CFG_IRQ_CORE`,
`KW_CFG_ARM_CACHE`, `KW_CFG_ARM_DCACHE`, which this area takes over. `KW_CFG_CLOCK_HZ` is deleted. "Cost" is code / RAM
against the default, on Cortex-M0 with 4 cores unless noted [M].

| Option | Type | Default | Effect | Cost |
|---|---|---|---|---|
| `KW_CFG_SWLOCK_VARIANT` | `KW_SWLOCK_ASYM` 1, `_TURN` 2, `_LITERAL` 3 | `_TURN` | software lock (4.3). `_LITERAL` prints a message at every compile | ASYM -84 / -4 per core - 4 |
| `KW_CFG_SWLOCK_WORD_FLAGS` | bool | 1 | 0: byte flags, up to 4 cores, only for RAM whose byte stores leave the neighbours alone | 0: -16 / -24 |
| `KW_CFG_KLOCK_FAIR` | bool | 1 with several cores and SWLOCK or SYNCLOCK, else 0 | ticket kernel lock; ignored with one core | 0: -40 / -4 |
| `KW_CFG_SMP_BARRIER` | bool | 1 | 0 removes the barriers between cores; M0, M0+, M3, M4 only | 0: -132 |
| `KW_CFG_ATOMIC_SELFTEST` | bool | 1 for NATIVE on several cores, else 0 | 4.7 | 240 / 16 |
| `KW_CFG_LOCK_DEBUG` | bool | 0 | kernel lock taken twice by one core, waiter count changed without it, software lock entered twice: `kw_fatal_hook(2)` | 510 / 4 |
| `KW_CFG_SYNCLOCK_STUB` | bool | 0 | 1 allows a SoC whose lock access is a placeholder | 0 |
| `KW_CFG_SIM_SYNCLOCK_STYLE` | 1..2 | 1 | host model of the lock cell | host |
| `KW_CFG_SMP_START_POLLS` | 1000..100000000 | 1000000 | time-out of the start handshake | 0 |
| `KW_CFG_IRQ_CORE` | 0..31 | 0 | the core that takes all device interrupts; pinned 0 for one core and on a board with early devices (sh-11). If it is not 0 and does not answer at start: `kw_fatal_hook(5)`, as for `KW_CFG_TICK_CORE` (4.7) | 0; 12 if one of the two is not 0 |
| `KW_CFG_VECTOR_MODE` | `KW_VECTOR_VTOR` 1, `_RELAY` 2, `_REMAP` 3 | RELAY on ARMv6-M, else VTOR | D17. A Cortex-M0+ with VTOR sets VTOR | RELAY: 32 of ROM / 4 |
| `KW_CFG_ARM_SYSTICK` | bool | 1 | 0: a SoC timer calls `kw_tick_isr()` on every core | 0 |
| `KW_CFG_FPU` | bool | 1 if the compiler has an FPU, pinned 0 in BL0, BL1 | 1: the firmware switches the FPU on and FP registers belong to the thread context. 0 on a kind with FPU is legal: the FPU stays off, an FP instruction faults. 1 on a kind without FPU is refused | 14 / 4 per frame, up to 136 of stack |
| `KW_CFG_ARM_CACHE`, `_ICACHE`, `_DCACHE` | bool | 0; `_CACHE`; `_CACHE` and one core | Cortex-M7 caches fitted; switched on at start | 234 |
| `KW_CFG_ARM_M7_BASEPRI_ERRATUM` | bool | 0 | r0p0, r0p1 with `KW_CFG_KERNEL_IRQ_PRIO`: BASEPRI raised with interrupts off, PRIMASK put back [N] | 10 per save |
| `KW_CFG_RISCV_SMRNMI`, `KW_CFG_RISCV_SMDBLTRP` | bool | 0 | extra CSR writes at reset | 4 each |

The blocks with their help texts are in `EXP/t/include/kw/kw_config.h` under the banner `/* ==== arch-locks ==== */`, behind `KW_CFG_MPU_STACK_GUARD`; `scripts/kwconf.py` reads them [M]. Dependent defaults:

```c
#if KW_CFG_NUM_CORES > 1 && KW_CFG_ATOMIC_BACKEND >= KW_ATOMIC_SWLOCK  /* KW_CFG_KLOCK_FAIR 1 */
#if KW_CFG_NUM_CORES > 1 && KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE  /* KW_CFG_ATOMIC_SELFTEST 1 */
#if defined(__ARM_ARCH_6M__)  /* KW_CFG_VECTOR_MODE KW_VECTOR_RELAY */
#if defined(__arm__) && defined(__ARM_FP)  /* KW_CFG_FPU 1 */
#if KW_CFG_ARM_CACHE && KW_CFG_NUM_CORES == 1  /* KW_CFG_ARM_DCACHE 1 */
```

### 5.2 Rules

In the rules part of `kw_config.h`. Already there: range of cores; UP on one core only; NATIVE without exclusive-access instructions; `KW_CFG_KERNEL_IRQ_PRIO` on ARMv6-M and RISC-V, not
representable, or above a device priority; stack multiples; 192 B of idle stack with the MPU guard and on RISC-V. The rule "MPU guard only on ARMv7-M" becomes `!defined(__arm__)`. New:

```c
/* arch-locks */
#if KW_CFG_ATOMIC_BACKEND >= KW_ATOMIC_SWLOCK && KW_CFG_NUM_CORES == 1
#error "one core needs no lock between cores: use KW_ATOMIC_UP"
#endif
#if !KW_CFG_SWLOCK_WORD_FLAGS && KW_CFG_NUM_CORES > 4
#error "KW_CFG_SWLOCK_WORD_FLAGS=0 packs the flags of at most 4 cores: set it to 1"
#endif
#if KW_CFG_SWLOCK_WORD_FLAGS && KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_LITERAL
#error "KW_SWLOCK_LITERAL needs KW_CFG_SWLOCK_WORD_FLAGS=0"
#endif
#if KW_CFG_IRQ_CORE >= KW_CFG_NUM_CORES
#error "KW_CFG_IRQ_CORE must be a core of this image"
#endif
#if KW_CFG_KERNEL_IRQ_PRIO != 0 && KW_CFG_NUM_CORES > 1 && defined(KW_DT_IPI_IRQ_PRIO)
#if (KW_DT_IPI_IRQ_PRIO << (8 - KW_DT_IRQ_PRIO_BITS)) < KW_CFG_KERNEL_IRQ_PRIO
#error "KW_CFG_KERNEL_IRQ_PRIO: the IPI line is more urgent than the level the kernel masks"
#endif
#endif
#if KW_CFG_ARM_CACHE && !defined(__ARM_ARCH_7EM__)
#error "KW_CFG_ARM_CACHE is for Cortex-M7"
#endif
#if (KW_CFG_ARM_ICACHE || KW_CFG_ARM_DCACHE) && !KW_CFG_ARM_CACHE
#error "KW_CFG_ARM_ICACHE and KW_CFG_ARM_DCACHE need KW_CFG_ARM_CACHE=1"
#endif
#if KW_CFG_ARM_DCACHE && KW_CFG_NUM_CORES > 1
#error "KW_CFG_ARM_DCACHE=1 with several cores: no hardware keeps their data caches coherent"
#endif
#if KW_CFG_FPU && !(defined(__arm__) && defined(__ARM_FP))
#error "KW_CFG_FPU=1 needs a CPU kind with an FPU (cortex-m4f, cortex-m7f, cortex-m7fd)"
#endif
#if 1000000 % KW_CFG_TICK_HZ
#error "KW_CFG_TICK_HZ must divide 1000000 (the architecture layer does no 64-bit division)"
#endif
#if KW_CFG_CPU_HZ < 1000000
#error "KW_CFG_CPU_HZ below 1 MHz: kw_arch_busy_wait() counts in whole MHz"
#endif
#if defined(__riscv) && (KW_CFG_HANDLER_STACK_SIZE % 16 || KW_CFG_IDLE_STACK_SIZE % 16)
#error "RISC-V: KW_CFG_HANDLER_STACK_SIZE and KW_CFG_IDLE_STACK_SIZE must be multiples of 16"
#endif
#if KW_CFG_FPU && KW_CFG_IDLE_STACK_SIZE < 256
#error "KW_CFG_FPU=1 needs KW_CFG_IDLE_STACK_SIZE of at least 256"
#endif
```

In `arch/arm/include/kw_arch_cpu.h`, because they need `kw_soc.h` or the CPU kind: NATIVE on several cores without `KW_SOC_HAS_GLOBAL_MONITOR`; the MPU guard on Cortex-M0 or without `KW_SOC_HAS_MPU`; `KW_CFG_SMP_BARRIER=0` on Cortex-M7;
`KW_CFG_TICKLESS=1` without `KW_SOC_HAS_SHARED_COUNTER`; handler stack not a power of two with `KW_SOC_CORE_ID_FROM_MSP`. In `kw_arm_port.c`: SysTick reload above 24 bits. All 27 cases
tried were refused with their message [M].

---

## 6. Test plan

### 6.1 Model checker and conformance

`kwlockmc.py` against `kwlockmc.expect`, the 18 lines behind the table of 4.3. With the wait loop taken out of the model the tool reports every `asym` and `turn` line as wrong [M]. `test_conform.py`:
every access of the compiled guard is the model's next step. The same checker examines the short mutex fast path before it may be taken (D32; 13:25): the model gets the mutex word, the owner, the waiter list and the
priorities, with the properties of D32 as its checks and the present mutex as the control that passes. Both are CTest entries: `arch.lockmc` in `tests/kernel/CMakeLists.txt`
(`add_test(NAME arch.lockmc COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kwlockmc.py)`, label `area-arch`) and `emu.kern_conform_<cores>` (6.3).

### 6.2 Host tests (variants of `kw_add_host_test`)

| Test | Content |
|---|---|
| the existing suites, unchanged text | 1, 2, 4, 16 cores, tickless 1, 4, 16 on NATIVE; backend variants `c01-up c02-swlock c03-swlock c04-swlock c16-swlock c04t-swlock c02-synclock c04-synclock` |
| `regress` (`test_regress.c`) | `abort_entering_wait` (a): victim enters `kw_sem_take()` or `kw_thread_sleep()` while a third core holds the kernel lock, 60 rounds. `time_monotonic` (b). `block_masked` (c): 15 blocking calls under `kw_irq_lock()` and under `kw_spin_lock()`: `KW_EISR` or NULL, state RUNNING, queues empty, `nwait` 0, mutex and nesting kept after `kw_cond_wait()`. `poll_race` (d): sender inside an 8 MB copy. `lifetime_*` (e): the object is overwritten as soon as the wait returns, 20,000 rounds each for semaphore, event flags, queue, stack, message queue. `sem_give_full` (f): 2 gives, 2 takers. `flush_lifetime`: the caller's stack frame is overwritten after `kw_workq_flush()` |
| `arch` (`test_arch.c`) | results of every atomic operation for 25 value pairs, on UP through the inline form and through the address of the real copy (thin-layers); 4 threads + handlers on every core add at once; `kw_atomic_set()` against add on another core; no handler of a core runs inside its masked sections; `test_lines`: a line raised inside `kw_spin_lock()` on the interrupt core and from every other core is delivered once, after the unlock; after disable + sync no handler runs, 200 rounds per core; `test_module_range`: 20 load / unload cycles in one block (thread, own work queue with items, timer whose callback is running, three work items, foreign waiter and poller); `test_scan_mutex_holder`; `test_scan_hot_mutex`: 300 aborts of a thread that takes and releases a mutex all the time; `test_two_callbacks`: a second callback ends while the one of the range runs; `test_scan_woken`: six waiters of somebody else, woken or timed out and held off their core (4.11); `test_thread_list`: the name is a copy, and the unused stack counted in slices equals `kw_thread_stack_unused()` |
| negative controls | `-DKW_SIM_NO_BARRIER` with SWLOCK, `-DKW_SIM_NO_TOKEN`; abort decided by the caller; purge that forgets the longer callback: must fail. They hang as often as they fail, and a hang ends in the time-out of CTest, which `WILL_FAIL` does not turn into a pass: they stay scripts of EXP (`verify.sh`, `ncontrols.sh`) until `kwtest.py` can expect a failure (section 8) |

`test_arch.c` also runs with the driver core linked (it then counts `kw_irq_spurious`). The bus reports a storm after 1,000 deliveries of one line whose level never changes: the test uses
two lines in turn.

Results on the final sources, after the review [M]: 20 configurations of the existing suites, 6,364 to 7,654 checks each, 0 failures; `regress` and `arch` in 12 configurations each (1, 2, 3, 4, 16
cores; NATIVE, UP, SWLOCK, SYNCLOCK, tickless, `KW_CFG_LOCK_DEBUG`, `KW_CFG_IRQ_CORE=2`), 0 failures; `test_scan_woken` fails on the tree before the review. Joined with the tree-build and devicetree
prototypes and driven by CTest: board `sim` 161 of 161 tests (every area in its 15 variants, the model checker), board `emu_m0` 60 of 60 (6.3). The other areas' own tests on this kernel: before the review
the driver core (`test_drv_kernel.c`, 5,038 to 5,352 checks) 20 of 20 runs on 1, 2, 4 and 16 cores and the reviewed loader with `test_module.c` and the acceptance programs for work items (modules 6.1:
`t_work`, `t_dwork`, `t_wq`; they fail on the test kernel of that area) 20 of 20 runs on 1, 2 and 4 cores, both with all four backends (`drvk.sh`, `accept.sh`); after it both again on 1 core (UP) and
4 cores (SWLOCK): 2 and 8 runs, all pass. Not repeated after the review: the negative controls (each failed or hung in 5 of 5 runs).

### 6.3 Simulated Cortex-M0 (`scripts/kwemu`)

Programs in `tests/target/kernel/`: `bl0.c` (parks cores in ROM, relay table, jumps to the firmware), `app.c` (three stages: threads on all cores with semaphore, mutex, message queue, timer; device line through `kw_irq_dispatch`; thread killed by
a fault), `guard.c`, `sat.c`, `setrace.c`, and the checks of the review `sync.c`, `ipi.c`, `first.c`, `boot.c` (runner `run_checks.py`, 3.13). All RAM is filled with 0xA5; a run fails if more than 75 % of any handler or idle stack was used.
CTest on board `emu_m0` (devicetree overlays give it 3 and 4 cores, `shared.overlay.dts` a region of its own for the lock words): 60 of 60 tests after the review, 42 of 42 before it [M]. Rows 1 to 8 of the
table are the wider runs before the review (`verify_emu.sh`); of them the CTest entries repeat the whole kernel on 1 to 4 cores with SWLOCK and SYNCLOCK in three schedules (19 runs), the start scenarios (12),
saturation with the default lock (6), conformance (3) and the set race with the guard (1). The other rows are new (`review/emu_checks.sh` by hand, and CTest).

| Check | Runs | Result [M] |
|---|---|---|
| whole kernel, 1 to 4 cores, all backends, lock variants, MSP core number, lockstep / cycle-accurate / random | 40 | all pass |
| start scenarios stale GO, stale STOP, late release, absent core on 2, 3, 4 cores and SYNCLOCK | 32 | all pass |
| stack guard on Cortex-M0+ with VTOR, 1 and 2 cores, 4 frame sizes, 5 alignments | 8 | overflow reported, thread killed, others go on |
| kernel-lock saturation, default / ASYM + word lock | 246 / 246 | 0 / 30 starved; worst share 53 % / 0 % |
| self-test with the real / an empty guard | 10 / 10 | pass / all detected |
| `kw_atomic_set()` guarded / plain | 3 / 3 | 0 / 1 to 82 of 2,000 lost |
| BL0 and firmware with LTO | 3 | pass |
| layout program as BL0, BL1, firmware with the real start code; `smp_demo` started by BL0 on 2 cores | 6; 50 million cycles | pass; both cores work, events flow |
| `sync.c`: core 1 enables, disables and syncs line 3 in 3,000 rounds while the line is pended all the time and reschedule requests keep the IPI handler of core 0 busy; 4 schedules of the line, by hand (own handler) and in CTest (with the driver core) | 4; 4 | no handler started, ran on or ended after a sync. By hand on the tree before the review: 17 started, 12 still ran (the check measured 15 to 58 and 11 to 47) |
| `ipi.c`: a blocking call while the IPI of the other core arrives 0, 300, 400, 1,000 steps late, SWLOCK and SYNCLOCK; `app.c` with 300, 600, 1,500 steps on 2 and 4 cores | 5; 3 | no thread left blocked, no return without a give (before the review: blocked for ever from 220 to 260 steps on) |
| `first.c` on 3 and 4 cores with the self-test, with core 2 absent, with `KW_CFG_IRQ_CORE=2`; `boot.c` | 4; 1 | every `kw_arch_irq_enable()` returns 0 (before the review: -3 in the first thread and after `kw_arch_start_secondaries()`) |
| `app.c` with `KW_CFG_TICK_CORE=1` on 3 cores; the same with core 1 absent | 1; 1 | passes; `kw_fatal_hook(5)` (before the review: no end) |

The stack guard test has no CTest entry: it needs a board with a Cortex-M0+ kind, an MPU and VTOR, and the tree has none. Package 6 adds the derived board `emu_m0p` (`KW_BOARD_BASE emu_m0`, CPU kind
`cortex-m0plus`, a derived SoC whose header defines `KW_SOC_HAS_MPU`, `KW_CFG_VECTOR_MODE=KW_VECTOR_VTOR`, `KW_CFG_MPU_STACK_GUARD=1`) and registers `run_guard.py`; until then the test is the part of
`verify.sh` that builds `guard.c` by hand.

### 6.4 Compile checks

- Every `.S` and `.c` of `arch/arm`, `arch/common`, `kernel`, `subsys/fw` with the project's flags for cortex-m0, m0plus, m3, m4 (soft, hard), m7 (soft, hard single), 1 to 32 cores, all backends; no
  undefined `__atomic_*` or `__sync_*`.
- `order_patterns.c`: "read `data`, wait for `flag`, read `data`" must load `data` twice; "store `data`, set `flag`, store `data`" must store it twice. The script counts the accesses in the disassembly for
  UP, NATIVE, SWLOCK and module builds, `-Os` and `-O2` (18 cases [M]); two of them are tests of every Arm board.
- The 27 refused configurations of 5.2. `kw_atomic.h` with `KW_MODULE_BUILD`: the object needs only the three functions.
- Joined tree, 8 boards (`ref_m0 ref_m3 ref_m4f ref_m7f emu_m0` and the derivatives `emu_m0_s ref_m3_r2 ref_m3_s`): images, `chk_*` sets (32 cores; `-O2` with one core), instruction lint, map check, budgets pass [M].
- RISC-V: compiler front end on the C files; interpreter on the trap text (`emu/rvtrap.py`).

### 6.5 Not verifiable without hardware

Any execution of ARMv7-M code (switch, BASEPRI, FPU, LDREX / STREX, MPU, caches) and of RISC-V code; assembling the RISC-V files; the real synclock, IPI, core number, core release and remap registers; whether
the bus has a global monitor, needs DMB on M0 / M3 / M4, stores single bytes independently; real interrupt latencies; behaviour when one core stops. Also not verifiable here: that a store which DMB has completed is visible to the other
cores at once (no write buffer in the bus that DMB does not drain); that neighbouring bytes and halfwords of the RAM are stored independently when different cores write them, which the kernel needs
(section 10, question 4); the DSB that a Cortex-M7 gets behind the write that pends a switch; a RISC-V trap that is taken with a bad `sp` (4.8).

---

## 7. Size estimates

Measured on the final sources, `-Os`, sections of the object files, 32 priority levels, handler stack 512, idle stack 256, `KW_CFG_MODULES=1`. "Kernel" = kernel sources, work queue, event
framework and lock layer; "arch" = `arch/arm`, start of cores, fault policy. Stacks come on top: cores x (handler + idle).

| CPU | Cores, backend | Kernel | Arch | RAM (bss) | `.kw_shared` |
|---|---|---|---|---|---|
| Cortex-M0 / M0+ | 1 UP | 13,286 | 2,071 | 2,232 | 0 |
| | 2 SWLOCK | 15,588 | 2,733 | 2,736 | 28 |
| | 4 SWLOCK | 15,600 | 2,757 | 3,640 | 44 |
| | 4 SYNCLOCK | 15,460 | 2,757 | 3,640 | 8 |
| | 16 SWLOCK | 15,584 | 2,757 | 9,064 | 140 |
| Cortex-M3 | 1 UP | 12,862 | 2,610 | 2,232 | 0 |
| | 2 / 4 NATIVE | 14,844 / 14,824 | 3,570 / 3,606 | 2,736 / 3,640 | 4 |
| | 4 SWLOCK | 15,132 | 3,322 | 3,640 | 44 |
| Cortex-M4, soft float | 1 UP | 12,868 | 2,640 | 2,232 | 0 |
| Cortex-M4F | 2 SWLOCK | 15,150 | 3,362 | 2,736 | 28 |
| Cortex-M7, caches | 1 UP / 4 SWLOCK | 12,874 / 15,156 | 2,844 / 3,468 | 2,232 / 3,640 | 0 / 44 |
| Cortex-M7F, caches | 2 SWLOCK | 15,164 | 3,478 | 2,736 | 28 |

An image contains only what it refers to: `smp_demo` with 8 priority levels is 9,076 of code on `ref_m0` (2 cores), 9,076 on `ref_m3` (4 cores), 8,876 / 8,888 on M4F / M7F, 6,672 on the one-core derivative; 8,024 / 7,992 with
LTO; BL0's part (reset, parking, relay, vectors of 32 lines) is about 430 with a `main()` of a few lines, of which 192 are the ROM table [M, linked images]. RISC-V: not measured; estimate about 15 % above Cortex-M3.

| Part (M0 / M3) | Bytes |
|---|---|
| guard with turn word: lock 116 / 116, unlock 64 / 60 | 180 / 176 |
| `kw_atomic_rmw` 76, `_cas_val` 68, `_tas` 60, `_load` 8, `kw_spin_acquire` 26 | 238 / 236 |
| reset, parking, start of a core (4 cores) | 246 / 276 |
| vector table and entry | 208 / 208 |
| switch and fault entry | 76 / 50 |
| stacks, start, tick, idle, delay | 256 / 288 |
| interrupt lines (1 / several cores) | 152, 472 / 140, 454 |
| fault record and kill path; policy; text (ARMv7-M decodes CFSR) | 298, 204, 883 / 290, 200, 1,434 |
| start handshake; self-test | 114, 240 / 122, 228 |
| `kw_smp.c` (1 / 4 cores) | 64, 368 / 62, 344 |
| functions for the loader, one / four cores (M0: at most 600, sh-16) | 472 / 456, 586 / 606 |

RAM per core: 192 + 8 x priority levels + 24 (call flag 4, two guard flags 8, gate 12) + stacks.

What the review cost, in the kernel of the table above (M0, one core / four cores) [M]: 58 / 122. In parts: the stack scan in slices 56 / 64; the scan of woken waiters 16 / 12; `kw_wait_block()` with
mutex, read-write lock and pipe -20 / +6; the timer status 14 / 8; `resched_core()` -8 / +8; the order of going online 0 / 24. In the architecture part 0 / 14 (the cross-call of the sync, boot context).

---

## 8. Requires from other areas

| From | Needed |
|---|---|
| tree-build | `kwtest.py`: a step in which the CPU time of the test did not move is not counted, up to a hard limit in wall-clock time (1.3, point 9), and a mode that expects a failure or a time-out, for the negative controls of 6.2; `SOURCES_IF <option>=<value>`; `KW_PINS_ONE_CORE` with `KW_CFG_IRQ_CORE=0`; `kw_autoconf.h` forced into C and assembly, with exactly one of `KW_IMAGE_BL0`, `KW_IMAGE_BL1`, `KW_IMAGE_FIRMWARE`, and `KW_CPU_KIND`; include path `arch/<arch>/include`, the SoC chain, then `<root>/soc`; `arch_kernel` and `arch_common` in the component lists of firmware and host images, never in BL0 / BL1; sections `.kw_vectors`, `.kw_hstack`, `.kw_noinit`, `.kw_shared` and the symbols of `kw/linker.h`; `KW_USED`, `KW_NOINIT`, `KW_ARCH_SHARED_DATA`; `kw_cpu_ptr()`, `KW_CORE_MASK_ALL` (step F0) |
| tree-build, until F3 | the stand-in facts also need `KW_DT_IRQ_PRIO_BITS`, `KW_DT_IPI_IRQ`, `KW_DT_IPI_IRQ_PRIO`, `KW_DT_IPI_REG_BASE` for boards with several cores; else work package 5 waits for F3 |
| devicetree | in every image that has a board file: `KW_DT_NUM_CPUS`, `KW_DT_DATA_RAM_BASE`, `KW_DT_IRQ_LINES`, `KW_DT_NUM_IRQS`, `KW_DT_IRQ_PRIO_BITS` (Arm), `KW_DT_IRQ_PRIO_LEVELS`, `KW_DT_IRQ_PRIO_MIN` and, from the node labelled `ipi`, `KW_DT_IPI_IRQ`, `_IRQ_PRIO`, `_REG_BASE`; numbers without suffix. The generator refuses an IPI line that is not the least urgent. `/cpus` names the core without the FPU, `arm,cortex-m4` and `arm,cortex-m7`, in the placeholder `soc.dtsi` and in its example of a derived chip (1.3, point 5). An ARMv6-M ROM no longer needs `KW_DT_IRQ_LINES` |
| driver core | `void kw_irq_dispatch(uint32_t line)`: handler context, core `KW_CFG_IRQ_CORE`, bounded time; `kw/drv_arch.h` with the prototypes of 3.1; `kw/kw_err.h` included by `kw/kw.h` |
| `kw_sim_bus.c` | 3.8; the integrator makes it the source of `arch` on `sim` and takes `kw_arch_busy_wait()` out of the port with F3 (tree-build 4.4); the storm limit should count the deliveries of a line without a new `kw_sim_irq_raise()` between them, not every delivery (1.3, point 17) |
| boot area | `uint32_t` field for `KW_BOOT_SHARE_VERSION` in `struct kw_boot_info`, at a place that never moves (proposal: its first word), written by BL0; the check in BL1 and in the firmware before `kw_arch_start_secondaries()`; optionally a strong `void kw_boot_exception(void)`; `kw_arch_dcache_clean()` on the block before a reset that the firmware asks for through `req[]` (3.6) |
| BL0's `main()` | jumps to an image with interrupts masked, through its vector table's word 1; the image sets its own stack |
| timer area | on Arm with tickless: `KW_SOC_HAS_SHARED_COUNTER`, `kw_soc_clock_ticks()`, `kw_soc_alarm_set()`, `kw_soc_clock_start()` (its call in `kernel/kw_kernel.c`, 4.7, comes with package W8 of bus-class; INT-02) |
| modules | `KW_MODULE_BUILD` = 1 on module compile lines; `kw_arch_cpu.h` of the CPU in the SDK (without `kw_soc.h` it offers `kw_arch_mb()`, `KW_ARCH_CACHE_LINE` and the types of `kw.h` [M]); purge calls every tick until two passes in a row find nothing; `kw_atomic_load`, `kw_atomic_rmw`, `kw_atomic_cas_val` as lines of the group `kernel` (thin-layers); the contract of `kw_thread_scan_range()` as in 3.10: woken waiters count, but the owner of a mutex of the range and a caller that does not wait are the business of the pin count, which modules 4.5 and 8 must say; the budget of 600 B (sh-16) |
| isolation | `kw_arm_svc` (vector 11) with `KW_CFG_USERSPACE` |
| every firmware `main()` | `kw_kernel_init()`, creation of threads, `kw_arch_start_secondaries()`, `kw_kernel_start()`: no thread runs before the last call (4.7) |

---

## 9. Work packages (step F4)

State before: F0 to F2 merged; `arch/sim/kw_arch_sim.c` as the integrator's first commit of F3 leaves it. Every package ends with all host suites green. The order follows what each package needs
to compile. Of the states between the packages none was built here: the reference tree is the state after package 8.

| # | Content | Needs | Files owned | Done when |
|---|---|---|---|---|
| 0 | model checker | - | `tests/emu/kwlockmc.*`, its line in `tests/kernel/CMakeLists.txt` (6.1) | table of 4.3; `arch.lockmc` green |
| H | headers and options, by the integrator. The final `kw/kw_arch.h` (3.1); the option blocks and rules of section 5 (`KW_CFG_CLOCK_HZ` stays until package 6 has removed its last users in the Arm port of today); in the three `kw_arch_cpu.h` of today (Arm, RISC-V, simulation) the typedef of `kw_key_t` goes (the simulation used `int`) and the names that the kernel is about to use come in with the text of 3.2, 3.8 and 3.11: `KW_ARCH_KEY_UNMASKED`, `KW_ARCH_STACK_ALIGN`, `KW_ARCH_STACK_MIN_WORDS`, `KW_ARCH_CACHE_LINE`, `KW_ARCH_BUSY_CYCLES_MIN`, `kw_arch_load()`, `kw_arch_store()`, `kw_arch_mb()` | F2 | `include/kw/kw_arch.h`, `include/kw/kw_config.h`; the three headers until packages 3, 6 and 7 rewrite them | host suites green; no object of `ref_m3` changes its code |
| 1 | tests first: `regress` on today's kernel | F2 | `tests/kernel/test_regress.c` | on the kernel after F2 the tests of (a) to (f) fail or hang [M]; kept out of `check` until 2 |
| 2 | the defects (a) to (h) on compiler atomics, `kw_noblock()`, the helpers of the waiter count, the semaphore on its own lock: the hunks marked `[2]` in 4.13, and the text given there | H, 1 | `kernel/kw_{kernel,sync,ipc,heap,work}.c`, `kw_internal.h`, `kw.h` | `regress` green on NATIVE with 1, 2, 4, 16 cores and tickless |
| 3 | simulation: token, delivery of lines, lock-cell model | H, bus of F3 | `arch/sim/kw_arch_sim.c`, `arch/sim/include/*`, `soc/sim/kw_soc.h`, `tests/kernel/test_arch.c` with `test_masking` and `test_lines` | both tests green; the control without token fails |
| 4 | atomic header, emulation, both guards, ticket lock, `kw_smp.c`, one-core forks, `kw_fw.c`: the hunks marked `[4]`. After it no kernel file holds a compiler atomic | 2, 3 | `include/kw/kw_atomic.h`, `arch/common/kw_{guard.h,atomic_emul.c,swlock.c,synclock.c}` and the component (without `kw_smp_start.c`), every file of `kernel/`, `subsys/fw/kw_fw.c`, `tests/build/order_patterns.*`; adds `test_semantics`, `test_parallel`, `test_set_against_add` to `test_arch.c` | these three tests; all backend variants green; the control without barriers fails; the bans on compiler atomics are switched on |
| 5 | reset, parking, gate, vectors, interrupt entry and lines, SoC files | 4 (F3, or stand-in facts for several cores) | `include/kw/boot_share.h`, `arch/arm/kw_arm_{reset,start,vectors}.S`, `kw_arm_boot.c`, `kw_arm_irq.c`, `arch/common/kw_smp_start.c` and its line in the component, `soc/{emu_m0,kwref_arm*}/*`, samples, board files, `tests/target/{layout,kernel}/*`, `tests/emu/kernel/*` | CTest on `emu_m0`: whole kernel, start scenarios, saturation, conformance, set race, `sync`, `ipi`, `first`, `boot`, missing tick core; layout on `emu_m0` and `emu_m0_s` |
| 6 | switch, FPU, faults, MPU, caches, the final Arm header | 4; one branch with 5 | `arch/arm/include/kw_arch_cpu.h`, `kw_arm_{port,fault,fault_text,mpu,cache}.c`, `kw_arm_v{6,7}m.S`, `kw_arm_scs.h`, `kernel/kw_fault.c`, `include/kw/kw_fault.h`; deletes `KW_CFG_CLOCK_HZ`; board `emu_m0p` (6.3) | `app.c` on `emu_m0`; the stack guard test registered and green; all boards link and pass the lint |
| 7 | RISC-V text | 4 | `arch/riscv/*`, `soc/kwref_rv32/*` | front end and interpreter |
| 8 | functions for the loader, names as copies, `kw_wait_block()`, the timer status: the hunks marked `[8]` | 4 | `kernel/kw_{kernel,sync,ipc,work}.c`, `kw_internal.h`, `kw.h`, `kw_work.h`, `subsys/shell/kw_shell.c` (two lines); adds `test_module_range`, `test_scan_*`, `test_two_callbacks`, `test_thread_list` to `test_arch.c` | these tests; at most 600 B on M0; `t_work`, `t_dwork`, `t_wq` of the modules area |
| TL2 | (thin-layers, 13:25) now: `kw_ring_span()`, `kw_ring_skip()` and the word copies of `lib/libc/string.c`. After the last package above and before the review of F3/F4: the forms of D31, the UP form of the atomic functions, the check of functions that only pass on, the examination of D32 | 0 to 8; `kw_export.h` of TL3a | `kernel/kw_{kernel,ipc}.c`, `kw_internal.h`, `kw.h`, `kw_atomic.h`, `arch/common/kw_atomic_emul.c`, `lib/libc/string.c` | every suite and backend green; key files of `emu_m0` and `emu_m0_s` equal in the common names; a report on D32 |

0, H and 1 can start together; 3 beside 2; 5 with 6, 7 and 8 beside each other after 4. 5 and 6 together make the first Arm images: one branch, two people. Shared files with one integrator: `include/kw/kw_config.h`,
`cmake/kw_{test,config}.cmake`, `include/kw/kw.h`, `kernel/kw_kernel.c`, `kernel/kw_internal.h`, `tests/kernel/test_arch.c`, `subsys/shell/kw_shell.c`. `regress` and `arch` replace nothing; no existing check changes its text.

---

## 10. Needs confirmation (hardware owner; the default used is in brackets)

1. Synclock: register interface, number of cells, what a failed try does? [one cell, stub]
2. May the lowest-numbered contender keep its flag (asymmetric protocol + turn word) instead of "everybody gives up"? [yes; the literal form livelocks when cores run in step and stays an option]
3. Does the bus have a global exclusive monitor, so that LDREX / STREX work between cores on M3 / M4 / M7? If it has: use them, or the synclock all the same? [unknown: software lock]
4. Does the RAM store neighbouring bytes and halfwords independently when different cores write them at the same time? The kernel needs it, as every C program does: `abort_req` (written by the core that scans) lies beside `mutexes` (written by the thread itself), `slice_left` (tick handler) beside `prio` and `base_prio` (other cores), and the driver core has such fields too. [assumed yes for data. Only the lock flags are words all the same; bytes there would save 24 B with 4 cores]
5. May DMB be dropped between M0 / M0+ / M3 / M4 cores? [no; it would save 132 B]
6. Largest and usual number of cores? [1 to 32; boards 2, `ref_m3` 4]
7. How does a core learn its number before it has a stack, how is the IPI raised and acknowledged, how is a core released? [placeholder registers in the block of the node `ipi`]
8. Is it acceptable that a core may wait without bound for an object spinlock while others saturate it? [yes]
9. What should the other cores do when one core stops or is reset alone? [watchdog reset of all cores together]
10. RISC-V core: extensions, vectored-only `mtvec` and its alignment, PLIC contexts, CLINT layout? [RV32IMC, table for both modes, 64 bytes, standard layouts]
11. How deep do device handlers nest, and how much stack do they need? [512 B per core with one priority level of device lines (184 B for its handlers), 216 B more per further level; INT-04]
12. Is `kw_sem_t` growing by 4 B acceptable for the closed lifetime defect? [yes]
13. Who provides a board or an emulator for the first run of ARMv7-M code? [owner]
14. Will one ROM serve derived chips with more interrupt lines or more cores? [lines: yes, the ROM table of a Cortex-M0 has all 32 lines of the architecture, 4 B per line that the chip lacks. Cores: no, the parking loop is built for its own chip's number; cores that the ROM does not know stay parked]
15. Are errata known today that need a register write on EVERY core at start? [none known; the hook for them exists: `kw_soc_core_init()`, 0 B while empty]
16. Is there a write buffer between a core and the shared RAM that a DMB of that core does not drain? [no: a store that DMB has completed is visible to every core]
