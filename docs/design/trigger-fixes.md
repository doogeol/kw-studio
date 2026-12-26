# kw_trig: fixes after the external review

Kairos Works (kw). Design decision for kw-rtos, 2026-12-26. Status: decided, not implemented. Written against
`the kw-rtos tree` (`kernel/kw_trig.c` sha1 `643ba349`, `include/kw/kw_trig.h` sha1 `47773ccf`). The shared tree
was not edited. Source of the claims: an external review, each checked by two verifiers
(`work/tmp-trig-check-lifetime`, `work/tmp-trig-check-concurrency`).

Tags: [V] the verifiers ran it, [P] I ran it in my prototype (`work/tmp-trig-design`, section 9), [N] nobody ran it.
C = `kernel/kw_trig.c`, H = `include/kw/kw_trig.h`, D = `doc/trigger.md` (Korean).

## 0 Result

| # | Claim | Decision | Promise in H | Cost on M3, one core |
|---|---|---|---|---|
| F1 | destroy does not see waiters, checks in three lock holds | code: one hold of the kernel lock, waiters refuse; `OWNER_HOLD()` is the kernel lock on every build with several cores | made wider and kept by code | 0 on any hot path |
| F2 | `lateness()` pairs an old frame number with a new `t0` | code: load `t0` first | unchanged | +5 cycles per soft stage of the example [V] |
| F3 | "takes back" promise of `kw_trig_txn_commit()` is false, leads to use after free | text only; `settle()` is right | **replaced** | 0 |
| F4 | `intact()` walks out of the bundle | code: `take()` ends the link, head of a chain marks itself, `kw_trig_txn_add()` checks its walk | kept by code (KW_EBUSY also for one job) | +1 store per job taken |
| F5 | no barrier before the state that frees the links | code: `set_free()` | unchanged | 0 (a compiler barrier) |
| F6 | NOTIFY never reports bits that were not taken | text only | **corrected** to what the design says | 0 |
| F7 | a job whose group is off loses `count` in an overrun | code: lost frames with the group off are no runs | kept by code, one clause added | 0 unless frames are lost |

All of it together [P]: +50 bytes of code (`kw_trig.o`, emu_m3_s, gcc 13.3 `-Os`); `emu.trig_cost` stays inside `LIMITS` of
`tests/emu/run_trig.py` (example with list and jobs: 3144 in fire + 2471 in the soft stage, limit 5860). No layout, size or
export key changes: `kw_trig_t` stays 156 bytes.

## 1 F1: `kw_trig_destroy()`

**Rule that C already states and destroy breaks:** a trigger leaves the register only inside the kernel lock, and who holds that
lock may look at a registered trigger. Destroy looked at `*t` without it, and never asked for waiters.

**Code.**
- `kw_trig_destroy()`: `kw_lock()` first and until the end. Inside: find `t` under `reg_lock` (raw), release; then under `t->lock`
  (raw) `KW_EBUSY` if `t->n_jobs != 0 || t->done != t->seq || kw_nwait(&t->evt.nwait) != 0`; release; `reg_remove(t)`; unlock.
  `reg_lock` and `t->lock` are still never held together. No test of `t->stage`: a stage flag implies `done != seq`.
- `OWNER_HOLD()`/`OWNER_LET()`: the kernel lock whenever `KW_CFG_NUM_CORES > 1`, not only with `KW_CFG_MODULES`. On one core
  masked interrupts stay enough. The comment there names both reasons: unload of a module and `kw_trig_destroy()`.
  Price: `kw_trig_cancel()` takes the kernel lock on builds with several cores and no modules, as it does with modules.

**Why this is complete for what the kernel can see.** `nwait` changes only under the kernel lock and is lowered at the last access
of a waiter (`kw_wait_finish()`), so 0 under that lock means no thread is between `kw_slow_enter()` and its last access, woken or
timed out ones included. A job whose `trig` is `t` is counted in `n_jobs` or its stage runs (`done != seq`); so after KW_OK no job
leads to `t`, and `kw_trig_cancel()`/`kw_trig_job_wait()`, which read the owner inside the kernel lock, come either wholly before
(their last access to `*t` is in their hold) or find NULL. A call that is given the trigger and has not reached a lock yet cannot
be seen by anybody: that stays a rule for the caller.

**H, `kw_trig_destroy()`** (replaces the present comment):
```
/* Take *t out of the register. The caller has switched its source off first and waited for the handler
 * (kw_arch_irq_disable(), kw_arch_irq_sync()). No call that is given the trigger may be under way or come later, in any
 * context: one that has not taken a lock yet cannot be seen, and would use memory that is free. kw_trig_cancel() and
 * kw_trig_job_wait() are given a job only and may run at the same time.
 * KW_OK: the memory and the standing list are free; KW_EBUSY: a job is still posted, a stage has not ended, or a thread is
 * still in kw_trig_wait() or kw_trig_job_wait() on it, also one that was woken or has timed out and has not run since: nothing
 * has changed, call again later, which for a caller more urgent than that thread means after a sleep; KW_EINVAL: *t is not
 * registered. Thread. */
```
`kw_trig_purge_range()` keeps its text (threads of others are left waiting there, and `kw_thread_scan_range()` counts them).

**Seam.** `kw_trig_seam_owner()` gets a place: `kw_trig_seam_owner(0)` where it is now, `kw_trig_seam_owner(1)` in
`kw_trig_cancel()` only, inside the hold, after `t = owner(j)` was found not NULL and before `kw_raw_lock(&t->lock)`.
`tests/subsys/module/test_module_trig.c` takes the argument and acts on 0 only.

**Tests** (new `tests/kernel/test_trig_life.c`; targets `trig_life` c01 and c04, `trig_life_nomod` c04 `WITHOUT KW_CFG_MODULES`;
`DEFINES KW_TRIG_SEAM_OWNER KW_TRIG_SEAM_FREE KW_TRIG_COUNT_WALK`, soft stage on). Start from the verifier's file; replace
`usleep()` by a bounded spin, no `mmap()`/signals.
1. c01 `test_destroy_ready_waiter`: frame done, waiter READY and not run: destroy is KW_EBUSY; after the join KW_OK. [P]
2. c01 `test_destroy_blocked_waiter`: waiter queued for a frame that never comes: KW_EBUSY; after its time-out and join KW_OK. [P]
3. c04 `test_destroy_job_waiter`: the same through `kw_trig_job_wait()` of a job that has ended. [P]
4. c04 `test_destroy_twice`: two threads at a time, 1000 rounds: exactly one KW_OK and one KW_EINVAL each round; a trigger
   set up in the same memory afterwards is still found by name. [P] for one round.
5. nomod c04 `test_destroy_cancel_before`: cancel parked at place 0, the job ends, destroy is KW_OK, the lock word of `*t` is
   set to 1; cancel returns KW_TRIG_IDLE and has not written to `*t`. [P] without the check for writes.
6. nomod c04 and c04 `test_destroy_cancel_held`: cancel parked at place 1 for a bounded spin (it holds the lock, so nothing
   can release it); the job ends; destroy is called. When destroy returns, the seam has been left. This is the test that fails
   without the `OWNER_HOLD()` change. [N] as written; the verifier saw destroy block at this place.

## 2 F2: frame number and `t0` in `lateness()`

`kw_trig_fire()` runs on the core of the soft stage, more urgent, and stores `t0` before `seq`. So:
```c
    c->t0 = kw_arch_load(&t->t0);       /* before the frame number: kw_trig_fire() comes in on this core and stores t0 first,
                                         * so a frame that starts between the two loads shows in `late` and cannot lend its t0
                                         * to the deadline of the frame before */
    c->late = kw_arch_load(&t->seq) - c->frame;
    if (c->late != 0u) {
        c->t0 = kw_arch_load(&t->t0);   /* of the last fire, as kw_trig_ctx_t says */
        return KW_TRIG_MISS_DROP;
    }
```
Not `kw_irq_lock()` and not a retry loop (2644 cycles against 2456 in the example [V]). What no order can close stays as H says
it: a frame may start after the decision, so a function can begin just behind the next fire with `late` 0. No text changes.

**Tests.** New emulator test `emu.trig_torn` on the boards with one core (`tests/target/trig/torn.c`, `tests/emu/run_torn.py`,
from the verifier's copy): the first SOFT entry of a list takes longer than `soft_deadline`; in round n the source line is
raised before the n-th unmasked instruction behind it; the second entry must never run (`ran` 0, 144 points). [P] with the
whole prototype. Before the fix it ran in rounds 7 and 8 [V]. Add the test to `tests/check-inventory.tsv` as the others are.

## 3 F3: which replacement of a list is taken back (text only)

The old list was promised free once no frame runs, so a replacement for the next frame cannot be taken back by a list for a later
frame: `settle()` stays, no code changes, and nothing is added to `stage_end()` (it would cost every frame and change nothing).
The promise in H is wrong and is replaced. What the code does, as one rule: **a waiting replacement is in force as soon as its
frame is the next one and no frame runs. One that is in force gives way only to another list for the same frame. Every other
waiting replacement is taken back by any later call.**

**H, `kw_trig_txn_commit()`**: replace "Only one replacement can wait: this one takes back ... who knows which one was the last."
```
 * Only one replacement can wait. One for the next frame is in force as soon as no frame runs (kw_trig_done() ==
 * kw_trig_frame()), although its frame has not started: a list for a later frame does not take it back but comes behind it. It
 * runs in its frames and is free when kw_trig_done() has reached the frame before that of this bundle. Only a list for the same
 * frame takes its place; then it was never used and is free at once. Any other replacement that still waits is taken back by
 * this one: its list was never used and is free at once, and the list that it was to replace stays in use until the frame of
 * this bundle. Who cannot tell the two cases apart waits for the later moment: after KW_OK every list that was given before is
 * free when kw_trig_done() has reached the frame before that of this bundle, if no other list is committed until then. Lists for
 * frames behind the next one should all come from one owner, who knows which one was the last.
```
**H, `kw_trig_set_swap()`**: add behind "...refuses a list for a frame after *from."
```
 * The new list is in force from the moment no frame runs: at once with 0, with 1 when frame *from - 1 has ended. From then on
 * only another list for frame *from takes its place; one that kw_trig_txn_commit() brings for a later frame comes behind it.
```
**D** line 398 and the paragraph behind it: the same rule in Korean, with the three cases (swap while no frame runs; swap inside a
frame that has ended since; a replacement far ahead whose frame has become the next one) and the safe moment for the caller.

**Tests.** `tests/kernel/test_trig_txn.c`, new `test_list_in_force` with the verifier's three cases turned round: list 2 is in
force, the bundle brings list 3 for two frames later; the memory of list 1 is overwritten at once and that of list 2 after its
frame; the frames run "2" then "3". [P] (`trig_check` c01, 23 checks). A fourth case: a replacement far ahead that is not yet
next is taken back and its memory overwritten at once (in `test_list_release` already; keep).

## 4 F4: walks along a bundle

Three changes; with them the sentence of H "KW_EBUSY: ... has been posted by another call since it was added" is true for every
bundle, and the comment on `intact()` ("never leaves the bundle") is true.

a. **`take()`** ends with `j->next = NULL;`. A job that is in no list leads to no other job. Do not clear links in `idle()`: a job
   may be put into a bundle while its function runs, and `end()` must leave those links alone [V].
b. **The first job of a chain points to itself.** `kw_trig_txn_add()`: after `put()`, `if (x->h[i] == j) j->prev = j;`. `intact()`
   starts with `p = x->h[i]` instead of NULL. A job in a list, or taken out of one, or prepared again, never has `prev == j`, so
   a bundle of one job that another call has posted, run or prepared since is refused like any other. `splice()` overwrites the
   mark at the commit. Cost: one compare and one store per add.
c. **`kw_trig_txn_add()` checks its own walk.** It steps from a job only while that job is in no list of a trigger (state, read
   as volatile, has neither `JOB_LINE` nor `JOB_RUN`), remembers the last job it left, and returns KW_EBUSY (kept in `x->err`) if
   the walk stopped at such a job or did not end at `x->tl[i]`:
   ```c
   while (q != NULL && q != j && !listed(q)) { p = q; q = q->next; }
   if (r == KW_OK && (q != NULL || p != x->tl[i] || !links_free(x->trig, j))) r = KW_EBUSY;
   ```
   Without it, an add behind a job that another call had posted wrote `tl->next` into the line of the trigger and cut off the
   jobs of other owners [V]. The test is one byte per earlier job, takes no lock, and cannot close a post that runs at the same
   moment on another core: H says so.

(a) needs F5: the store of NULL must be before the state that frees the links.

**H, `kw_trig_txn_add()`**: "...no other call may post or prepare it, or add it to another bundle: the bundle uses its memory."
KW_EBUSY becomes "the job is posted, or in this bundle, already, or another call has posted a job of this bundle since it was
added: the bundle has to be made anew." Add: "A broken rule is found here and by kw_trig_txn_commit(), except while the other
call runs at the same moment as this one: that can damage the line of the trigger." `kw_trig_txn_commit()`: text unchanged.
Rewrite the comment on `intact()` to name the three facts above.

**Tests** (`test_trig_life.c` or `test_trig_txn.c`; 1 to 4 [P] on c01 unless said, and the existing `trig_txn`,
`trig_soft_txn`, `trig_model` suites pass with a, b and c):
1. `test_stale_cancel`, `test_stale_run`: bundle {j1, j2}; j1 and k posted by another call, then cancelled / run; commit is
   KW_EBUSY and `kw_trig_walked` grows by 1 (k is not visited).
2. `test_stale_single`: bundle {j1}, j1 posted by another call and run; commit is KW_EBUSY. The same after `kw_trig_job_init()` [N].
3. `test_add_after_post`: bundle {j1}; j1 and k posted; adding j2 is KW_EBUSY, the commit too, and `j1.next == &k`.
4. `test_bundle_over_end`: a function adds its own running job and another one; committed after it has returned: KW_OK, both
   run. This is the test that fails if links are cleared in `idle()`; nothing existing covers it.
5. A bundle whose commit failed with KW_ELATE is committed again for the next frame (the mark survives a failed commit), and a
   job of an abandoned bundle is posted alone and added to a new bundle: KW_OK. [N]

## 5 F5: the state that gives the links back

`links_free()` is asked without the lock and accepts state 0 and `JOB_BUSY` with the trigger still in `trig`. The kernel's last
use of the links has to be visible before that state:
```c
/* The links of j are the caller's as soon as another core sees this state (links_free()): what the kernel reads and writes of
 * them comes before. */
static void set_free(kw_trig_job_t *j, uint8_t state)
{
    kw_smp_mb();
    *(volatile uint8_t *)&j->state = state;
    kw_trig_seam_free(j);
}
```
- `idle()`: `set_free(j, 0)`, then the present `kw_smp_mb()` and `trig = NULL`.
- `begin()`, last-run branch only: `set_free(j, JOB_BUSY)`. `JOB_SEAT` and `JOB_OFF` states are not accepted by `links_free()`.
- `kw_trig_txn_add()`: `kw_smp_mb()` after the checks and before `put()`. Not needed on Arm or RISC-V (a store behind a branch
  on a volatile load), but it costs nothing on one core and makes the C code independent of that argument, as in
  `kw_trig_cancel()`. Decided: add it.
- Comment of `links_free()`: name `set_free()` as the other half.
- New seam `kw_trig_seam_free(j)` (`KW_TRIG_SEAM_FREE`), called with the lock of the trigger held.

**Tests.** A barrier cannot be shown by the host or by kwemu, both of which run in one order. What is tested is the order in the
source: `test_links_at_free` (c01 and c04): the seam adds the job and a second one to a bundle at the first moment another core
could; cases: last-run `begin()` of an ISR job, the same with `KW_TRIG_F_FIRST`, a SOFT job, and `kw_trig_cancel()` of a posted
job. Afterwards the bundle commits with KW_OK, every job runs once in the next frame, `n_jobs` is 0 and the lists are empty. [P]
for the ISR and cancel cases. Once, not as a permanent test: repeat the verifier's object scan (`tmp-trig-check-concurrency/f5/
scan.py`, gcc 10.3 to 15.3, cortex-m3 and m7, `-Os`/`-O2`/`-O3`, several cores) and report that every such store has a `dmb`
in front and no load of the links behind it. Do not merge the `KW_CHECK_REORDER` variant: it alters kernel code under a test.

## 6 F6: KW_TRIG_MISS_WAKE and NOTIFY (text only)

The decided design (`trigger.md` section 7) reports a wake-up that failed; whether the woken thread ran in time is the thread's
to check. Bits that are still set are how notifications work (they add up, and another sender may use the same bit), not a
failed wake-up, and mode SEM with a maximum of 1 already reports exactly "the thread has not come round since the last frame".
So no kernel helper; the clause in H was a wrong rendering and goes. (The other way would be about 3 instructions inside
`kw_thread_notify()`'s hold: see section 10.)

**H:** `KW_TRIG_MISS_WAKE, /* the wake-up failed: the semaphore was at its maximum, or the entry names no thread. Bits that the
thread has not taken yet are no failure and are not reported, they stay set: the thread compares kw_trig_frame(), or the entry
uses a semaphore with a maximum of 1 */`
**D** line 447: `깨우지 못했다: 세마포어가 최댓값이거나 NOTIFY 항목에 스레드가 없다. 스레드가 아직 받지 않은 알림 비트는 보고하지 않는다`
and one sentence under the table: a thread that must be told when it falls a frame behind uses mode SEM with a maximum of 1.

**Tests.** `test_notify_not_taken` (in `test_trig.c`): NOTIFY job, the thread never takes the bit, three frames: no report, the
bit is set; SEM with maximum 1 under the same conditions: KW_TRIG_MISS_WAKE from the second frame on; NOTIFY with `arg` NULL:
reported (exists, `test_trig.c:485`). [P] for the first.

## 7 F7: groups and frames that are lost

"`count` stays while the group is off" wins: a group that is off pauses the job. In `move_on()`, after `n` is known:
```c
    if (!group_on(j, groups_on(t))) {       /* off: these frames are no runs */
        j->due += n * j->period;
        return 1;
    }
```
with `group_on()` shared with `state_run()`. `groups_on(t)` is exact here: `end()` runs inside a stage, where `t->set` is the list
of the last frame that has started. What the kernel does not keep is the list of each lost frame; if the list changes among
them, the last one decides for all. The job's own frame is exact as before (`JOB_MUTE`, set when the frame starts).

**H.** `KW_TRIG_F_GROUP`: add "Frames that are lost to a SOFT job (`missed`) follow the same rule." `missed`: add "Frames in which
the group of the job is off are no runs: they are not counted and take nothing from `count`. For frames that are lost together,
the list of the last frame that has started says whether it is off."

**Tests.**
- `tests/kernel/test_trig_model.c`, `model_move_on()`: skip the frame without `missed` and `count` when
  `(groups >> j->group & 1u) == 0u`. `trig_model` and `trig_soft_model` (c01, c04_swlock) pass with code and model changed [P];
  with the code alone `trig_soft_model` fails at lines 336 and 349 [V].
- `test_group_overrun` (period 1, count 5 unless said; [P]): off, no overrun: 5/0. Off, 1 frame lost: 5/0. Off, 3 lost: 5/0.
  Off, 1 lost, count 1: still posted with count 1; add that it runs when the group comes on [N]. Ran, then off in the lost frame: 4/0.
  Off, then on in the lost frame: 4/1. Off, then on, 3 lost: 2/3. On throughout: as today (3/2 and 1/4 in that fixture).
  Add: on in the first lost frame and off in the last: counted as off (pins the stated limit). [N]

## 8 Two small things, no finding

- H, `kw_trig_stats_t`: "`fn_max` and `fn` are written together under the lock of the trigger; who reads them without it may see
  the time of one function with the address of another."
- C: `_Static_assert(FOR_FRAME != KW_WAIT_WRITER && FOR_JOB != KW_WAIT_WRITER, ...)`. Today 0 and 1 against 0x80
  (`kw_internal.h:212`), so the confusion the report feared does not exist; the assert keeps it so.

## 9 Work, order, checks

One implementer, one change to C (the fixes share lines): F5, then F4, F1, F2, F7, then the texts of F3 and F6, section 8, D, and
`tests/check-inventory.tsv`. Prototype of all code changes without the final comments, and the adapted evidence tests:
`work/tmp-trig-design/prototype.diff`, `work/tmp-trig-design/kw-rtos/tests/kernel/test_trig_life.c`, `.../test_trig_check.c`,
`.../tests/target/trig/torn.c`, `.../tests/emu/run_torn.py`. The prototype has the seam of section 1 only at place 0.

Run before merging: every variant of `trig`, `trig_jobs`, `trig_txn`, `trig_soft`, `trig_soft_txn`, `trig_model`,
`trig_soft_model`, `trig_no_soft`, the `_in_place` and `_debug` ones, `trig_life*`, `module_trig` (asan too), `module_order`;
`emu.trig_soft_*`, `emu.trig_soft_any_*`, `emu.trig_cost`, `emu.trig_rate*`, `emu.trig_torn`, `emu.trigmod_*` on emu_m3_s and
emu_m3 (2 cores); an M0 build; gcc 10.3 to 15.3. A `LIMITS` value that fails is a finding: none needs raising [P].

Ran in the prototype, host: `trig` c01 c04, `trig_jobs` c01 c04, `trig_txn` c01 c04 in_place, `trig_soft` c01 c04 debug,
`trig_soft_txn` c01 c04, `trig_model` c01, `trig_soft_model` c01 c04_swlock, `trig_no_soft` c01, `trig_check` c01, `trig_life`
c01 c04, `trig_life_nomod` c04, `module_trig` c01 c04: 0 failures. emu_m3_s, gcc 13.3: `trig_cost` ok, `trig_torn` ran 0 of
144, `trig_soft_1` ok. Not run: c02, c04t, synclock and most swlock variants, asan, `module_order`, images with 2 cores,
`trig_soft_any`, `trig_rate`, M0, M7, other compilers, QEMU, the full `check` target, tests marked [N].

## 10 Open

1. F6 the other way: report KW_TRIG_MISS_WAKE when every bit of the entry was still set. Small in cycles, but it needs a second
   entry into `kw_thread_notify()`, reports threads that collect frames on purpose, and changes what existing tests and the
   sample see. Not taken; the owner can ask for it.
2. F7 exactness: a history of group masks per lost frame is not kept (`kw_trig_t` has no room, and the case needs an overrun
   and a list change that flips this group in the same frames).
3. Not examined by anyone: two first calls of `kw_trig_init()` at the same moment on two cores (`soft_on`, report F8 item 2).
