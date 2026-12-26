# Who owns memory after a bus master did not confirm its stop (`dma-ownership.md`)

Answers the section "Open issues requiring design decisions" of an external review of the drivers: a DMA-330 program
fetched after removal, eMMC hosts that release a buffer after a reset nobody confirmed, SPI by DMA after a stop that
timed out. Firmware only. Changes `dma.md` 3.1, 4.1, 4.3, 4.5, 6.6; `spi-dma.md` 3.1, 3.2, 6.2; `emmc.md` 3 (host
contract), 4.11, 4.12 and its test table: section 10 lists the places.

Marks: **[R]** read in the code, both in `work/impl/kw-rtos` and in the reviewed copy.
**[A]** assumption about an IP whose manual is not here: to be checked against the databook before the code is trusted on
silicon. **[E]** estimate, to be measured. Nothing in this note was compiled or run: the claims were checked by reading,
and the PL330 experiment of the report was not repeated.

Line numbers are those of the reviewed copy, as in the report. `work/impl/kw-rtos` is still the tree BEFORE the eleven
fixes of the report (`pl330.c`, `dma_core.c`, `pl080.c`, `dma250.c`, `dw_mshc.c`, `dwcmshc.c` differ). This design
needs fixes 2, 4, 5 and 6 in place first: the fault latch of `dma_end()`, the fault seen by `pl330_kill()`, removal
after a failed resume, and the phase `*_PH_OFF` of both hosts.

## 1. The claims, checked

| # | Claim | Verdict | What the code does [R] |
|---|---|---|---|
| 1 | DMA-330 fetches its program after removal | **True in the code and the model. On a Cortex-M3 the fetch is harmless today, and stays so only by luck.** | `pl330_exec()` returns `KW_EBUSY` when DBGSTATUS is still 1 behind DBGCMD (`pl330.c:243`). `pl330_go()` writes DMAEND at byte 0, finds the thread Stopped, returns `KW_ETIMEOUT` (`:294-307`). `kw_dma_start()` leaves the slot idle, so `kw_dma_release()` frees it without asking the driver (`dma_core.c:84`), the reference goes, and `pl330_remove()` unmaps the programs (`:608-610`) with the DMAGO still in the debug interface. Nothing between the start and the removal waits for DBGSTATUS. |
| 2 | Both eMMC hosts release the buffer after an unconfirmed reset | **True, and wider than reported.** | `dw_cleanup()` ignores the time-out of the full reset (`dw_mshc.c:214`), `sdh_recover()` that of the line reset (`dwcmshc.c:95`); `dw_dma_end()` / `sdh_dma_end()` unmap in every case and the request returns the buffer. `emmc_chunk()` then repeats the request with the SAME buffer (`kw_emmc.c:623-626`), and the EXT_CSD buffer of the attach is on the stack. **Also:** a controller that has lost its clock reads 0, so every "wait until the reset bit is 0" SUCCEEDS on it: the polls that do not time out are no evidence either. `pl330_kill()` knows this trap (it reads CRD); the hosts do not. |
| 3a | SPI: after a stop that timed out the caller reuses a buffer that the engine may own | **True as a code path; the exposure is bounded.** | `spi_dma_stop()` leaves the buffer mapped and returns `KW_EIO` (`spi_dma.c:77-78`); the job with the mapped addresses is on the stack of the driver, so nobody can ever unmap it. The request enables of the SPI controller are 0 before the stop (`xspi.c:92`, `xqspi.c:129`), so the engine can write at most what it had already loaded. `dma.md` 4.5 accepted that knowingly; it never said why the buffer may go back. |
| 3b | SPI: after a release that timed out a late completion reaches SPI state | **True.** | `kw_spi_dma_exit()` throws the result of `kw_dma_release()` away and clears `s->dma` (`spi_dma.c:45-48`); the slot stays busy with `done = spi_dma_done`, `arg = s`. The handler then calls `spi_dma_done(s)`, which writes `s->pending` and wakes `s->wait` in the data of a device that has lost its driver, RAM that the next probe clears and uses. `kw_dma_purge()` cannot help: the callback is firmware code and `s` lies in firmware RAM, neither is in the range of a module. |

Why claim 1 is harmless on today's M3 and still has to be closed: the program lies in `dev->data`, RAM that the firmware
reserves for the device and never gives to a heap; without a cache `kw_dma_unmap()` changes nothing; byte 0 of the channel
is DMAEND, and zero, which the driver core writes there before the next probe, is DMAEND too. The fetch goes wrong only
when that RAM gets other content (a driver with another data layout bound to the node) or when "mapped" means something
(the simulated bus, where the report saw the violation). The rule that closes it costs about 40 bytes.

## 2. Decisions

**Terms.** A *master* is hardware that reads or writes memory by itself: a DMA channel, the manager thread of a DMA-330,
the internal DMA of an eMMC host. *Its memory*: buffers mapped for it, tables and programs it follows, and the state a
callback of it touches.

**D1. The one rule.** A master owns its memory from the register write that could start it until one of three things:

1. **Confirmed stop.** Its own status says "stopped", read from a controller that proves in the same sequence that it
   still answers: a register that is never 0 reads neither 0 nor all ones (DMA-330 CRD, DW MSHC VERID, DWC_mshc host
   version). A poll for "bit is 0" alone confirms nothing.
2. **Fence.** Something OTHER than the master keeps it off the bus, and stays so until a confirmed stop or the reset of the
   system: (a) the request line of the peripheral that paces it is off, and the master has had at least one stop wait
   (`KW_CFG_DMA_TIMEOUT_US`) to write what it had loaded; (b) its bus clock is switched off at the clock controller and
   the driver never switches it on again.
3. **Neither.** The memory stays with the master: not unmapped, not reused, the claim and the reference of the controller
   kept. Where the memory belongs to a caller and the master may WRITE it, there is nothing to keep: `kw_fatal_hook(7)`
   (D9).

No path releases on a time-out that it ignores, and no `remove()` forgets a master that it could not stop.

**D2. What is released by which evidence.**

| Memory | Confirmed stop | Fence | Neither |
|---|---|---|---|
| Buffer of a peripheral transfer of class dma (SPI) | unmap | unmap: fence (a) | not reachable: the consumer has switched its request off |
| Buffer of a memory-to-memory transfer | unmap | no fence exists | stays mapped; the consumer takes such buffers from a pool of its own (as `dma.md` 4.5) |
| Channel: claim, callback, reference of the controller | freed | **kept** (a fence stops data, not the channel) | kept |
| DMA-330 program, PL080 list items, DMA-250 state | unmapped by `remove()` | kept: `remove()` cannot run, the reference holds | kept |
| eMMC request buffer, read | unmap | unmap: fence (b) | `kw_fatal_hook(7)`; if that returns, it stays mapped |
| eMMC request buffer, write (the master only reads it) | unmap | unmap | stays mapped; no fatal error |
| eMMC descriptor table (in `dev->data`) | unmapped by `remove()` | unmapped by `remove()` | never unmapped; the device is never probed again |

**D3. Class dma: a release never leaves a callback behind.** `kw_dma_release()` whose stop is not confirmed returns
`KW_ETIMEOUT` as before, but the channel has left the caller all the same: the slot becomes `KW_DMA_CH_LOST`. A lost
channel belongs to nobody (`kw_dma_start()`, `_stop()`, `_status()`, `_release()` answer `KW_EINVAL`), no callback is
called for it (the three handlers serve busy slots only: `pl080.c:354`, `dma250.c:300`, `pl330.c:556` [R]), it counts as
busy for `suspend()`, and it keeps the reference that `kw_dma_request()` took, so its controller cannot be unregistered.
The next `kw_dma_request()` for it tries the stop again: confirmed, the caller gets the channel; else `KW_EBUSY`.
`kw_dma_purge()` is unchanged: it keeps a slot whose stop fails claimed and counted, so the module that owns the buffers
stays loaded (`release()` of `kw_module.c` ends in `ST_STUCK`), which is the right owner for them.

**D4. Class dma: fence (a) is part of the contract.** After `kw_dma_stop()` = `KW_ETIMEOUT` a consumer may take back
the buffer of a PERIPHERAL transfer if it switched the request of its peripheral off before the stop and keeps it off.
The channel is still not usable. Every other buffer stays mapped. This replaces "keep them mapped" in `dma.h` and the last
row of the table in `dma.md` 4.5.

**D5. DMA-330: a DMAGO that was written counts as a started transfer.** `pl330_go()` returns `KW_OK` when the
instruction was written and not taken in time (byte 0 = DMAEND as today). The slot is busy, so the claim, the reference,
the program and the buffers of the consumer stay where they are with the machinery that exists. `pl330_stop()` of such
a channel answers `KW_ETIMEOUT` while DBGSTATUS is busy and `KW_EIO` once the instruction is gone and the thread is
Stopped. A start that finds the debug interface busy BEFORE it writes anything still returns `KW_ETIMEOUT` with the slot
idle. Consequence: no state exists any more in which a DMAGO is pending and every slot is free, so `remove()` and
`suspend()` cannot meet one. `pl330_hw_init()` refuses a controller whose debug interface is busy at entry (an earlier
image), and `pl330_remove()` unmaps only what it has seen drained.

**D6. SPI: giving DMA up means giving the channels back.** After any DMA error the helper calls `kw_spi_dma_exit()`
instead of setting `min`: channels that stopped become free (the DMA controller can be suspended again), one that did not
becomes lost (D3), and no callback of this device stays armed. The buffer is unmapped in every case by fence (a): the
request enables are off before `kw_spi_dma_end()` (rule of the header, already kept by both drivers) and are never set
again because `begin` answers 0 from then on. The caller sees `KW_EIO`; the content of a receive buffer is undefined;
the buffer is the caller's when the call returns.

**D7. eMMC hosts: stop sequence = switch off, reset, verify.** Verified (D1.1): as today, the buffer is unmapped, the
request returns its error, the controller is usable. Not verified, with the internal DMA in use: the host is **stuck**
for good. It masks its handler (`*_PH_OFF`), switches its clocks off at the clock controller, latches `host.stuck`, and
every operation from then on returns without a register access. The latch is in the class part, so it survives suspend,
resume, `remove()` and the clearing of the data before a new probe: a stuck controller gets its clock back only by a
reset of the system.

**D8. eMMC: what the caller sees.** The request that finds it, and every later one: `KW_ENODEV`, `err` = HOST, nothing
sent. `emmc_disturbed()` treats `KW_ENODEV` as an answer, so attach, re-initialisation and recovery end at the first
command; the storage call returns `KW_ENODEV`, later calls `KW_EIO` (card state FAILED), after a resume `KW_ENODEV`
(device failed). No change in `subsys/emmc`. `probe()` and `resume()` of a stuck host return `KW_EIO`, never
`KW_ENODEV`: the controller is broken, not absent.

**D9. No evidence, no fence, a buffer that goes back: fatal error 7.** Only one case reaches it: an eMMC READ by internal
DMA whose stop is not confirmed, on a node whose bus clock cannot be switched off (`clocks` names a fixed clock, or the
disable fails). The host calls `kw_fatal_hook(7, NULL)` before it returns. The default stops or resets the system
(`kw_recovery.c` writes the crash record, the ledger of abnormal starts bounds a loop); an application whose hook returns
has chosen to go on, and then the buffer stays mapped and the host stuck. Needs confirmation: section 9.

**D10. Removal, in one table.**

| Device | While a master of it is not confirmed stopped |
|---|---|
| DMA controller | cannot be unregistered (`KW_EBUSY`, "nothing has changed"): a busy or lost channel holds a reference. `suspend()` answers `KW_EBUSY`, so `kw_pm_suspend()` fails until the channel is reclaimed or the system is reset |
| Consumer of class dma (SPI controller) | `remove()` always completes. Its channels are free or lost, no callback of it can come, its buffers are its callers' by fence (a) |
| eMMC host | `remove()` always completes and touches no register of a stuck host. Its clocks stay off. A new probe answers `KW_EIO` without an access |
| Module that is a DMA consumer | stays loaded while `kw_dma_purge()` counts its channel (unchanged) |

## 3. Instructions

### 3.1 Class dma (`include/kw/drivers/dma.h`, `drivers/dma/dma_core.c`)

`dma.h`:

```c
#define KW_DMA_CH_LOST  3u      /* released while the hardware did not confirm the stop: it belongs to nobody, counts
                                 * as busy, and no callback is called for it */
_Static_assert(KW_DMA_CH_IDLE == 1u && KW_DMA_CH_BUSY == 2u && KW_DMA_CH_LOST == 3u, "dma_core.c compares these");
```

Comment changes (the texts are the contract):

- `kw_dma_release()`: "The channel has left the caller when the call returns, whatever the result: no callback of it runs
  or will be called, and the caller makes no further call for it. `KW_ETIMEOUT`: the hardware did not confirm the stop.
  The class keeps the channel as lost: nobody can start it, its controller can be neither suspended nor removed, and the
  buffers of the transfer follow the rule at `kw_dma_stop()`."
- `kw_dma_request()`: "`KW_EBUSY`: the channel is claimed, or it is lost and its hardware still does not stop. A lost
  channel that has stopped is taken over." Busy-waits at most `KW_CFG_DMA_TIMEOUT_US` in that case.
- `kw_dma_stop()`, `KW_ETIMEOUT`: "the hardware did not confirm the abort: the channel stays busy. The buffer of a
  peripheral transfer whose request the consumer switched off at the peripheral before this call, and keeps off, is the
  consumer's again: the controller has had the time of this call to write what it had loaded and gets nothing more. Every
  other buffer may still be read and written: keep it mapped. Call again, or release the channel."
- `kw_dma_start()`: "`KW_ETIMEOUT` (DMA-330: the debug interface was busy, nothing was written)". Add: "DMA-330: a start
  whose DMAGO was written and not taken in time returns `KW_OK`. The transfer moves no data or all of it;
  `kw_dma_stop()` answers `KW_ETIMEOUT` until the controller has taken the instruction, then `KW_EIO`."
- `kw_dma_complete()`, `kw_dma_busy()`: "busy" includes lost for `kw_dma_busy()`; `kw_dma_complete()` is still called for
  `KW_DMA_CH_BUSY` only.

`dma_core.c`, five places:

```c
/* The slot of a channel that the caller owns, or NULL: out of range, free, or lost. Lock held. */
static struct kw_dma_chan *dma_chan(const struct kw_device *dev, uint32_t chan)
{
    struct kw_dma_ctlr *c = dev->data;

    if (chan >= c->nchan || (uint32_t)c->ch[chan].state - KW_DMA_CH_IDLE > KW_DMA_CH_BUSY - KW_DMA_CH_IDLE)
        return NULL;
    return &c->ch[chan];
}
```

`dma_end()`: `if (ch->state < KW_DMA_CH_BUSY) return ch->result;` (a lost slot goes on to the stop of the driver; a
confirmed stop makes it idle as before).

`kw_dma_release()`, behind the call of `dma_free()` and before the unlock:

```c
    if (r == KW_ETIMEOUT)
        ch->state = KW_DMA_CH_LOST;             /* the handlers serve busy slots only: no callback from here on */
```

`kw_dma_request()`, the body under the lock (`left` and `lost = 0` are new locals):

```c
    if (chan >= c->nchan || req > 255u) {
        r = KW_EINVAL;
    } else {
        ch = &c->ch[chan];
        if (ch->state == KW_DMA_CH_LOST && dma_end(dev, chan, ch, &left) != KW_ETIMEOUT)
            lost = 1;                           /* stopped at last; the reference of its old owner is still held */
        else if (ch->state != KW_DMA_CH_FREE)
            r = KW_EBUSY;
        if (r == KW_OK) {
            ch->done = done;  ch->arg = arg;  ch->req = (uint8_t)req;  ch->result = KW_OK;  ch->state = KW_DMA_CH_IDLE;
        }
    }
    kw_drv_spin_unlock(&c->lock, key);
    if (r != KW_OK || lost)
        kw_dev_put(dev);                        /* one reference per claimed channel, never two */
```

`kw_dma_busy()`: `if (c->ch[i].state >= KW_DMA_CH_BUSY) return 1;`. `kw_dma_purge()`: no change (its `dma_free()` now
also retries a lost slot, which is wanted). Add `KW_DMA_CH_LOST` to the constants of the export rule `dma_drv`.

No driver changes for D3. The implementer checks that no driver compares `state` anywhere but in the three handler lines
named in D3.

### 3.2 DMA-330 (`drivers/dma/pl330.h`, `pl330.c`)

`struct pl330_data`, beside `by_sar` and `copy` (the padding in front of `prog` takes it):

```c
    uint8_t  late;                          /* bit n: a DMAGO for channel n was written and not taken in time */
```

`pl330_go()`, the `KW_EBUSY` branch and the end (the kill behind a late DMAGO goes):

```c
    if (r == KW_EBUSY) {
        /* The DMAGO is pending and may be taken at any time. The transfer counts as started: channel, program and the
         * buffers of the consumer stay with the controller until a stop finds the debug interface free. It shall find a
         * program that ends at once; a thread that started before this byte changed runs the transfer to its end. */
        kw_dma_sync_for_cpu(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);
        d->prog[chan][0] = 0x00u;                               /* DMAEND */
        kw_dma_sync_for_device(pbus, PL330_PROG_BYTES, KW_DMA_TO_DEVICE);
        d->late |= (uint8_t)(1u << chan);
        return KW_OK;
    }
    if ((kw_reg_read32(base + PL330_FSRD) & 1u) == 0u)
        return KW_OK;
    (void)pl330_exec(base, PL330_DBG_KILL_MANAGER, 0u);         /* the manager refused the DMAGO */
    return pl330_kill(dev, chan, NULL) == KW_OK ? KW_EIO : KW_OK;
```

`pl330_start()`: behind `if (r != KW_OK) return r;` add `d->late &= (uint8_t)~bit;` (the debug interface is free and the
thread Stopped: a bit left by a transfer that completed is stale).

`pl330_stop()`: `d` loses its `const`; in front of `r = pl330_kill(dev, chan, &ev);`:

```c
    if ((d->late & KW_BIT(chan)) != 0u) {
        /* Nothing is confirmed while the debug interface holds the DMAGO. Afterwards the thread found DMAEND, or ran a
         * part of the program: how much it moved is unknown. The kill drops an event that it raised. */
        if (pl330_debug_idle(base) != KW_OK || pl330_kill(dev, chan, NULL) != KW_OK)
            return KW_ETIMEOUT;
        d->late &= (uint8_t)~KW_BIT(chan);
        return KW_EIO;
    }
```

Four polls at most, within `KW_CFG_DMA_TIMEOUT_US`; correct the comment at `PL330_POLL_US` ("a stop four").

`pl330_hw_init()`, in front of the FSRD test (`r` is `KW_EIO` there; move the assignment up), and `d->late = 0u;` behind
the kill loop:

```c
    if (pl330_debug_idle(base) != KW_OK)        /* an instruction that somebody left pending would start a thread later */
        goto fail;
```

`pl330_remove()`: a local `int drained = 1;`. Inside `if (on != 0u)`: `drained = pl330_debug_idle(cfg->res.base) ==
KW_OK;` first, and the loop becomes `if (pl330_kill(dev, c, NULL) != KW_OK) drained = 0;`. The unmap becomes
`if (drained && d->prog_bus != 0u)`. With the clock off (`on == 0`, fix 5) `drained` stays 1: no slot is busy or lost
there, so by D5 no DMAGO of this driver is pending. A removal that is not drained cannot happen through the driver core
(D5); the test is for a controller that breaks between the last release and the removal, and costs two instructions.

The ring path of the handler needs no change: a restart whose DMAGO is late leaves the slot busy and silent, and the stop
of the consumer answers `KW_EIO`. Say so in its comment.

Head comment of the file, first bullet: "A program is rewritten only while its thread is Stopped and no DMAGO is
pending: `pl330_start()` makes sure of both. A DMAGO that is pending keeps its channel busy, so neither `suspend()` nor
`remove()` runs while one exists."

### 3.3 SPI (`drivers/spi/spi_dma.c`, `include/kw/drivers/spi_dma.h`)

```c
/* End the channel of side i and take its buffer back. r: what to say when bytes are left. The buffer goes back also when
 * the stop is not confirmed: the request lines of the SPI controller are off and never go on again, because every error
 * gives DMA up, and the channel has had the time of the stop to write what it had loaded (kw_dma_stop()). */
static int spi_dma_stop(struct kw_spi_dma *s, const struct kw_spi_dma_job *j, uint32_t i, int r)
{
    uint32_t left = 0u, len;
    const void *p = spi_dma_mem(s, j, i, &len);
    int st = kw_dma_stop(s->dma, s->chan[i], &left);

    kw_dma_unmap(p, len, spi_dma_dir(i), j->bus[i]);
    if (st == KW_ETIMEOUT)
        return KW_EIO;
    return st != KW_OK ? st : left != 0u ? r : KW_OK;
}
```

The three places that give DMA up (`kw_spi_dma_begin()`: a start refused, and the receive stop behind a refused second
start; `kw_spi_dma_end()`: `res != KW_OK`) call `kw_spi_dma_exit(s)` instead of `s->min = UINT32_MAX`. In `begin` the
order is: stop the receive channel if it had started, THEN `kw_spi_dma_exit(s)` once. `kw_spi_dma_exit()` keeps its code;
its comment: "The result of `kw_dma_release()` is not needed: a channel that does not stop is lost to the class
(`kw_dma_release()`), and no callback reaches `s` afterwards."

`spi_dma.h`: head ("after an error DMA is given up: the channels go back to their controller, and every later
`kw_spi_dma_begin()` answers 0 until the next probe"), `kw_spi_dma_begin()` (drop the exception: after 0 nothing is
mapped), `kw_spi_dma_end()` (`KW_EIO` ... "or a channel did not confirm its stop; the buffers are unmapped all the
same"), `struct kw_spi_dma.min` ("or given up"). New hard rule in the comment of `kw_spi_dma_end()` and in the
porting text of `spi-dma.md` 5 (planned as `doc/drivers/spi-port.md`, which does not exist yet): "Both request enables are off before this call, and the request lines of the controller are
low while they are off. A controller whose lines can rise without the enable must not use this helper." `xspi.c` and
`xqspi.c` already do it and do not change. Both use `d->dma.dma` only between a `begin` that returned non-zero and its
`end` (`xspi.c:91`, `xqspi.c:41` through `:128`) [R], so an `end` that clears the pointer is safe; a new driver keeps to
that.

### 3.4 eMMC hosts (`include/kw/drivers/mmc.h`, `drivers/mmc/mmc_core.c`, `dw_mshc.c`, `dwcmshc.c`)

Everything below is inside `#if KW_CFG_MMC_DMA` except the member and the comments: a build without the option has no
master and gains no byte.

`mmc.h`: the member `reserved` of `struct kw_mmc_host` becomes

```c
    uint8_t  stuck;                     /* KW_MMC_STUCK_*: the controller did not confirm a stop of its internal DMA. Its
                                         * clocks are off until the system is reset; kept over a new probe */
#define KW_MMC_STUCK_FENCED 1u          /* its bus clock is off at the clock controller */
#define KW_MMC_STUCK_LOOSE  2u          /* nothing keeps it from the bus: what it was given stays mapped */

/* For a host driver whose internal DMA did not confirm its stop, behind its clock disables. fenced: 1 if the bus clock of
 * the node is a clock that can be switched off and its disable returned KW_OK. flags: of the request. Latches host->stuck.
 * Not fenced and a read: kw_fatal_hook(7), because the buffer of the request goes back to a caller while the controller
 * may still write it. Thread, the lock of the host held. */
void kw_mmc_host_stuck(const struct kw_device *dev, int fenced, uint32_t flags);
```

Contract of `request`: "After any result but `KW_OK` and `KW_ENODEV` the controller is idle again and clean, and has
said so: its reset bits read 0 from a controller that still answers." New result: "`KW_ENODEV`: the internal DMA did not
confirm its stop, in this request or an earlier one. The controller is switched off until the system is reset; nothing
more is sent (err HOST). The buffer is the caller's." `set_ios` and `hw_reset`: `KW_ENODEV` likewise; `card_busy`: 0.

`mmc_core.c`: `kw_mmc_host_init()` keeps the latch (`uint8_t stuck = h->stuck;` before the `memset`, written back
after; the RAM is zero before the first probe). New, exported in group `mmc_drv`:

```c
void kw_mmc_host_stuck(const struct kw_device *dev, int fenced, uint32_t flags)
{
    struct kw_mmc_host *h = dev->data;

    h->stuck = fenced ? KW_MMC_STUCK_FENCED : KW_MMC_STUCK_LOOSE;
    if (!fenced && (flags & KW_MMC_DATA_READ) != 0u)
        kw_fatal_hook(7, NULL);
}
```

`include/kw/kw.h`, list at `kw_fatal_hook()`: "7  a device that masters the bus did not confirm its stop and cannot be
kept off the bus, while it may write a buffer that goes back to its owner (kw/drivers/mmc.h)".

**`dw_mshc.c`.**

- `dw_stop()` and `dw_clocks_off()` begin with `if ((d->state & DW_ST_CLOCKS) == 0u) return;` (`return 0;`), as
  `sdh_stop()` does: every life-cycle path is then safe behind the latch. `dw_clocks_off()` returns
  `cfg->res.clk.dev != NULL && kw_clk_disable(&cfg->res.clk) == KW_OK` (the result for "ciu" is not needed).
- `dw_cleanup()` returns `int`. First statement behind `halted`: `kw_reg_write32(b + DW_BMOD, 0u);` (the write of CTRL
  that follows clears bit 25 already: the internal DMA is off by its own switches BEFORE the resets). Its end:

```c
    kw_reg_write32(b + DW_BMOD, DW_BMOD_SWR);
    kw_reg_write32(b + DW_RINTSTS, DW_INT_ALL);
    /* Stopped is what a controller says that still answers: one without a clock reads 0 everywhere, reset bits included. */
    v = kw_reg_read32(b + DW_VERID);
    return v != 0u && v != 0xFFFFFFFFu && dw_poll(b + DW_BMOD, DW_BMOD_SWR | DW_BMOD_DE, 0u) == KW_OK &&
           (kw_reg_read32(b + DW_CTRL) & (DW_CTRL_RESETS | DW_CTRL_IDMAC)) == 0u ? KW_OK : KW_ETIMEOUT;
```

  `dw_ready()` and `dw_mshc_set_ios()` cast the result to `void`: no buffer is out there.
- New:

```c
/* The internal DMA has not confirmed its stop. Only its bus clock keeps it from the bus without its consent: it goes off
 * and never comes back. The handler is masked first (fix 6). */
static int dw_stuck(const struct kw_device *dev, struct kw_mmc_req *req)
{
    struct dw_mshc_data *d = dev->data;
    int fenced;

    dw_stop(dev);                                       /* phase off under the lock, causes masked, card clock off */
    fenced = dw_clocks_off(dev);
    kw_mmc_host_stuck(dev, fenced, req->flags);
    d->dma = 0u;
    if (fenced)
        kw_dma_unmap(req->buf, req->blocks * KW_MMC_BLOCK, dw_dma_dir(req), d->buf_bus);
    req->err |= KW_MMC_ERR_HOST;
    return KW_ENODEV;
}
```

- `dw_mshc_request()`, the tail:

```c
    if (req->err != 0u && dw_cleanup(dev) != KW_OK && d->dma != 0u)
        return dw_stuck(dev, req);
    dw_dma_end(dev, req);                               /* behind a reset that the controller has confirmed */
```

  and at its top, behind the `KW_EINVAL` test: `if (d->host.stuck != 0u) { req->err = KW_MMC_ERR_HOST; req->resp[0] = 0u;
  return KW_ENODEV; }`.
- `dw_mshc_set_ios()`, `dw_mshc_hw_reset()`: first statement `if (stuck) return KW_ENODEV;`. `dw_mshc_card_busy()`:
  `return 0;`.
- `dw_mshc_resume()`: first statement `if (stuck) return KW_EIO;` (`dw_mshc_probe()` calls it behind
  `kw_mmc_host_init()`, which kept the latch). In its failure path the last line becomes
  `return d->host.stuck != 0u ? KW_EIO : r;` (the attach returned `KW_ENODEV`, which would mean "not fitted").
- `dw_dma_teardown()`: unmap only `if ((d->state & DW_ST_MAPPED) != 0u && d->host.stuck != KW_MMC_STUCK_LOOSE)`.
- `dw_mshc_suspend()` and `dw_mshc_remove()` need no change beyond the two guards of the first bullet.

**`dwcmshc.c`**, the same shape:

- `sdh_recover()` returns `int`: keep the result of its poll in `r`, and end with
  `v = kw_reg_read16(b + SDH_VERSION); return v != 0u && v != 0xFFFFu ? r : KW_ETIMEOUT;`. The two callers without a
  buffer (`dwcmshc_set_ios()`, the inhibit path of the request) cast to `void`.
- `sdh_stop()` returns the fence, as `dw_clocks_off()` does, 0 when the clocks are off already.
- `sdh_stuck()`: `fenced = sdh_stop(dev); kw_mmc_host_stuck(dev, fenced, req->flags); d->dma = 0u;` unmap if fenced;
  `req->err |= KW_MMC_ERR_HOST; return KW_ENODEV;`.
- Tail of `dwcmshc_request()`: `if (req->err != 0u && sdh_recover(b) != KW_OK && d->dma != 0u) return sdh_stuck(dev, req);`
- The four guards, `dwcmshc_start()` (`KW_EIO` first; in its failure path `KW_EIO` instead of the result of the attach
  when stuck), `sdh_dma_teardown()` as above.

Both drivers, comments at the DMA start functions: "From here to a reset that the controller confirms the buffer is the
controller's." `scripts/kwcli/templates/driver/mmc.c.in` gets the tail of the request and the four guards as comments.

### 3.5 Rules for driver authors (`doc/drivers.md`, `doc/drivers/mmc.md`)

`doc/drivers.md` is Korean; the texts below go in translated. Line 993 (a `kw_dma_stop()` that returns `KW_ETIMEOUT`:
"do not unmap") becomes the rule of D4: the buffer of a peripheral transfer is unmapped once the request of the own
peripheral is off, the device gives DMA up and releases its channels; every other buffer stays mapped. Line 975 ("no
mapping outlives `remove()`") gains "but that of a master that could not be stopped and has no fence".
`doc/drivers/mmc.md` gets the stuck state: what the host does, what the four operations return, that only a reset of
the system ends it.

Rule 9 (line 277) and the section on DMA buffers gain: "Unmap after the hardware has stopped. Stopped is what the hardware says while it still answers: read a
register that is never 0 in the same sequence. If it does not say so, switch off what feeds it (a request line you
control, its bus clock) and keep that off; if you have neither, the memory stays mapped and the device is never used
again. Never unmap behind a time-out that you ignore."

## 4. What a caller sees

| Call | Situation | Result | Buffer |
|---|---|---|---|
| `kw_dma_start()` (DMA-330) | DMAGO written, not taken | `KW_OK`; later no callback, or one `KW_OK` if the thread ran after all | the controller's |
| `kw_dma_stop()` of that channel | instruction still pending / gone | `KW_ETIMEOUT` / `KW_EIO` | D4 / the consumer's |
| `kw_dma_stop()` | abort not confirmed | `KW_ETIMEOUT`, channel busy, callback still armed | D4 |
| `kw_dma_release()` | abort not confirmed | `KW_ETIMEOUT`, channel lost, no callback ever | D4 |
| `kw_dma_request()` | channel lost, stops now / does not | `KW_OK` / `KW_EBUSY` | |
| `kw_spi_transfer()`, `kw_spi_mem()`, flash read | a channel does not confirm its stop | `KW_EIO`; from then on the same results by the loop | the caller's, content undefined |
| `kw_emmc_*()` / `kw_part_*()` | host stuck, fenced | `KW_ENODEV` once, then `KW_EIO`; `KW_ENODEV` after a resume | the caller's, content undefined |
| the same | host stuck, no fence, read | `kw_fatal_hook(7)` | not returned unless the hook returns |
| `kw_pm_suspend()` | a channel busy or lost | `KW_EBUSY` of the DMA controller, everything resumed | |
| `kw_driver_unregister()` of a DMA controller | a channel busy or lost | `KW_EBUSY`, nothing changed | |

## 5. Required tests

Each test below must FAIL on the sources before the change (the column says how) and pass after. All run on the host
with the existing benches; `kw_sim_violations == 0` at the end of every case. Three bench changes come first:

- **B1** (`tests/drivers/mmc`, both fixtures): the host model makes no bus access and no progress while the bus clock of
  the node is off in `mmcclk`. Without it a fenced controller cannot be told from a running one.
- **B2** (`mmc_shell`, both models): a fault "reset bits stay 1" and a fault "every read is 0" that do NOT call
  `mmc_hw_stop_dma()`; the card model keeps delivering blocks.
- **B3** (`bench_pl330`): the hook between power-on and probe can leave a debug instruction pending (`dbg_busy`,
  `dbg_delay = PL330M_FOREVER`).

| ID | Where | Sequence | Expected | Fails before |
|---|---|---|---|---|
| OWN-C1 | `dma_suite.c`, all three controllers (replaces C15) | `dma_bench_stuck(1)`, peripheral receive, `kw_dma_stop()`, `kw_dma_release()` | both `KW_ETIMEOUT`, a preset `left` untouched; then `kw_dma_stop()`, `_status()`, `_start()`, `_release()` = `KW_EINVAL`; `refs == 1`; `suspend()` of the driver = `KW_EBUSY`; `kw_dma_request()` with another callback = `KW_EBUSY`, `refs == 1` | second release was `KW_ETIMEOUT`, stop was allowed |
| OWN-C2 | the same | `dma_bench_stuck(0)`, let the transfer complete, `kw_dma_poll()`; then request with callback 2, a transfer, release | no call of callback 1 ever; request `KW_OK` with `refs == 1`; callback 2 once; release `KW_OK`, `refs == 0` | callback 1 is called |
| OWN-C3 | `dma_suite.c`, `KW_CFG_MODULES` | a lost channel whose `arg` lies in [lo, hi): `kw_dma_purge()` stuck, then not | 1 and the slot still lost; then 1 (freed now), then 0; `refs == 0` | no lost state |
| OWN-C4 | `dma_smp.c04` | OWN-C1 with the handler on another core at every lock of the release | callbacks only before the release returns | callback after it |
| OWN-P1 | `test_pl330.c` `test_debug` (rewrites its first case and row D4) | `dbg_delay = PL330M_FOREVER`; copy start; receive start on another channel; stop; release; then `take_now()`, `dma_bench_run()` WITH the buffers still mapped; `kw_dma_request()`; unmap; `finish()` | `KW_OK`, byte 0 is DMAEND, status busy; `KW_ETIMEOUT` with no write to DBGINST and that slot idle; `KW_ETIMEOUT`, `left` untouched; `KW_ETIMEOUT`, `refs == 1`; `gos == 2`, `loads` unchanged, thread Stopped, no callback; `KW_OK`; `kw_sim_dma_live() == 0` | start `KW_ETIMEOUT`; with the three lines of the report: a fetch from unmapped memory |
| OWN-P2 | the sweep of `test_debug` (DMAGO taken at every register access behind DBGCMD) | start, run, stop | for every point: either one callback `KW_OK`, data right, stop `KW_OK` with 0 left; or no callback and stop `KW_ETIMEOUT` then `KW_EIO`; never an access outside a live mapping, never a callback behind a stop | expectations of the old sweep |
| OWN-P3 | `test_pl330.c`, `KW_CFG_DMA_CYCLIC` build | ring, the DMAGO of a restart held | no further callback, status busy, stop `KW_ETIMEOUT`, then `KW_EIO` | `KW_EIO` callback and an idle slot with the DMAGO pending |
| OWN-P4 | `test_pl330.c` with B3 | probe, and resume, with a debug instruction pending | `KW_EIO`, clock enables balanced, nothing mapped | probe `KW_OK` |
| OWN-P5 | `test_pl330.c` | remove with `kill_delay = PL330M_FOREVER` on a thread that the hook started; remove after a failed resume (fix 5) | the programs stay mapped (`live == 1`); unmapped, no register access | unmapped in both |
| OWN-S1 | SPI suite F, each DMA controller, `xspi` and `xqspi` (replaces F2) | a read of 4,096 bytes by DMA, data stops halfway, the receive channel stuck; then fill the user buffer with 5Ah, release the stuck, let the wire model deliver, `dma_bench_run()` | `KW_EIO`; request enables were 0 at every `kw_dma_stop()` (probe on the model); `kw_sim_dma_live()` as before the call; receive channel lost, transmit free, `refs == 1`, `d->dma.dma == NULL`; buffer still 5Ah, `dma_bench_written() == 0`; next read by the loop, 0 starts, data right | buffer mapped, channels claimed |
| OWN-S2 | the same, start path | second start refused, stop of the first stuck | `begin` = 0, the loop moves everything, `KW_OK`, data right, nothing mapped, receive channel lost | buffer mapped |
| OWN-S3 | the same | behind OWN-S1: `remove()` of the SPI driver, fill its device data with A5h, force a completion and an error of the lost channel, run the handler; probe again with the stuck kept, then lifted | data still A5h; probe `KW_EBUSY`, `refs == 1`; then `KW_OK`, `refs` = channels of the node, a read uses DMA | the callback writes into the data |
| OWN-S4 | suite F1 (changes its expectation) | bus error of a channel | `KW_EIO`; both channels FREE, `refs == 0`, the DMA controller suspends | channels stay claimed |
| OWN-M1 | `test_dw_mshc.c`, `test_dwcmshc.c`, DMA builds | data time-out with the DMA active; the reset bits clear after k polls | `KW_ETIMEOUT`, `stuck == 0`, buffer unmapped, clocks on; no access of the model behind the unmap; the repeat succeeds by DMA | passes before, too: the guard that nothing regresses |
| OWN-M2 | both, with B1, B2 | reset bits stay 1, DMA NOT stopped, clocks that can be switched off; then the rest of the read, a second read, `kw_pm_suspend()`, `kw_pm_resume()`, `remove()` | request `KW_ENODEV` with HOST; `stuck == 1`; bus clock count 0; buffer unmapped; fatal hook not called; no access of the model; the read `KW_ENODEV`, the second `KW_EIO`, suspend `KW_OK`, resume: one failure `KW_EIO`; 0 register accesses and 0 clock enables from the latch on; `live == 0`, enables == disables | unmapped with the DMA running: violation |
| OWN-M3 | `test_mmc_sweep.c`: `test_stuck_read_live`, `_write_live`, `_attach_live`, `test_dead_*_live` | the existing sweep at every register access, with B2 instead of `mmc_hw_stop_dma()` | results only `KW_OK`, `KW_ETIMEOUT`, `KW_EIO`, `KW_ENODEV`; whenever a request returns with `stuck == 0` the model made no access behind the unmap; all-zero reads end in `stuck != 0` | "reads 0" counts as reset done |
| OWN-M4 | both, overlay with a fixed bus clock | OWN-M2 as a read, then as a write (the test's `kw_fatal_hook()` counts and returns) | read: hook called once with 7 before the request returns, `KW_ENODEV`, `stuck == 2`, buffer and table still mapped, `remove()` unmaps nothing, a new probe `KW_EIO` with 0 accesses. Write: hook not called, `stuck == 2` | no hook, unmapped |
| OWN-M5 | both, and the loadable-driver variant | stuck in the EXT_CSD read of the probe (fenced) | probe `KW_EIO` (not `KW_ENODEV`), device failed, clocks balanced, nothing mapped; `kw_mmc_driver_register()` again: `KW_EIO`, 0 accesses, 0 clock enables | probe "not fitted" or `KW_ETIMEOUT`, and a second probe touches the controller |
| OWN-M6 | both | OWN-M2 and OWN-M3 with a buffer off the DMA grid (PIO) | never stuck; results as today | guard |
| OWN-M7 | `test_dw_mshc_kernel.c`, `test_dwcmshc_smp.c` | the handler dispatched on another core behind the latch | 0 register accesses; the line is masked after at most `KW_IRQ_IDLE_LIMIT` runs | guard, with fix 6 |
| OWN-Z | size check of 6.9 in `dma.md` | `ref_m3` with a DMA-330, `xspi` by DMA, one host with `KW_CFG_MMC_DMA` | code growth at most 320 bytes; 0 bytes with `KW_CFG_MMC_DMA=0` in the host objects and in `mmc_core.o` | |

The whole selection of the report (40 cases) is run again; the cases whose expectations change are C15, C19, D4,
`test_debug`, F1 and F2, and the last statement of `finish()` in `dma_suite.c` stays as it is.

## 6. Cost [E], Cortex-M3, `-Os`

| Place | Code | RAM |
|---|---|---|
| `dma_core.c`: lost state, take-over in `kw_dma_request()` | +52 B | 0 |
| `pl330.c`: `late`, stop, probe, remove; minus the kill behind a late DMAGO | +44 B | 0 (padding) |
| `spi_dma.c` | 0 to -8 B | 0 |
| `mmc_core.c` (only with `KW_CFG_MMC_DMA`) | +36 B | 0 (`reserved`) |
| `dw_mshc.c` / `dwcmshc.c` (only with `KW_CFG_MMC_DMA`) | +110 B / +90 B | 0 |
| Largest image: DMA-330, SPI by DMA, one host with internal DMA | about 240 B, 0.2 % of 128 KiB | 0 |

Time: no path with working hardware gains a register access but the eMMC ERROR path (one read of the version register,
one of CTRL, one poll of BMOD that ends at once). A good transfer is untouched.

## 7. Rejected

- **Keep the SPI buffer mapped for ever** (today). Nobody can unmap it later (the job is on a stack), the caller reuses
  it anyway, and on the simulated bus a mapped buffer HIDES a late write, where an unmapped one reports it.
- **A reference of the DMA-330 on itself, or a `remove()` that can refuse.** D5 gets the same from the busy slot without
  a line in the driver core; `remove()` stays "must not fail".
- **Wait for the debug interface inside `pl330_remove()` only.** The wait is bounded, and behind its time-out the unmap
  would be as unfounded as today.
- **Bounce buffers for eMMC by DMA.** 32 KiB of RAM for 64 blocks; the point of the option is zero copies.
- **Block the thread until the host confirms.** A dead controller would hang every user of the storage and the suspend
  of the system, with the lock held, and leave no record.
- **Fatal error for every unconfirmed stop.** A reset where a fence does the job; a dead eMMC host would cost the whole
  system although it can live without storage.
- **Go on without a fence and without a fatal error** (what Linux does). It is the finding of the report: the next use of
  the stack frame of `emmc_ext_csd()` can meet the DMA.
- **Free a lost channel from the handler when its hardware completes.** `kw_dev_put()` under the controller lock in a
  handler for 40 bytes more; the next request does the same work when somebody wants the channel.

## 8. Limits of the design

- Fence (b) holds only if the bus clock of the node is a gate of its own. Two masters behind one gate, or a gate with
  another user that stays on, defeat it, and `kw_clk_disable()` cannot tell. Rule for `soc.dtsi`: the first `clocks`
  entry of a DMA controller and of an eMMC host with `kw,internal-dma` names a gate that no other enabled node names;
  a chip that cannot do that describes the clock as fixed and gets D9. A generator check for it is worth having, and
  is not part of this change.
- Fence (a) holds only while the request lines are low with their enable off (the question in `spi-dma.md` 5 that is now a
  hard rule), and only for what the engine loads from a request. A bus that stalls an engine for longer than the stop
  wait, with data loaded, is outside what software can bound.
- A system with a busy or lost channel does not suspend until its reset.
- `stuck` ends only with a reset of the system: there is no call that tries the controller again.

## 9. Needs confirmation

1. **D9, the fatal error.** It is the only place where this design stops the system. The alternative is to latch the
   host and go on (delete the two lines in `kw_mmc_host_stuck()`), which leaves the read case of claim 2 open on chips
   without a clock gate for the host. Recommended as designed.
2. **[A] DW MSHC:** BMOD.DE and CTRL bit 25 read back as written and stop the internal DMA; BMOD.SWR clears itself;
   the internal DMA runs on the bus clock (`res.clk`), not on "ciu". If the databook has the state field of the internal
   DMA in IDSTS (bits 16:13, 0 = idle), add `(IDSTS & 0x1E000) == 0` to the verification: it is the direct evidence.
3. **[A] DWC_mshc:** the software reset of the data line stops ADMA2 and its bit clears only then; the bus clock is the
   clock of its bus master.
4. **[A] DMA-330:** DBGSTATUS 0 means the instruction was taken and no second one is stored anywhere.
5. Fixes 1 to 11 of the report are not in `work/impl/kw-rtos` yet. Merge them before this change.

## 10. Changes in other notes

`dma.md`: D-list (new decision with D1 to D5 of this note); 3.1 the texts of 3.1 above; 4.1 the five code places,
invariant 6 ("... or lost"), a new invariant 12 (lost slot) and 13 (a pending DMAGO keeps its slot busy); 4.3 `pl330_go()`,
`pl330_stop()`, `pl330_hw_init()`, `pl330_remove()` and the bullet on the late DMAGO at 2369-2372; 4.5 the pattern
(`s == KW_ETIMEOUT`: unmap, `d->dma_dead = 1`, `kw_dma_release()`), the last table row ("unmapped: fence") and the
paragraph under it; 6.6 rows C15, C19, D4. `spi-dma.md`: 3.1 comments, 3.2 rows "Errors" and "After a failure", 5 row
"request enables", 6.2 F1, F2. `emmc.md`: host contract (line 323), 4.11 and 4.12 (`dw_cleanup()`, `sdh_recover()`, the
tails of the requests, "a buffer is unmapped only when the hardware has stopped" now with its evidence), test row
D13 / S13.

## 11. Implementation (2026-12-25, step `dma-ownership`)

Done as designed, with these differences:

- `dw_cleanup()` reads VERID LAST, behind the polls of BMOD and CTRL (3.4 had it first): a controller that loses its clock between
  the version register and the polls would otherwise count as stopped. `sdh_recover()` had that order already.
- `late` of the DMA-330 is cleared by the handler (event or fault of the channel) and by the stop that answers `KW_EIO`, not by
  `pl330_start()`: the ring path does not go through the start, and `kw_dma_start()` has a limit of cycles. `kw_dma_status()` of
  a late channel reports the whole length: its registers are those of the transfer before.
- `kw_dma_request()` retries a lost channel through `dma_free()`.
- The MMC cases are one suite for both hosts, `tests/drivers/mmc/test_mmc_stuck.c` (areas `drv_mmc_stuck_<host>`, `_fixed`,
  `_kernel` and two negative controls), not cases of `test_dw_mshc.c` and `test_dwcmshc.c`. A fault that leaves the DMA alive moves
  one block every 1.2 s, so that the transfer outlasts the software limit. `test_mmc_sweep.c` accepts a host that is off for good.
- OWN-S1 looks at the effect of the fence (a buffer that stays untouched), not at the enables at each `kw_dma_stop()`.

Measured, Cortex-M3, `-Os`, against 6: `dma_core.c` +62, `pl330.c` +120, `spi_dma.c` +12, `mmc_core.c` +32, `dw_mshc.c` +218,
`dwcmshc.c` +158 B. The largest image is +444 B (DW MSHC) or +384 B (DWC_mshc): ABOVE the 320 B of OWN-Z. With
`KW_CFG_MMC_DMA=0` the three objects of class mmc have the same size as before. `kw_dma_start()` on the DMA-330: +3 to +4 cycles.
RAM: +4 B in `struct pl330_data` (there was no padding in front of `prog`), 0 elsewhere.
