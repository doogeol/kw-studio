# Crash record, update and recovery: four open problems

Kairos Works (kw). Design decision for kw-rtos, 2026-12-25. Status: decided, not implemented. Written against
`the kw-rtos tree` as of kw-studio commit `7c3295b`. No source was edited; nothing was compiled or run.

Tags: [V] read in the source named, [E] estimate of this note, [A] assumption to confirm. Sizes are Cortex-M3, Thumb-2, `-Os`.

Files: `subsys/diag/kw_crash.c` (C), `subsys/diag/kw_recovery.c` (R), `subsys/boot/kw_update.c` (U), `include/kw/crash.h`,
`include/kw/recovery.h`, `include/kw/update.h`. Only kw-rtos is touched; kw-rom and kw-bl1 have none of this code.

## 0 Result in one table

| # | Claim | Checked | Decision | Code | RAM |
|---|---|---|---|---|---|
| 1 | A crash that is survived during the read-back is overwritten | true, and wider than reported | fix: read by way of the stack, copy under the claim | about +80 B [E] | 0 static; `KW_CFG_CRASH_SIZE` bytes of stack in the read-back only |
| 2 | One saved copy: a power cut in erase or write loses old and new | true | not fixed, documented | 0 | 0 |
| 3 | A thread ended with an update open: `KW_EBUSY` until reset | true | fix: `kw_update_abort(NULL)` | about +4 B [E] | 0 |
| 4 | `kw_recovery_act()` without a record is not counted | true | fix: `kw_crash_set_action()` counts a run that ends without a record | about +36 B [E] | 0 |

## 1 Read-back against a crash

### 1.1 What the code does [V]

C 376..386: with no record in RAM, `kw_crash_sync()` saves the ledger word, lets the storage device read `KW_CFG_CRASH_SIZE`
bytes straight into the area, puts the ledger word back, and sets the magic to 0 if the result is no record. Nothing tells a
fault handler that the area is in use, and nothing can stop the device.

1. **The claim.** A thread faults during the read and is ended (`KW_RECOVER_KILL`, `KW_RECOVER_UNLOAD`). Its record is written
   and sealed; the rest of the read then overwrites it. RAM ends with the old record, or with a mix that C 379..380 turns into
   "no record". True.
2. **Wider: every start, not only after a saved crash.** The read happens whenever RAM holds no record, that is in nearly every
   start of a healthy device with `KW_CFG_CRASH_SAVE=1`. The window is one partition read at start-up, the time when faults of a
   new image are most likely.
3. **Wider: a crash that ends the run.** With a storage driver that uses DMA (`KW_CFG_MMC_DMA`), or with the reader on another
   core, the device keeps writing the area after the handler has sealed its record and until the reset. The record is destroyed,
   and so is the ledger word, which is the last word of the same read: the stored copy's ledger (`counted` = 0) replaces the one
   the handler has just counted. A firmware that faults in this window at every start resets for ever and never reaches
   `KW_RECOVERY_LAST`.
4. **Same lines, two more.** A reset between the end of the read and C 378 leaves the stale ledger of the stored copy in RAM.
   C 380 (`TAIL->magic = 0` after a failed or useless read) erases a record that a crash sealed a moment earlier.

### 1.2 Decision

The device never writes the area. The copy is read into a buffer on the stack, checked there, and copied into the area by the
CPU under the area's own claim, and only if no crash has sealed a record since the call looked at RAM. A crash during the read
keeps its record and its count; it is the newer one, and the old one is still in the partition until the next
`kw_crash_sync()` stores the new one over it. The ledger word is never taken from the copy.

Rejected:

- **No RAM: keep the read into the area, detect the crash afterwards and say "no record".** Costs nothing, but item 3 stays:
  record and count of a crash that ends the run are lost with DMA or a second core, in a window that every start has.
- **A static buffer.** Up to 1024 bytes for good, for a function that runs once per start.
- **Pieces of one unit.** 64 bytes of stack on a NOR flash instead of 256, but 512 on an eMMC anyway, and the check of the
  record would have to work across pieces. More code for the default case only.
- **A flag that makes fault handlers wait for the reader.** A handler cannot wait for a thread.

Cost [E]: about 80 bytes of code; no static RAM; `KW_CFG_CRASH_SIZE` bytes (256 by default, 512 for an eMMC) plus about 24 on
the stack of the caller, only in the read-back path (`noinline`, so the store path with its erase does not carry them);
interrupts are masked for one `memcpy` of the area (about as long as the capture itself masks them), and only in a start that
really brings a record back.

Limit that stays, more than one core only: while the reader holds the claim for that `memcpy`, a crash on another core loses its
claim and writes no record (the rule for two crashes at once, C 167..196). With 4.2 its run is still counted.

### 1.3 Instructions, `subsys/diag/kw_crash.c`

**a.** Replace `kw_crash_get()` (C 128..143) by a function with a base and a limit, and a wrapper:

```c
/* The record whose tail ends at `top`, of at most `max` bytes: in RAM, or in a copy of the area. */
static const struct kw_crash_head *record_below(uintptr_t top, uint32_t max, uint32_t *size)
{
    const struct kw_crash_tail *t = (const struct kw_crash_tail *)(top - sizeof(struct kw_crash_tail));
    uint32_t n = t->size;
    const uint8_t *start;

    if ((t->magic != KW_CRASH_NEW && t->magic != KW_CRASH_SAVED) || t->format != 1u || n < KW_CRASH_MIN || n > max ||
        (n & 3u) != 0u)
        return NULL;
    start = (const uint8_t *)(top - sizeof(t->ledger) - n);
    if (kw_crc32(0u, start, n - 8u) != t->crc)      /* up to the CRC itself */
        return NULL;
    if (size != NULL)
        *size = n;
    return (const struct kw_crash_head *)(const void *)start;
}

const struct kw_crash_head *kw_crash_get(uint32_t *size)
{
    return record_below(KW_CRASH_TOP, KW_CRASH_MAX, size);
}
```

The limit matters: a stored tail that names more bytes than the copy has must not make the CRC read below the buffer.

**b.** In front of `kw_crash_sync()`, new:

```c
/* RAM holds no record: the copy comes back by way of the stack. The device never writes the area, so a crash during the read
 * keeps its record and its count, with a DMA at work and on another core too. Under the claim the copy goes in only if no
 * record was sealed meanwhile: that one is the newer. Not the ledger: the count belongs to this start. */
static __attribute__((noinline)) int load_area(const struct kw_partition *p, uint32_t count)
{
    uint32_t copy[KW_CFG_CRASH_SIZE / 4u], key, me;
    uintptr_t top = (uintptr_t)copy + sizeof(copy);
    int r = kw_part_read(p, 0u, copy, count);

    if (r != KW_OK || record_below(top, KW_CFG_CRASH_SIZE - sizeof(TAIL->ledger), NULL) == NULL)
        return r;
    ((struct kw_crash_tail *)(top - sizeof(struct kw_crash_tail)))->magic = KW_CRASH_SAVED;     /* outside the CRC */
    key = kw_arch_irq_save();               /* a thread stays on its core, whose claim it holds */
    me = kw_core_id();
    if (claim(me)) {
        if (saving) {
            memcpy(AREA, copy, KW_CFG_CRASH_SIZE - sizeof(TAIL->ledger));
            ledger_set(kw_crash_resets(), counted, 127u);       /* nobody knows how many starts ago; and to RAM */
        }
        kw_smp_mb();
        writing[me] = 0;
        claims[me] = 0;
    } else if (verdict[me] == LOST) {
        verdict[me] = UNDECIDED;            /* another core writes a record right now: nothing to bring back */
    }
    kw_arch_irq_restore(key);
    return KW_OK;
}
```

**c.** `kw_crash_sync()` (C 349..387) becomes:

```c
int kw_crash_sync(void)
{
    const struct kw_partition *p;
    const struct kw_crash_head *h;
    uint32_t count, erase;
    int r = crash_part(&p, &count, &erase);

    if (r != KW_OK)
        return r;
    saving = 1;                             /* before the look at RAM: seal() clears it, whichever way this call goes */
    kw_smp_mb();
    h = kw_crash_get(NULL);
    if (h == NULL) {
        r = load_area(p, count);
    } else if (TAIL->magic != KW_CRASH_SAVED) {
        if ((uintptr_t)h < (uintptr_t)AREA) {       /* of an image with a larger area: its end alone is no record */
            r = KW_ENOSPC;
        } else {
            r = store_area(p, count, erase);
            if (r == KW_OK && saving) {
                TAIL->magic = KW_CRASH_SAVED;       /* outside the CRC */
                kw_smp_mb();
                /* A crash on another core right now: it clears the flag, then writes its magic. Whichever of the two stores
                 * is the last one, its record counts as new. */
                if (!saving && TAIL->magic == KW_CRASH_SAVED)
                    TAIL->magic = KW_CRASH_NEW;
            }
            SYNC();
        }
    }
    saving = 0;
    return r;
}
```

Gone on purpose: the save and restore of `TAIL->ledger`, the read into `AREA`, and `TAIL->magic = 0` after a read that brought
nothing (RAM held no record before, and holds none or a newer one now). The comment at the definition of `saving` (C 61)
becomes: "1: no record was sealed since kw_crash_sync() looked at RAM".

Why this is enough. One core: `saving = 1` comes before the look at RAM, `seal()` clears it (C 156), and the test and the
`memcpy` run with interrupts masked, so a record sealed at any time after the look is seen. More cores: a capture that is in
progress on another core holds `claims[]`, so the reader loses the claim; a capture that is over has sealed, and where its
`saving = 0` raced with the reader's `saving = 1` its claim still stands (a run that ends) or `kw_crash_set_action()` has
sealed once more (a crash that was survived). `claim()` failing because `claims[me]` was set before leaves the verdict alone.

### 1.4 Tests, `tests/subsys/diag/test_crash.c`

Stand-in `kw_part_read()`: (i) `CHECK` that `[buf, buf + count * unit)` does not touch `kw_crash_host_area`; (ii) a hook
`read_during`, called after the bytes are in `buf`, like `store_during`; (iii) return through `stored()`, so that
`store_reset_at` can hit a read. All existing checks of `check_save()` and `check_reset_in_save()` must pass unchanged.

- T1.1 The device never gets the area: check (i) holds in every test of the file, NOR and block geometry, and `crash_big.c`.
- T1.2 Survived crash during the read-back. Partition holds record A (pc 0x20001000). `env_power_on(0x5A)`, start;
  `read_during` = fault B (pc 0x20002000) with `KW_RECOVER_KILL`. `kw_crash_sync() == KW_OK`; the record is B whole
  (`regs_of()[6]`), magic `KW_CRASH_NEW`, `age() == 0`, `kw_crash_resets() == 0`. A second `kw_crash_sync()`: magic
  `KW_CRASH_SAVED`. Power-on, start, sync: the record is B.
- T1.3 Crash that ends the run during the read-back: `read_during` = fault B, `kw_crash_set_action(KW_RECOVER_RESET)`, then
  the reset by `longjmp`. After `start(KW_BOOT_RESET_SOFTWARE)`: the count is 1, the record is B whole and
  `KW_CRASH_NEW`, the area equals `env_ram_area`; sync stores B.
- T1.4 Reset in the read with a stored copy whose ledger differs from that of RAM (`store_reset_at` on the read): every byte
  of the area, the ledger word included, is as before the call; `start(KW_BOOT_RESET_WATCHDOG) == 1`.
- T1.5 Nothing to bring back: a read that fails (`KW_EIO`), an erased partition and a copy with a wrong CRC each leave every
  byte of the area unchanged; no record; the result is that of the read (`KW_EIO`, `KW_OK`, `KW_OK`).
- T1.6 A stored tail with a good magic and `size` = `KW_CFG_CRASH_SIZE` (more than the copy holds): no record, area unchanged,
  no read outside the buffer (the sanitizer variant, where the tree has one).
- T1.7 More than one core, the partition holds a good record A in (a) and (b). (a) `read_during` sets `claims[1] = 1`, `verdict[1] = OWNER`: `KW_OK`, area unchanged,
  `verdict[0] == UNDECIDED`, `claims[0] == 0`, `writing[0] == 0`. (b) The reader as core 1 with `claims[0] = 1`: the same.
  (c) After a read-back that succeeded `claims[me]` and `writing[me]` are 0, and a fault on either core writes a record
  without `KW_CRASH_F_LATER`.
- T1.8 More than one core, 1000 rounds in the form of `race()`: one host thread brings record A back while another, as a
  second core, faults with `KW_RECOVER_KILL` (pc of B). After every round the record is A whole with `KW_CRASH_SAVED` or B
  whole with `KW_CRASH_NEW`; never none, never a mix.
- Negative control (`tests/subsys/diag/CMakeLists.txt`, variant c01, `EXPECT FAIL`): `kw_diag_defect(crash_load_blind
  kw_crash.c "        if (saving) {\n            memcpy(AREA" "        if (1) {\n            memcpy(AREA")`. T1.2 must fail.

## 2 One saved copy

### 2.1 What the code does [V]

`store_area()` (C 338..345): erase from unit 0, write the area at unit 0, sync. One place. A record that is `KW_CRASH_NEW` in
RAM replaces an older saved one; a cut of the power between the start of the erase and the end of the write leaves neither:
the old one is erased or half overwritten, the new one was in RAM. True. A reset in the same window loses nothing: RAM keeps
the record as `KW_CRASH_NEW` and the next start stores it again (tested, `check_reset_in_save()`).

### 2.2 Decision: not fixed, documented

1. **A second copy cannot save the new record.** Until the write is complete the new record exists in RAM only, and the power
   takes it, with one copy or with two. What a second copy would keep is the old record, which this very call was about to
   discard, and which then reads as the latest crash of the device.
2. **The window is short and comes once per crash**: one erase block and one write of at most 1024 bytes on a NOR flash, one
   or two blocks on an eMMC, in the first start after the crash.
3. **Price of two copies**: a second erase block in the partition (4 KiB of NOR flash), a sequence number in the stored
   format (boards, `scripts/kwcli/crash.py`), about 120 bytes of code [E] to choose and alternate, and a second read in every
   start.
4. **The count is not involved**: the ledger lives in RAM, and a start after a loss of power counts from 0 by design.
5. **Where it matters there is a way without code [V]**: on an eMMC with `KW_CFG_CRASH_SIZE=512` and
   `KW_CFG_EMMC_RELIABLE=1` the area is a single block, and `kw_part_write()` of a single block is a reliable write
   (`include/kw/kw_config.h` 738..741): after a cut the partition holds the old record or the new one.

### 2.3 Instructions

- `include/kw/crash.h`, comment of `kw_crash_sync()`, add: "There is one copy. A loss of power between the start of the erase
  and the end of the write leaves no record at all: the new one was in RAM, the old one was to be replaced. An eMMC with
  KW_CFG_CRASH_SIZE=512 and KW_CFG_EMMC_RELIABLE=1 keeps the old or gets the new."
- `doc/ops/OPERATING.md`, the paragraph on the partition `crash` (line 167), add in Korean: 저장본은 하나다. 새 기록을 옮기는
  도중(지우기 시작부터 쓰기 끝까지)에 전원이 끊기면 옛 기록과 새 기록이 모두 없어진다. eMMC에서 `KW_CFG_CRASH_SIZE=512`와
  `KW_CFG_EMMC_RELIABLE=1`이면 옛 것이나 새 것 중 하나가 남는다.
- `doc/OPTIONS.md` is generated from `kw_config.h`: add "; with KW_CFG_EMMC_RELIABLE=1 a power cut leaves the old record or
  the new" to the `@kwopt` text of `KW_CFG_CRASH_SIZE` only if the line stays within the generator's limits, else leave it.

### 2.4 Test

T2.1 in `check_save()`, NOR and block geometry: save record A; fault B (another pc), reset, start; the power fails in every
step of the store but the last (`store.fail_at`), then `env_power_on()`: `kw_crash_sync() == KW_OK`, no record (neither A
nor B), `kw_crash_resets() == 0`. Then fault C, reset, start, sync, power-on, sync: the record is C. This pins the limit and
shows that the partition recovers. No code changes for it.

## 3 An update that nobody can end

### 3.1 What the code does [V]

`kw_update_begin()` sets `upd.writer = u` (U 600). Only the holder of `u` can clear it: an error of `kw_update_write()`,
`kw_update_finish()`, or `kw_update_abort(u)` (U 698 compares). A thread that is ended between two calls (it holds no mutex
there, so `kw_fault_hook()` may end it, R 135) leaves `upd.writer` pointing at its `struct kw_update`; from then on
`kw_update_begin()`, `_trial()`, `_revoke()` and `_mirror_bl1()` answer `KW_EBUSY` until a reset. True.

Scope [V]: the default policy resets on a fault of the firmware, so this needs a policy with
`{ KW_CRASH_FAULT, KW_RECOVER_KILL }`. Modules cannot hold an update: only `kw_update_result()`, `kw_update_slot()` and
`kw_update_confirm()` are exported. A thread is never ended inside a call (the mutex), so the slot is always in a state that
the next update can start from. But the update is the way a device in the field gets the fix for the fault that ended the
thread; "until reset" is too long.

### 3.2 Decision

`kw_update_abort(NULL)` gives up the open update whoever holds it. The updater does not learn about threads; the application
that chose to end threads calls it, typically when `kw_update_begin()` says `KW_EBUSY` and it knows that it is the only
updater. Safe by the rules that are there: an owner that is still alive gets `KW_EINVAL` from its next call (U 673, 687), and
the slot has no header, or the one it had if fewer than 512 bytes were taken.

Rejected: remembering the owner thread and freeing by itself (4 bytes of RAM, and a pointer to a thread object that may be
reused); a call from `kw_fault_hook()` (diag would depend on boot, and a handler cannot take the mutex); letting a second
`kw_update_begin()` take over (two live updaters would throw each other out without end).

Limit that stays: the commands `update put` and `update file` keep their own owner (`put.sh`,
`subsys/boot/kw_update_shell.c` 19..24). If the thread of that shell is ended in the middle of an upload, these two commands
answer `KW_EBUSY` until reset; `kw_update_*()` of the application works after `kw_update_abort(NULL)`. Reason: the upload
state is one static object shared by all shells, and freeing it for a second shell while the first may still be feeding
bytes would mix two files; a shell thread that was ended has taken its console with it anyway. No shell word is added.

### 3.3 Instructions

`subsys/boot/kw_update.c`, `kw_update_abort()` (U 698): `if (u == NULL || upd.writer == u)`.

`include/kw/update.h`, comment of `kw_update_abort()`, add: "u NULL: gives up the open update whoever holds it. For an
application whose policy ends threads (KW_RECOVER_KILL): the thread that held the update is gone, and nobody else has its
pointer. A holder that is still alive gets KW_EINVAL from its next call." At `KW_EBUSY` of `kw_update_begin()` add: "(see
kw_update_abort(NULL) if its holder is gone)". `include/kw/recovery.h`, at `KW_RECOVER_KILL`, add: "What the thread had open
stays open: the application cleans up, for an update with kw_update_abort(NULL)."

### 3.4 Tests, `tests/subsys/boot/test_update.c`, in `test_bad_transfers()`

- T3.1 `begin(&u)`, 511 bytes written; `kw_update_begin(&other_u) == KW_EBUSY`; `kw_update_abort(NULL)`;
  `kw_update_begin(&other_u) == KW_OK`; `kw_update_write(&u, ..) == KW_EINVAL`, `kw_update_finish(&u) == KW_EINVAL`;
  `kw_update_abort(&u)` changes nothing (`other_u` still takes bytes); the medium is unchanged (`changes(0) == 0`).
- T3.2 The same after the whole header and some payload were taken: after `kw_update_abort(NULL)` the slot is below
  `KW_UPD_NEW`; `kw_update_revoke()`, `kw_update_mirror_bl1()` no longer say `KW_EBUSY`; a complete update with `other_u`
  ends `KW_UPD_NEW`.
- T3.3 `kw_update_abort(NULL)` with no update open, and before `kw_update_init()`: no effect, no fault.
- Negative control (`tests/subsys/boot/CMakeLists.txt`): `kw_add_update_control(update_control_abort
  "if (u == NULL || upd.writer == u)" "if (upd.writer == u)" OVERLAYS update_boot.overlay.dts)`.

## 4 A run that ends without a record

### 4.1 What the code does [V]

`kw_recovery_act()` (R 74..81) notes the action with `kw_crash_set_action()` and resets with `kw_arch_reset()`. Without a
record of this run `kw_crash_set_action()` returns at C 298 and the ledger is untouched; the next start sees a software reset,
which `kw_crash_boot()` takes for a normal one (C 106..107): the count goes to 0. A loop of such starts never reaches
`KW_RECOVERY_SAFE` or `KW_RECOVERY_LAST`. True.

Who gets there: an application that calls `kw_recovery_act(cause)` by itself, which `include/kw/recovery.h` allows without a
word about a record; any caller after `kw_crash_clear()` in the same run (the command `crash clear`, then a module whose
unload fails, R 121); a core whose capture lost the claim to a crash that was survived on another core (C 292..295). The
callers of the tree itself capture first (`kw_fatal_hook()`, `kw_recovery_panic()`, supervision in `kw_sup.c` 72..75).

### 4.2 Decision

The count belongs to the ledger, so the ledger's owner closes the gap: **`kw_crash_set_action()` with an action that ends the
run (`KW_RECOVER_RESET`, `KW_RECOVER_HALT`) leaves the run counted, with or without a record, once.** No record is made up:
`kw_recovery_act()` knows a cause number and nothing else, every caller that has more to say already writes its record
first, and a second, poorer writer would have to ask across two files whether a record of this run stands. A run that ends
this way reads like a watchdog reset: counted, no record of its own, the reset reason in the log's start marker.

The core that halts now waits for a record in progress on another core as the one that resets does: its count must not race
with the `open_record()` of the owner. The wait is bounded as before.

Rejected: a record written by `kw_recovery_act()` (about 40 bytes more, a return value for `kw_crash_set_action()` in a
public header, and it must not replace the record of a survived fault that R 121 relies on); counting in `kw_crash_boot()`
from the reset reason (a software reset is also what `reset`, an update and `kw_boot_reset()` make).

Cost [E]: about 36 bytes of code, no RAM.

### 4.3 Instructions, `subsys/diag/kw_crash.c`

**a.** Behind `kw_diag_crash_starts()` (C 100), new:

```c
/* The run ends and has no record of its own to say so: it stands in the ledger as an abnormal one all the same, once. The
 * age of an older record stays. */
static void count_run(void)
{
    if (!counted) {
        starts = (uint8_t)kw_crash_resets();
        counted = 1;
        ledger_set(starts + 1u, 1u, ledger_age());
    }
}
```

**b.** The head of `kw_crash_set_action()` (C 285..300) becomes; the rest of the function (from "Without the claim" on) stays:

```c
void kw_crash_set_action(uint32_t action)
{
    struct kw_crash_head *h = (struct kw_crash_head *)(void *)AREA;
    uint32_t me = kw_core_id(), survived = action == KW_RECOVER_KILL || action == KW_RECOVER_UNLOAD, lost = 0;

    if (!survived)                          /* before a reset, and before this core counts by itself: see count_run() */
        wait_for_others();
    if (verdict[me] == LOST) {              /* the action for a crash of this core that has no record */
        verdict[me] = UNDECIDED;
        lost = 1;
    }
    /* No record of this run to note it in. What ends the run is counted all the same. */
    if (lost || !sealed || (TAIL->magic != KW_CRASH_NEW && TAIL->magic != KW_CRASH_SAVED)) {
        if (!survived)
            count_run();
        return;
    }
    /* What ends the run is noted once: a fault on the way to the reset changes nothing. A record that was survived may be in
     * the partition by now; the seal makes it a new one. */
    if (h->action == KW_RECOVER_RESET || h->action == KW_RECOVER_HALT)
        return;
```

The comment above `wait_for_others()` (C 273..275) gets "or halts" behind "resets the system". `kw_recovery.c` is not changed.

Traced by reading through the tests that are there, not run: `test_second_crash` ("The next run writes over it") still holds, the count is
2 one line earlier; `fault_inside()` and `test_second_core` find `counted` already 1; `race()` gets no second count because
the core that lost waits for the owner's action.

**c.** Comments. `include/kw/crash.h`, `kw_crash_set_action()`: replace "Does nothing without a record of this run, or on a
core that did not write it while another core owns the area." by "Without a record of this run, or on a core that did not
write it while another core owns the area, nothing is noted; an action that ends the run (KW_RECOVER_RESET,
KW_RECOVER_HALT) then counts the run as an abnormal start, once." and "With KW_RECOVER_RESET it first waits" by "With
KW_RECOVER_RESET and KW_RECOVER_HALT it first waits". `include/kw/recovery.h`, `kw_recovery_act()`: replace "Notes the final
action in the record." by "Notes the final action in the record of this run. Without one the run is counted as an abnormal
start all the same; whoever wants the cause on record calls kw_crash_capture() first, as supervision does."
`doc/ops/RUNBOOK.md`, row "계속 리셋된다", add: 기록 없이 수만 오르면 워치독 리셋이거나 기록 없이 부른 `kw_recovery_act()`다.
로그의 시작 표시가 리셋 원인을 말한다.

### 4.4 Tests

`tests/subsys/diag/test_crash.c`, new `test_end_without_record()`:

- T4.1 Power-on, start. `kw_crash_set_action(KW_RECOVER_KILL)`: count 0, ledger bit 23 clear.
  `kw_crash_set_action(KW_RECOVER_RESET)`: count 1, bit 23 set, `kw_crash_get(NULL) == NULL`. `_RESET` and `_HALT` once
  more: still 1. `start(KW_BOOT_RESET_SOFTWARE) == 1`; a further `start(KW_BOOT_RESET_SOFTWARE) == 0`.
- T4.2 Eight runs in a row, each `start(KW_BOOT_RESET_SOFTWARE)` then `kw_crash_set_action(KW_RECOVER_RESET)`: the start of
  run i returns i.
- T4.3 An older record stays as it is: fault with `_RESET`, start (age 1), `kw_crash_set_action(KW_RECOVER_RESET)`: count 2,
  the record byte for byte as before (action, CRC, magic), `age() == 1`; the next start: age 2, count 2.
- T4.4 After `kw_crash_clear()` in the run of a survived fault, and after `kw_crash_healthy()`:
  `kw_crash_set_action(KW_RECOVER_RESET)` adds 1.
- T4.5 More than one core: `claims[0] = 1`, `verdict[0] = OWNER`, `writing[0] = 0`, `counted = 0`; as core 1 a fault (no
  record) and `kw_crash_set_action(KW_RECOVER_RESET)`: count 1, `verdict[1] == UNDECIDED`. The same with `counted = 1` and a
  ledger of 1: the count stays 1. This is also the crash that meets the reader of 1.3 holding the claim.

`tests/subsys/diag/test_recovery.c`, new `test_act_without_record()`, in the form of `test_escalation()`:

- T4.6 Policy reset. Seven starts, each ends with `kw_recovery_act(KW_CRASH_SUPERVISION)` and no capture, `env_reset(
  KW_BOOT_RESET_SOFTWARE)` between them, once with `ready = level = 0` (before `kw_diag_init()`) and once with
  `kw_diag_init()` in every start: `kw_crash_resets() == i + 1`, `kw_crash_get(NULL) == NULL`, `kw_diag_init()` returns
  normal, safe, last at the configured counts, and the end is `RESET_HARD` while `i < KW_CFG_RECOVERY_HALT_AFTER`, then
  `STOPPED`.
- T4.7 A module whose unload fails after `kw_crash_clear()`: the run is counted.
- Negative control (`tests/subsys/diag/CMakeLists.txt`, variant c01, `EXPECT FAIL`, built like `recovery_control` but with
  `KW_TEST_CRASH_SOURCE`): `kw_diag_defect(crash_no_count kw_crash.c "            count_run();\n" "            ;\n")`. T4.6
  must fail.

## 5 Order of work and what else changes

1. 4.3 first (1.3 leans on it for the crash that loses the claim to the reader), then 1.3, then 3.3; 2.3 is text only.
2. `design/systems.md` 1445..1449 describes the old read-back ("keep the ledger word, read the area, put the
   ledger back ... else magic 0"): superseded by 1.3 of this note. The file is history and stays as it is.
3. Stored format, partition layout, `scripts/kwcli/crash.py`, the `$KC` lines and the boot contract do not change.
4. Sizes: the checks that pin code sizes of diag (`tests/tools/test_map.py`, `doc/SIZES.md`) need the new numbers.
5. Full host tests of the areas crash, recovery, supervise, status, diag_on and update on every variant, then the target test
   `tests/target/crash` on `emu_m3`.

## 6 Seen on the way, not decided here

- `kw_crash_clear()` (C 390..410) writes magic and ledger without the claim: a crash that seals in the same instant loses its
  record, and its count if the handler's `ledger_set()` falls between the read and the write of the one in
  `kw_crash_clear()`. An operator's command, a window of a few instructions.
- `kw_crash_capture()` without a following `kw_crash_set_action()` (an application with hooks of its own) keeps
  `claims[me]` and `writing[me]` for the rest of the run, also across `kw_crash_clear()`: no later record on that core, the
  read-back of 1.3 is skipped there, and other cores wait the full bound before a reset.
- A record saved by an image with another `KW_CFG_CRASH_SIZE` is not found by the read-back (before and after this note).
