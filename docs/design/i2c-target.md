# I2C target (slave) role: raw events and sub-address helper

For entry 19:45 of `decisions/shared.md`. Replaces D14 of `bus-class.md` and the target parts of its 3.6, 4.4, 6.3.
Built and run in `design/tmp-i2ct/`: class part (`i2c_target.[ch]`), helper (`i2c_map.[ch]`), target part of a driver for an INVENTED controller
(`xt.[ch]`; like `xi2c` no real chip, never that of the product), examples (`ex.c`), two host tests, `m3/measure.py`. **[M3]** GCC 13.3 `-Os`,
Cortex-M3, the handler executed instruction by instruction, cycles by the timing table of its manual, lower to upper bound; kernel calls not
counted; no chip. **[T]** host test. **[E]** estimate.

## 0. Result, Cortex-M3 first

| Handler run [M3], one core, first instruction to return | instr. | cycles |
|---|---|---|
| byte received / sent inside a block (no call of the application) | 51 / 42 | 96-110 / 83-101 |
| byte with a call of a raw handler | 101 | 184-216 |
| last sub-address byte (decode, lookup, room), table of 1 / 4 / 256 lines | 243 / 234 / 343 | 435-523 / 423-513 / 570-692 |
| last byte of a 4-byte value: copied as one value, semaphore action | 306 | 579-703 |
| check byte of a frame: sum over 5 bytes, action that resumes a thread | 314 | 572-690 |
| emergency command: entry of the handler to the first instruction of its function | 195 | 348-406 |
| read handed to a thread, clock held / `kw_i2c_map_reply()` with 16 bytes | 334 / 241 | 616-710 / 441-551 |

Plus about 60 cycles per interrupt for entry, dispatch and return [E]. Two cores: +8 instructions per run, +18 per helper event, plus the spinlocks.
Bytes [M3]: class part 1,614; helper 2,318 + the actions a table names (40 to 112 each) + purge 132; driver part 512. RAM: 88 per controller (48 of
it the hold timer), 68 per own address of the helper + its staging buffer, 20 per map. Role off: 0 bytes (D9).

- **D1. Two public layers.** RAW: four events per own address in the interrupt handler, any protocol, no notion of a sub-address. HELPER
  (`KW_CFG_I2C_MAP`): a raw handler that turns exchanges into accesses to table lines; every piece can be replaced.
- **D2. The five Linux events go:** `START`, `RX`, `TX`, `END` instead. `END` tells STOP from a repeated START and from an error and gives the
  bytes that really went out. Every `START` answered with ACK or HOLD gets exactly one `END`, before the next `START`.
- **D3. The unit is a block; a byte is a block of 1.** The handler says how many bytes the next event covers; inside a block the class, or FIFO or
  DMA of the driver, moves the bytes without a call.
- **D4. HOLD.** A handler may answer "hold the clock"; `kw_i2c_target_reply()` answers later from a thread, a work item or another handler, with a token:
  a late answer never reaches another exchange. Limit per own address (`hold_ms`, default 25, never unlimited: the bus stands still). Time up: `END`
  with `KW_ETIMEOUT`, the rest is refused (NACK, 0xFF), counted. Bus error or controller reset: `END` with `KW_EIO`. Unregister or cut: no event, clock
  released. A reply after any of them: `KW_ENOENT`.
- **D5. Several own addresses:** `KW_CFG_I2C_TARGET_SLOTS` (2) per controller, each a `const` object with handler and argument. Masks, general call,
  hold and others are capabilities (section 6).
- **D6. Lock.** The handler runs with `bus.irq_lock` held, interrupts masked: the lock the driver holds anyway (it moves into the class part). Device
  lines are on one core (shared 11), so it only keeps threads of the other core out of `reply`, `unregister`, `cut` and the controller role for one run.
  It is NOT released around the call (19:45 item 3: "where possible"): that would cost two lock round trips and a state re-check per event. A handler
  may use kernel calls marked "any" or "interrupt with KW_NO_WAIT", registers, any-context calls of other devices; no `kw_i2c_*()` on the same
  controller, nothing that waits.
- **D7. Both roles on one controller.** The target role never takes the bus mutex. A transfer as controller while an own exchange runs or is held:
  `KW_EBUSY`; addressed while starting one: `KW_EAGAIN`. A thread that answers a hold must not need the same bus.
- **D8. Suspend:** `KW_EBUSY` while an exchange is open or a target without `KW_I2C_TGT_WAKE` is registered; with it the address match wakes the
  system and the clock is held until `resume()` is done.
- **D9.** `KW_CFG_I2C_TARGET` stays (0 in BL0/BL1); every controller driver implements the role, every reference board sets it. With 0 nothing is
  declared, no stub remains (a module that needs it: `KW_ENOSYM`).

## 1. RAW layer (`kw/drivers/i2c.h`)

```c
#define KW_I2C_TEV_START 0u /* own address seen: x->addr, x->flags. Write: may set the room of the first block (preset 1 byte); read: may give
                             * the first block at once (preset none: a TX event follows) */
#define KW_I2C_TEV_RX    1u /* the block x->buf[0 .. x->len) is full; the result answers its last byte */
#define KW_I2C_TEV_TX    2u /* more is wanted: set x->buf, x->len (1 or more) */
#define KW_I2C_TEV_END   3u /* x->status: KW_I2C_END_STOP 0, KW_I2C_END_RESTART 1 (repeated START), KW_EIO (bus error, reset), KW_ETIMEOUT
                             * (hold). x->count: data bytes of the exchange. x->len: write: bytes in x->buf since the last RX; read: bytes
                             * of the last block that went out. Result ignored */
#define KW_I2C_T_ACK   0    /* START, RX: acknowledge. TX: the data is in x->buf, x->len */
#define KW_I2C_T_HOLD  1    /* keep SCL low until kw_i2c_target_reply(x->bus, x->token, ...); without KW_I2C_TCAP_HOLD as NACK, counted */
#define KW_I2C_T_NACK  (-1) /* or any negative value. START: address refused (KW_I2C_TCAP_ADDR_NACK; else every byte refused, 0xFF sent), no
                             * further event. RX: this byte refused (KW_I2C_TCAP_BYTE_NACK; else the next). TX: 0xFF to the end */
/* x->flags: KW_I2C_TF_READ 1, KW_I2C_TF_RESTART 2 (no STOP since the exchange before), KW_I2C_TF_GENCALL 4 */

/* The exchange of a controller, 24 bytes; for the handler only inside its call. buf and len always describe the block that the next RX or
 * TX event reports; the handler changes them when it wants another. A buffer must live until END. */
struct kw_i2c_txn {
    uint8_t *buf;           /* the block (read: only read through) */
    uint16_t len, pos;      /* its bytes; class and driver: those done */
    uint16_t count;         /* data bytes of the exchange reported so far */
    uint8_t  addr, flags;   /* the address that matched; KW_I2C_TF_* */
    uint32_t token;         /* for the reply to a HOLD returned now; never 0 */
    const struct kw_device *bus;
    int8_t   status;        /* END */
    uint8_t  slot, st, one; /* class */
};
/* Handler of an own address. Interrupt handler, bus.irq_lock held, the clock stands still: short. What it may call: D6. */
typedef int (*kw_i2c_target_fn)(void *arg, uint32_t event, struct kw_i2c_txn *x);
struct kw_i2c_target {      /* one own address: 16 bytes, may be const */
    kw_i2c_target_fn fn;
    void *arg;
    uint16_t addr, mask;    /* 7 bits; address bits not compared (KW_I2C_TCAP_MASK), 0 = exact */
    uint16_t hold_ms;       /* limit of one HOLD; 0 = KW_CFG_I2C_TARGET_HOLD_MS */
    uint16_t flags;         /* KW_I2C_TGT_GENCALL 1: also address 0; KW_I2C_TGT_WAKE 2: wakes the system */
};
struct kw_i2c_tstat { uint16_t fill, refused, hold_timeout, errors; }; /* 0xFF sent; refused; holds timed out; error ENDs */

/* Begins to answer to t->addr with t->fn(t->arg, ...); holds a reference on the controller. KW_OK; KW_EINVAL; KW_ENOTSUP: no target role, a
 * mask or flag the controller lacks; KW_EBUSY: t is registered, or two would answer one address; KW_ENOMEM: no own address free;
 * KW_ENODEV; KW_EISR. Thread. */
int kw_i2c_target_register(const struct kw_device *bus, const struct kw_i2c_target *t);
/* Stops answering. On return the handler is not running and never called again, none of its buffers is used again, a held clock is
 * released; an exchange in progress is refused to its end, without END. KW_OK; KW_ENOENT; KW_EISR. Thread. */
int kw_i2c_target_unregister(const struct kw_device *bus, const struct kw_i2c_target *t);
/* Answers the HOLD that got `token`: verdict, buf, len as the handler would return and set them (not HOLD; NULL: block unchanged).
 * KW_OK; KW_ENOENT: that hold is over, nothing changed; KW_EINVAL. Any context but a handler of this controller. */
int kw_i2c_target_reply(const struct kw_device *bus, uint32_t token, int verdict, void *buf, uint32_t len);
/* Refuses the rest of the exchange in progress on t as unregister does; t stays registered. KW_OK; KW_ENOENT: none. Contexts as reply. */
int kw_i2c_target_cut(const struct kw_device *bus, const struct kw_i2c_target *t);
int kw_i2c_target_get_stats(const struct kw_device *bus, struct kw_i2c_tstat *out); /* copies the counters; KW_OK; contexts as reply */
/* Unload: unregisters every target whose object, handler or argument lies in [lo, hi). Their number. Thread. */
uint32_t kw_i2c_target_purge(uintptr_t lo, uintptr_t hi);
```

## 2. Helper (`kw/drivers/i2c_map.h`, `drivers/i2c/i2c_map.c`)

A **map** (`const`) is a sorted table of lines plus hooks; a **port** (RAM) is one own address served by a map, with the state of its exchange. A
write is "sub-address, data"; a read answers from the sub-address the last write left. A line covers `sub .. sub + span`, `len` bytes each.

```c
#define KW_I2C_L_R      0x001u /* may be read */
#define KW_I2C_L_W      0x002u /* may be written; KW_I2C_L_RW 3 */
#define KW_I2C_L_VAR    0x004u /* 1 to len bytes; the end of the exchange ends the value */
#define KW_I2C_L_COUNT  0x008u /* a count byte (0 to len) precedes the data, in both directions */
#define KW_I2C_L_NOW    0x010u /* len 0: act at the sub-address byte, before its ACK; without it at STOP */
#define KW_I2C_L_AT_END 0x020u /* store and act when the exchange ended without error; a longer frame is dropped whole */
#define KW_I2C_L_NOINC  0x040u /* the sub-address stays after a value (stream, FIFO) */
#define KW_I2C_L_HOLD   0x080u /* the ready-made actions answer HOLD: a thread calls kw_i2c_map_reply() */
#define KW_I2C_L_SENT   0x100u /* after a read: fn with KW_I2C_OP_SENT 3, a->len bytes went out */
#define KW_I2C_L_NOCHK  0x200u /* no check bytes on this line */
/* a->op: KW_I2C_OP_WRITE 0: a value has arrived (a->data, a->len); KW_I2C_OP_READ 1: a value is wanted: fill a->data (room a->len, preset
 * from mem), set a->len; KW_I2C_OP_CMD 2: the sub-address alone was written */
/* p->stat[]: */ enum { KW_I2C_FAIL_UNKNOWN, _ACCESS, _LENGTH, _REFUSED, _CHECK, _ABORT, KW_I2C_FAIL_N };

struct kw_i2c_acc { struct kw_i2c_port *port; uint32_t sub; uint8_t *data; uint16_t len; uint8_t op, reserved; };
/* An action. In the handler, locks of controller and map held: it may call what a raw handler may, and no kw_i2c_map_*(). KW_OK;
 * negative: the byte is refused and counted; KW_I2C_T_HOLD: a thread answers with kw_i2c_map_reply(a->port, ...). */
typedef int (*kw_i2c_act_fn)(const struct kw_i2c_line *l, struct kw_i2c_acc *a);
struct kw_i2c_line {           /* 24 bytes */
    uint32_t sub;              /* first sub-address */
    uint16_t span;             /* further sub-addresses */
    uint16_t len;              /* bytes per sub-address; with VAR or COUNT the most; 0 = command without data */
    uint16_t flags, aux;       /* KW_I2C_L_*; bits for kw_i2c_act_notify() and kw_i2c_act_evt() */
    void *mem;                 /* (span + 1) x len bytes, or NULL */
    kw_i2c_act_fn fn;          /* or NULL: memory only */
    void *obj;                 /* for fn: semaphore, thread, event object, work item, queue, or its own */
};
struct kw_i2c_dline { struct kw_i2c_dline *next; struct kw_i2c_line line; }; /* a line added at run time */
struct kw_i2c_map {            /* 28 bytes, const: KW_I2C_MAP_DEFINE(name, lines, sub_len, flags, .check = ..., .chk_len = ...) */
    const struct kw_i2c_line *lines; uint16_t n;
    uint8_t sub_len;           /* bytes of a sub-address: 0 to KW_CFG_I2C_MAP_SUB_MAX (4); above 4 with find */
    uint8_t flags;             /* KW_I2C_MAP_SUB_LE 1: low byte first; KW_I2C_MAP_NOINC 2: no auto-increment */
    uint8_t chk_len;           /* check bytes behind the data of every line */
    const struct kw_i2c_line *(*find)(struct kw_i2c_port *p, const uint8_t *key); /* own decoder: sets p->sub, returns the line or NULL */
    int  (*check)(const struct kw_i2c_acc *a); /* a->data: count byte and data, a->len bytes. WRITE: KW_OK if the check bytes behind them
                                * fit; READ: writes them there. Ready: kw_i2c_check_sum8, kw_i2c_check_pec */
    void (*fail)(struct kw_i2c_port *p, uint32_t why); /* after every count in p->stat[why]; in the handler */
    struct kw_i2c_map_data *d; /* 20 bytes of RAM: lock, added lines, ports */
};
struct kw_i2c_rec { struct kw_i2c_port *port; uint32_t sub; uint16_t len; uint8_t op, reserved; uint8_t data[]; }; /* for kw_i2c_act_msgq */

/* The raw handler of a port (arg = the port). Public: an own handler may look at an event and pass it on. */
int kw_i2c_map_event(void *port, uint32_t event, struct kw_i2c_txn *x);
/* Serves own address addr of bus with m. stage: room for the longest value that is no plain byte range, with count and check bytes.
 * KW_OK; KW_EINVAL: table not sorted, lines overlap, sub_len; else as kw_i2c_target_register(). Unbind: as _unregister(). Thread. */
int kw_i2c_map_bind(struct kw_i2c_port *p, const struct kw_i2c_map *m, const struct kw_device *bus, uint32_t addr, void *stage, uint32_t stage_len);
int kw_i2c_map_unbind(struct kw_i2c_port *p);
/* Adds a line at run time (callback, wake-up, memory): it wins over the table. Removes it: on return it is not used again, an exchange
 * that was on it is refused to its end. KW_OK; remove: KW_ENOENT. Thread. */
int kw_i2c_map_add(const struct kw_i2c_map *m, struct kw_i2c_dline *dl);
int kw_i2c_map_remove(const struct kw_i2c_map *m, struct kw_i2c_dline *dl);
/* Answers the HOLD of an action. Read: data, len = the value (copied). Write: verdict KW_OK or negative for the byte. KW_OK; KW_ENOENT:
 * the hold is over. Any context but the handler. */
int kw_i2c_map_reply(struct kw_i2c_port *p, int verdict, const void *data, uint32_t len);
/* For threads: copy a value of a line in one piece, against the handler on any core. Not in an action. */
void kw_i2c_map_get(const struct kw_i2c_map *m, void *dst, const void *mem, uint32_t len);
void kw_i2c_map_set(const struct kw_i2c_map *m, void *mem, const void *src, uint32_t len);
/* Unload: removes added lines and ports that lie in [lo, hi) or point into it. Their number. Thread. */
uint32_t kw_i2c_map_purge(uintptr_t lo, uintptr_t hi);
/* Ready-made actions (on WRITE and CMD, on READ only with KW_I2C_L_HOLD): kw_i2c_act_sem gives l->obj a token; _notify sets l->aux in the
 * notification bits of thread l->obj; _evt in an event object; _work submits l->obj to kw_sys_workq; _msgq sends a struct kw_i2c_rec with
 * the data to queue l->obj (full: KW_EAGAIN). */
```

Rules [T]:
- **Where a value goes.** A plain byte range (`len` 1, memory, no check) is written straight into `mem` and read out of it: one action call per write,
  with first sub-address and length. Every other value is staged and copied in one piece at its last byte (read: snapshot at its first): no half value
  is ever visible. Threads use `kw_i2c_map_get/_set`.
- **When the action runs:** at the last byte of the value, before its ACK; per byte: `len` 1 without memory; at the end of the exchange: `AT_END`; at
  the sub-address byte: `NOW`. A command (`len` 0) acts at STOP only if this exchange named it and nothing followed: "sub-address, repeated START,
  read" is none, nor one that auto-increment reaches.
- **Never silent.** Unknown sub-address, write to a read-only line, byte beyond a command or an `AT_END` frame, count above `len`, wrong check, action
  refuses (queue full): NACK of that byte and a count. Value cut short, count byte without all its data, error END: dropped, counted. Read of an unknown
  or write-only sub-address: address refused, or 0xFF, counted. A read moves the pointer by what really went out, even if the IP fetches ahead.
- **Lookup.** Added lines first (linear, about 8 cycles each [E]), then an own `find` or a binary search (about 25 cycles per halving [M3]). Contiguous
  byte registers belong in ONE line with a span (110 cycles a byte); as 1-byte lines each byte is an event (564-670).

## 3. Who uses it, and unload

- **Application in the firmware:** `static const` tables, static ports, `kw_i2c_map_bind()` at start; or `kw_i2c_target_register()` with its own handler.
  **Driver of the firmware** (child node of the controller, own address in `reg`): the same in `probe()`, `unbind` in `remove()`.
- **Loadable module:** tables in its image, ports in its data, `bind` in `init()`, `unbind` in `exit()`; it may add lines to a map of the firmware. Export
  groups `i2c`, `i2c_map`. Unload without `exit()` (shared 16 step 4): `kw_dev_cb_purge()` calls `kw_i2c_map_purge()`, then `kw_i2c_target_purge()`: an
  exchange in progress is refused to its end, a held clock released, nothing of the range is used after the return [T]; a count other than 0 is
  "alive" in step 5. A killed thread that owed an answer: the hold ends by its limit.

## 4. Five examples (`tmp-i2ct/ex.c`, compiled and run [M3]; each is its table and its functions)

```c
/* E1: register map, 1-byte sub-address, on TWO own addresses. A thread updates e1_status with kw_i2c_map_set(). */
static const struct kw_i2c_line e1_lines[] = {
    { .sub = 0x00, .len = 1, .flags = KW_I2C_L_R,  .mem = (void *)&e1_id },
    { .sub = 0x01, .len = 1, .flags = KW_I2C_L_RW, .mem = &e1_ctrl, .fn = kw_i2c_act_notify, .obj = &ctl_thread, .aux = 0x0001 },
    { .sub = 0x02, .len = 2, .flags = KW_I2C_L_R,  .mem = &e1_status },
    { .sub = 0x10, .span = 3, .len = 4, .flags = KW_I2C_L_RW, .mem = e1_limit, .fn = kw_i2c_act_sem, .obj = &limit_sem },
};
KW_I2C_MAP_DEFINE(e1_map, e1_lines, 1, 0);
    kw_i2c_map_bind(&e1_a, &e1_map, bus0, 0x48, stage_a, 4);  kw_i2c_map_bind(&e1_b, &e1_map, bus0, 0x49, stage_b, 4);

/* E2: 2-byte sub-address, auto-increment into 4 KiB; ONE notification per write. Bound with stage NULL, 0. */
static const struct kw_i2c_line e2_lines[] = {
    { .sub = 0, .span = 4095, .len = 1, .flags = KW_I2C_L_RW, .mem = e2_buf, .fn = kw_i2c_act_notify, .obj = &ctl_thread, .aux = 0x0002 },
};
KW_I2C_MAP_DEFINE(e2_map, e2_lines, 2, 0);

/* E3: frames [command][count][data][sum] that start and stop threads. E4: an emergency command in the same map. */
static int e3_run(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    if (a->len != 2u) return KW_EINVAL; /* NACK, counted */
    e3_speed = (uint16_t)(a->data[0] | a->data[1] << 8);
    return kw_thread_resume(&worker);
}
static int e3_halt(const struct kw_i2c_line *l, struct kw_i2c_acc *a) { return kw_thread_suspend(&worker); }
static int e4_emergency(const struct kw_i2c_line *l, struct kw_i2c_acc *a) /* at the command byte, before its ACK */
{
    kw_reg_write32(OUTPUTS_OFF, 0u);
    return kw_thread_suspend(&worker);
}
static const struct kw_i2c_line e3_lines[] = {
    { .sub = 0x10, .len = 2, .flags = KW_I2C_L_W | KW_I2C_L_COUNT, .fn = e3_run },
    { .sub = 0x11, .len = 0, .flags = KW_I2C_L_W | KW_I2C_L_COUNT, .fn = e3_halt },
    { .sub = 0x12, .len = 8, .flags = KW_I2C_L_W | KW_I2C_L_COUNT, .fn = kw_i2c_act_msgq, .obj = &e3_jobs },
    { .sub = 0xE0, .len = 0, .flags = KW_I2C_L_W | KW_I2C_L_NOW | KW_I2C_L_NOCHK, .fn = e4_emergency },
};
KW_I2C_MAP_DEFINE(e3_map, e3_lines, 1, KW_I2C_MAP_NOINC, .check = kw_i2c_check_sum8, .chk_len = 1);

/* E5: a read that a thread answers while the clock is held: channels 0x40 to 0x47, 16 bytes each. */
static const struct kw_i2c_line e5_lines[] = {
    { .sub = 0x40, .span = 7, .len = 16, .flags = KW_I2C_L_R | KW_I2C_L_HOLD, .fn = kw_i2c_act_msgq, .obj = &e5_asks },
};
KW_I2C_MAP_DEFINE(e5_map, e5_lines, 1, 0);
void e5_thread(void *arg)
{
    struct kw_i2c_rec ask;
    uint8_t data[16];
    (void)kw_i2c_map_bind(&e5_port, &e5_map, bus0, 0x61, e5_stage, sizeof e5_stage);
    for (;;)
        if (kw_msgq_recv(&e5_asks, &ask, KW_FOREVER) == KW_OK)
            (void)kw_i2c_map_reply(ask.port, KW_OK, data, e5_measure(ask.sub - 0x40u, data)); /* KW_ENOENT: the time was up */
}
```

## 5. Cost against the bus

One byte is 9 bit times = `9 x f_cpu / f_scl` cycles; the core clock is not known. Example 48 MHz: 4,320 / 1,080 / 432 cycles a byte at 100 kHz /
400 kHz / 1 MHz. With the entry a byte inside a block (about 170) takes 4 / 16 / 39 % of it, one with a raw handler call (276) 6 / 26 / 64 %, a helper
event (480 to 760, once or twice per exchange) 11-18 / 44-70 / 111-176 %. No run fits one bit time (120 cycles) at 400 kHz: the controller must hold
the clock until served, or own a FIFO. Emergency command: 406 + 60 cycles, under 10 microseconds.

## 6. What a controller driver provides, and the tests

```c
/* struct kw_i2c_ops, instead of target_enable / target_disable: */
    /* t != NULL: answer in own-address slot `slot` to t->addr, t->mask, t->flags; NULL: stop: after the return no START is reported
     * for it and none of its blocks is used. KW_OK. Thread, bus mutex held. */
    int  (*target_set)(const struct kw_device *dev, uint32_t slot, const struct kw_i2c_target *t);
    /* Continues where a HOLD stopped, with verdict (ACK or NACK); after a held TX it fetches with kw_i2c_target_tx(). bus.irq_lock held. */
    void (*target_resume)(const struct kw_device *dev, int verdict);
/* probe(): tcaps = KW_I2C_TCAP_HOLD 1 | _ADDR_NACK 2 | _BYTE_NACK 4 | _MASK 8 | _GENCALL 0x10 | _WAKE 0x20 | _SENT 0x40; slots: own addresses. */
void kw_i2c_target_init(const struct kw_device *dev, uint32_t tcaps, uint32_t slots);
/* In the handler, bus.irq_lock held. Results: KW_I2C_T_ACK, _NACK, _HOLD; _tx(): the byte to send, or KW_I2C_TX_HOLD 0x100. */
int  kw_i2c_target_start(const struct kw_device *dev, uint32_t slot, uint32_t addr, uint32_t flags);
static inline int kw_i2c_target_rx(const struct kw_device *dev, uint32_t byte); /* stores; at a block end: kw_i2c_target_rx_block() */
static inline int kw_i2c_target_tx(const struct kw_device *dev); /* fetches; at a block end: kw_i2c_target_tx_block() */
/* STOP, repeated START, error or reset of the engine: once per START, before the next. unsent: bytes fetched and not sent. */
void kw_i2c_target_end(const struct kw_device *dev, int status, uint32_t unsent);
```

Rules: (1) the IP holds SCL while a target cause waits, or has a FIFO; else section 5 gives deadlines and an overrun is `END` with `KW_EIO`; (2) an
interrupt with an end and the next address: END first; (3) HOLD: keep the clock, switch the interrupt of the causes off, go on in `target_resume()`;
(4) FIFO or DMA: move bytes straight between IP and `x->buf + x->pos`, but the last byte of a written block through `kw_i2c_target_rx()`. Without a
capability: `HOLD`: as NACK, counted; `ADDR_NACK`, `BYTE_NACK`: the refusal reaches the following bytes; `MASK`, `GENCALL`, `WAKE`: register refuses;
`SENT`: counts are upper bounds.

Tests [T, pass], the model as the other controller, random at every step, four IP variants. `test_raw`, 1.2 million exchanges (foreign addresses,
repeated START, STOP, bus error, NACK, reads cut short, random blocks, HOLD ended by reply, time-out, cut or unregister): one END per accepted START,
equal bytes and acknowledges on both sides, exact `count`, dead tokens, no call after unregister. `test_map`, 595,000 exchanges against a byte-wise
reference: memory, pointer, acknowledges, counters, action calls, added lines, a line removed during a hold, full queue, held reads. 19 planted
faults: 16 found, 3 in code the model cannot reach. Both move to `tests/drivers/`; section 0 becomes limits (+12 %).

## 7. Changes and open points

Changed: `kw/drivers/i2c.h`, `i2c_core.c`, `xi2c.[ch]` and model (own addresses, STOP and repeated START apart, not-sent flag, cause mask); new
`i2c_map.[ch]`; options `KW_CFG_I2C_TARGET_SLOTS` (2), `_HOLD_MS` (25), `KW_CFG_I2C_MAP` (0), `_SUB_MAX` (4), `KW_CFG_I2C_REC_MAX` (44). Not yet written:
`kw_i2c_check_pec`. `kw_i2c_act_msgq()` needs `uint32_t kw_msgq_item_size()` from the kernel.

Open: (1) the real controller: own addresses, repeated START reported?, refusal after seeing address or byte?, FIFO, DMA, wake-up, bytes not sent;
(2) core clock and bus speeds; (3) is a hold limit of 25 ms (SMBus) right for the other controllers?; (4) sub-addresses above 4 bytes through `find`:
enough?; (5) an isolated program owns no handler (it would run privileged): both groups `deny` in the first version; (6) wake-up needs a line that
stays enabled in suspend (power code); (7) D6 keeps the handler lock around the call; (8) 10-bit addresses stay out (D13).
