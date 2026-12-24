<!-- Generated: tests/emu/paths/test_paths.py --doc (target doc-paths). Do not edit. -->
# Cost of the most frequent calls

Measured on the simulator `scripts/kwemu`: zero wait states, nobody else active, `-Os`, arm-none-eabi-gcc (Arm GNU Toolchain 13.3.Rel1 (Build arm-13.24)) 13.3.1 20240614. No chip was used.
A path is everything from the set-up of the arguments in the caller to the instruction behind the return.

- **Cycles**, **Masked** (the longest stretch with interrupts masked, in cycles), **Bytes** (all functions on the way).
- **Jumps** through a pointer, **Locks** (outermost lock sections) and **State reads** (of the state object of the device)
  are exact numbers: the test `emu.paths` fails when one of them changes.

The cycles of the Cortex-M3 are those of its manual. Where that gives a range they are nearly always its upper end, and
the refill after a taken branch is an estimate: a chip may be a little faster.

## Cycles on all boards

| Path | cortex-m3, one core | cortex-m3, 2 cores, software lock | cortex-m0, one core | cortex-m0, 2 cores, software lock |
|---|---|---|---|---|
| kw_irq_lock+unlock | 9 | 21 | 13 | 27 |
| kw_spin_lock+unlock | 9 | 148 | 13 | 201 |
| kw_thread_self | 4 | 36 | 4 | 44 |
| kw_atomic_inc | 16 | 134 | 20 | 188 |
| kw_sem_give | 37 | 178 | 47 | 234 |
| kw_sem_take | 37 | 183 | 50 | 248 |
| kw_mutex_lock+unlock | 114 | 421 | 140 | 561 |
| kw_msgq_send+recv 16 B | 289 | 568 | 319 | 697 |
| wake and back | 1183 | 3211 | 1656 | 4440 |
| one-jump class call | 21 | 21 | 21 | 21 |
| line to handler | 38 | 38 | 62 | 62 |
| kw_spin_lock+unlock, module | 30 | 152 | 34 | 203 |
| kw_sem_give, module | 39 | 180 | 48 | 235 |
| kw_mutex_lock+unlock, module | 118 | 425 | 142 | 563 |
| one-jump class call, module | 25 | 25 | 37 | 37 |
| import of a module, extra | 2 | 2 | 1 | 1 |

## emu_m3_s: cortex-m3, one core

| Path | Cycles | Masked | Bytes | Jumps | Locks | State reads |
|---|---|---|---|---|---|---|
| kw_irq_lock+unlock | 9 | 2 | 16 | 0 | 1 | 0 |
| kw_spin_lock+unlock | 9 | 2 | 16 | 0 | 1 | 0 |
| kw_thread_self | 4 | 0 | 12 | 0 | 0 | 0 |
| kw_atomic_inc | 16 | 9 | 28 | 0 | 1 | 0 |
| kw_sem_give | 37 | 17 | 74 | 0 | 1 | 0 |
| kw_sem_take | 37 | 14 | 76 | 0 | 1 | 0 |
| kw_mutex_lock+unlock | 114 | 31 | 252 | 0 | 2 | 0 |
| kw_msgq_send+recv 16 B | 289 | 107 | 624 | 0 | 2 | 0 |
| wake and back | 1183 | 289 | 1444 | 0 | 7 | 0 |
| one-jump class call | 21 | 0 | 28 | 1 | 0 | 0 |
| line to handler | 38 | 0 | 104 | 2 | 0 | 0 |
| kw_spin_lock+unlock, module | 30 | 12 | 50 | 2 | 1 | 0 |
| kw_sem_give, module | 39 | 17 | 78 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 118 | 31 | 260 | 2 | 2 | 0 |
| one-jump class call, module | 25 | 0 | 38 | 2 | 0 | 0 |
| import of a module, extra | 2 | 0 | 4 | 1 | 0 | 0 |

## emu_m3: cortex-m3, 2 cores, software lock

| Path | Cycles | Masked | Bytes | Jumps | Locks | State reads |
|---|---|---|---|---|---|---|
| kw_irq_lock+unlock | 21 | 8 | 30 | 0 | 0 | 0 |
| kw_spin_lock+unlock | 148 | 129 | 282 | 0 | 1 | 0 |
| kw_thread_self | 36 | 18 | 30 | 0 | 0 | 0 |
| kw_atomic_inc | 134 | 94 | 264 | 0 | 0 | 0 |
| kw_sem_give | 178 | 141 | 338 | 0 | 1 | 0 |
| kw_sem_take | 183 | 141 | 346 | 0 | 1 | 0 |
| kw_mutex_lock+unlock | 421 | 171 | 516 | 0 | 2 | 0 |
| kw_msgq_send+recv 16 B | 568 | 236 | 886 | 0 | 2 | 0 |
| wake and back | 3211 | 853 | 2750 | 0 | 4 | 0 |
| one-jump class call | 21 | 0 | 28 | 1 | 0 | 0 |
| line to handler | 38 | 0 | 104 | 2 | 0 | 0 |
| kw_spin_lock+unlock, module | 152 | 131 | 290 | 2 | 1 | 0 |
| kw_sem_give, module | 180 | 141 | 342 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 425 | 171 | 524 | 2 | 2 | 0 |
| one-jump class call, module | 25 | 0 | 38 | 2 | 0 | 0 |
| import of a module, extra | 2 | 0 | 4 | 1 | 0 | 0 |

## emu_m0_s: cortex-m0, one core

| Path | Cycles | Masked | Bytes | Jumps | Locks | State reads |
|---|---|---|---|---|---|---|
| kw_irq_lock+unlock | 13 | 4 | 16 | 0 | 1 | 0 |
| kw_spin_lock+unlock | 13 | 4 | 16 | 0 | 1 | 0 |
| kw_thread_self | 4 | 0 | 12 | 0 | 0 | 0 |
| kw_atomic_inc | 20 | 11 | 28 | 0 | 1 | 0 |
| kw_sem_give | 47 | 20 | 74 | 0 | 1 | 0 |
| kw_sem_take | 50 | 18 | 80 | 0 | 1 | 0 |
| kw_mutex_lock+unlock | 140 | 37 | 256 | 0 | 2 | 0 |
| kw_msgq_send+recv 16 B | 319 | 118 | 644 | 0 | 2 | 0 |
| wake and back | 1656 | 429 | 1596 | 2 | 7 | 0 |
| one-jump class call | 21 | 0 | 28 | 1 | 0 | 0 |
| line to handler | 62 | 0 | 104 | 3 | 0 | 0 |
| kw_spin_lock+unlock, module | 34 | 14 | 50 | 2 | 1 | 0 |
| kw_sem_give, module | 48 | 20 | 78 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 142 | 37 | 264 | 2 | 2 | 0 |
| one-jump class call, module | 37 | 0 | 42 | 2 | 0 | 0 |
| import of a module, extra | 1 | 0 | 4 | 1 | 0 | 0 |

## emu_m0: cortex-m0, 2 cores, software lock

| Path | Cycles | Masked | Bytes | Jumps | Locks | State reads |
|---|---|---|---|---|---|---|
| kw_irq_lock+unlock | 27 | 11 | 30 | 0 | 0 | 0 |
| kw_spin_lock+unlock | 201 | 179 | 282 | 0 | 1 | 0 |
| kw_thread_self | 44 | 22 | 30 | 0 | 0 | 0 |
| kw_atomic_inc | 188 | 141 | 264 | 0 | 0 | 0 |
| kw_sem_give | 234 | 188 | 340 | 0 | 1 | 0 |
| kw_sem_take | 248 | 192 | 350 | 0 | 1 | 0 |
| kw_mutex_lock+unlock | 561 | 228 | 534 | 0 | 2 | 0 |
| kw_msgq_send+recv 16 B | 697 | 296 | 904 | 0 | 2 | 0 |
| wake and back | 4440 | 1234 | 2986 | 2 | 4 | 0 |
| one-jump class call | 21 | 0 | 28 | 1 | 0 | 0 |
| line to handler | 62 | 0 | 104 | 3 | 0 | 0 |
| kw_spin_lock+unlock, module | 203 | 180 | 290 | 2 | 1 | 0 |
| kw_sem_give, module | 235 | 188 | 344 | 1 | 1 | 0 |
| kw_mutex_lock+unlock, module | 563 | 228 | 542 | 2 | 2 | 0 |
| one-jump class call, module | 37 | 0 | 42 | 2 | 0 | 0 |
| import of a module, extra | 1 | 0 | 4 | 1 | 0 | 0 |
