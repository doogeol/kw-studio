# I2C target frames: the application's code in control (entry 23:35, points 1 to 7)

Replaces section 2 of `i2c-target.md`; the raw layer (`kw_i2c_target_*`) stays as it is. NOT implemented in the tree.
Experiment: `tmp-i2cf/` (`sh run.sh`): header, core, six commands, host bus model, M3 numbers.

## 0. Result

- **Base: one function of the application per command**, `int fn(struct kw_i2c_frame *f, uint32_t ev)`. It sees every byte as
  it stood on the bus, address bytes included, decides where PARA and DATA end, answers ACK, NACK or hold, and says what is
  sent. It chooses its points (`cmd.at`); between two of them the class core collects the bytes without a call.
- **Fixed rules** are the same command without a function: a register is 28 constant bytes. **Unit**: one function of a
  device. **Port**: one own address. They combine freely. Lines, maps and their hooks go (one way only).

## 1. The header (`kw/drivers/i2c_map.h`)

```c
/* write = DEV+W | SUB[s] | LEN[l] | PARA[p] | DATA[d] | P; a read has Sr DEV+R between PARA and DATA. Every count from 0;
 * DEV+R | DATA[d] | P alone is a read with s = l = p = 0. */
/* Where the function runs: bits of kw_i2c_cmd.at, and `ev` of the call. A point of an empty part runs with the point before
 * it, in this order; a received byte is answered by the last call that it causes. */
#define KW_I2C_AT_SUB 0x0001u /* SUB complete (s = 0: at the address byte), this command has it */
#define KW_I2C_AT_BYTE 0x0002u /* every byte behind SUB: f->byte; before the point it completes */
#define KW_I2C_AT_LEN 0x0004u /* LEN is in: f->len; say what it counts: kw_i2c_frame_set() */
#define KW_I2C_AT_PARA 0x0008u /* f->p bytes of PARA are in; it may ask for more and comes again */
#define KW_I2C_AT_DATA 0x0010u /* write: f->d bytes of DATA are in (same), or the room of recv is full */
#define KW_I2C_AT_READ 0x0020u /* DEV+R, behind Sr or alone, before its ACK: give the answer */
#define KW_I2C_AT_TX 0x0040u /* all given went out, more is wanted: give 1 byte or many; none: 0xFF */
#define KW_I2C_AT_STOP 0x0080u /* ended without error. f->got: DATA bytes received, or sent */
#define KW_I2C_AT_ERR 0x0100u /* refused, cut short or broken: f->why */
/* Results: KW_I2C_T_ACK; negative: NACK, the rest of the frame is refused; KW_I2C_T_HOLD: the clock stands until
 * kw_i2c_frame_reply(); at KW_I2C_AT_SUB also KW_I2C_F_PASS: the next unit that claims this SUB gets it.
 * Context: the interrupt handler, as kw_i2c_target_fn. After a hold the points still due at that byte run inside
 * kw_i2c_frame_reply(), interrupts masked; a second hold at the same byte is a refusal. */
#define KW_I2C_F_PASS 2
typedef int (*kw_i2c_cmd_fn)(struct kw_i2c_frame *f, uint32_t ev);

enum { KW_I2C_FAIL_UNKNOWN, KW_I2C_FAIL_ACCESS, KW_I2C_FAIL_LENGTH, KW_I2C_FAIL_REFUSED, KW_I2C_FAIL_CHECK, KW_I2C_FAIL_ABORT,
       KW_I2C_FAIL_N };
/* The frame, START to STOP, Sr DEV+R included: 56 bytes, inside the port. */
struct kw_i2c_frame {
    uint8_t *b; /* every byte received: b[0] DEV+W (or DEV+R), SUB, LEN, PARA, DATA, b[rd] DEV+R */
    uint16_t n, cap; /* bytes in b; its size. An answer may be built at b + n */
    uint16_t p, d; /* bytes of PARA; of DATA (expected, or to send) */
    uint16_t got; /* DATA bytes received; at STOP of a read: sent */
    uint16_t rd; /* index of DEV+R in b */
    uint8_t s, l; /* bytes of SUB, of LEN: PARA begins at b[1 + s + l] */
    uint8_t byte; /* the byte that just came */
    uint8_t why; /* KW_I2C_FAIL_* */
    uint8_t ph, fl; /* core */
    uint16_t idx; /* SUB - cmd->sub */
    uint32_t sub, len; /* SUB and LEN as numbers */
    const struct kw_i2c_cmd *cmd;
    void *arg; /* of the unit on this port: state that outlives the frame */
    struct kw_i2c_port *port;
    uint32_t token; /* of a hold that begins now */
    uint8_t *io; uint16_t ion; /* core */
};

/* A command: 28 bytes, constant. fn NULL: the rules alone. */
#define KW_I2C_C_R 0x0001u /* may be read (Sr DEV+R, or DEV+R alone later) */
#define KW_I2C_C_W 0x0002u /* DATA may be written; KW_I2C_C_RW 3 */
#define KW_I2C_C_VAR 0x0004u /* write: 0 to data bytes, STOP ends them; else fewer is an error */
#define KW_I2C_C_LEN_ALL 0x0008u /* d = LEN - para; else d = LEN. Not with KW_I2C_AT_LEN */
#define KW_I2C_C_AT_STOP 0x0010u /* mem is written at a STOP without error; else at the last DATA byte */
#define KW_I2C_C_RUN 0x0020u /* mem is span + 1 bytes; DATA runs on through them from SUB */
#define KW_I2C_C_RCOUNT 0x0040u /* the answer of the rule begins with a count byte */
#define KW_I2C_C_PEC 0x0080u /* the last DATA byte is the SMBus PEC of the frame: checked, made */
#define KW_I2C_C_HOLD 0x0100u /* ready-made functions hold; a thread replies */
struct kw_i2c_cmd {
    uint32_t sub; /* first SUB */
    uint16_t span; /* so many more follow, same kind: f->idx */
    uint16_t flags; /* KW_I2C_C_* */
    uint8_t len; /* bytes of LEN: 0, 1 or 2 (high byte first) */
    uint8_t para; /* bytes of PARA, until the function says otherwise */
    uint16_t data; /* bytes of DATA; with LEN or VAR the most */
    uint16_t at; /* KW_I2C_AT_* */
    uint16_t aux; /* for the ready-made functions: bits */
    void *mem; /* rule: (span + 1) x data bytes: DATA is stored there whole, the answer comes from there */
    kw_i2c_cmd_fn fn;
    void *obj; /* for fn */
};
/* A unit: one function of a device: 12 bytes, constant. */
#define KW_I2C_U_SUB_LE 0x01u /* SUB: low byte first */
struct kw_i2c_unit {
    const struct kw_i2c_cmd *cmds; /* sorted by sub, no overlap; or NULL */
    const struct kw_i2c_cmd *any; /* every other SUB of this length; or NULL */
    uint16_t n;
    uint8_t sub_len; /* s: 0 to 4. 0: it has the frame from the address byte on */
    uint8_t flags;
};
struct kw_i2c_use { struct kw_i2c_use *next; const struct kw_i2c_unit *unit; void *arg; }; /* a unit on a port: 12 bytes */
/* A port: one own address or masked group: 96 bytes. */
struct kw_i2c_port {
    struct kw_i2c_frame f;
    struct kw_i2c_use *uses;
    const struct kw_device *bus;
    uint16_t stat[KW_I2C_FAIL_N]; /* counters, stop at 65535 */
    uint8_t pend, held, smin; /* core */
    struct kw_i2c_target tgt;
};

/* Answers as->addr (mask, hold_ms, flags) of bus. buf, cap: room for the bytes that are kept: 1 + s + l + p + d, + 1 for
 * DEV+R and an answer built in it. Results of kw_i2c_target_register(). Thread. */
int kw_i2c_port_bind(struct kw_i2c_port *p, const struct kw_device *bus, const struct kw_i2c_target *as, void *buf, uint32_t cap);
int kw_i2c_port_unbind(struct kw_i2c_port *p); /* as kw_i2c_target_unregister() */
/* Adds unit behind those that are there; first != 0: in front. KW_EEXIST: first is 0 and a command of it shares a SUB with
 * one of a unit of the same sub_len. KW_EINVAL: a rule needs more room than cap. Any context but a function. */
int kw_i2c_port_attach(struct kw_i2c_port *p, struct kw_i2c_use *u, const struct kw_i2c_unit *unit, void *arg, int first);
/* On return unit and arg are not used any more; a frame on it is refused to its end. Thread. */
int kw_i2c_port_detach(struct kw_i2c_port *p, struct kw_i2c_use *u);

/* Parts, for the function and for the thread that holds the frame (&p->f is stable until its reply). */
void kw_i2c_frame_set(struct kw_i2c_frame *f, uint32_t p, uint32_t d); /* PARA has p bytes and DATA d; not fewer than came */
/* The next DATA bytes go to buf, not to b. Call it up to KW_I2C_AT_PARA, or at KW_I2C_AT_DATA, which then also comes when
 * len of them are there: give the next room. */
void kw_i2c_frame_recv(struct kw_i2c_frame *f, void *buf, uint32_t len);
/* The answer, or its next piece; buf lives to the end of the frame. */
void kw_i2c_frame_send(struct kw_i2c_frame *f, const void *buf, uint32_t len);
uint8_t *kw_i2c_frame_room(struct kw_i2c_frame *f); /* inline: f->b + f->n; cap - n bytes are free */
uint8_t *kw_i2c_frame_para(struct kw_i2c_frame *f); /* inline: f->b + 1 + f->s + f->l */
uint8_t *kw_i2c_frame_data(struct kw_i2c_frame *f); /* inline: behind PARA */
uint8_t kw_i2c_pec(uint8_t crc, const void *buf, uint32_t len); /* CRC-8, polynomial 7, carried on from crc */
/* Ends hold `token`: verdict KW_I2C_T_ACK or negative. KW_ENOENT: it is over. Any context but a function.
 * kw_i2c_port_held(): the token of the hold that waits now, or 0. */
int kw_i2c_frame_reply(struct kw_i2c_port *p, uint32_t token, int verdict);
uint32_t kw_i2c_port_held(struct kw_i2c_port *p);
/* Copy a value of a rule whole, against every handler. Any context but a function. */
void kw_i2c_val_get(void *dst, const void *mem, uint32_t len);
void kw_i2c_val_set(void *mem, const void *src, uint32_t len);
/* Ready-made functions (cmd.obj, cmd.aux): semaphore, notification bits, event bits, work item, struct kw_i2c_rec { port;
 * token; sub; len; ev; data[] } (PARA and DATA) to a queue; a full queue refuses. With KW_I2C_C_HOLD they hold. */
int kw_i2c_do_sem(struct kw_i2c_frame *f, uint32_t ev); /* and kw_i2c_do_notify, _evt, _work, _msgq */
uint32_t kw_i2c_map_purge(uintptr_t lo, uintptr_t hi); /* unload of a module */
```

## 2. The rules

1. **Who gets the frame.** Units are asked in the order of attach, shorter `sub_len` first. A unit claims a SUB by its table, else by `any`; the first claim wins and may pass on at `KW_I2C_AT_SUB`.
   Nobody: NACK. A SUB above 4 bytes: a unit with `sub_len` 0, whose function takes it as PARA.
2. **DEV+R alone.** First the units with `sub_len` 0; else the command of the last write frame of the port, with its `sub`,
   `idx`, `arg`. None: NACK.
3. **Write part ended by Sr.** DATA came, or the command is not readable: the frame ends there. Else it stays open: Sr DEV+R
   for this port goes on with it, anything else closes it first. If Sr addresses another device, `KW_I2C_AT_STOP` comes late,
   at the next START for this port; a rule has nothing to commit then.
4. **Too many, too few.** A byte behind the last expected one, DATA without `KW_I2C_C_W`, a byte that does not fit into `b`
   (long data: `kw_i2c_frame_recv()`): NACK at that byte. A frame that ends inside SUB, LEN, PARA, or inside DATA without
   `KW_I2C_C_VAR`: dropped. Every failure: counter, then `KW_I2C_AT_ERR`.
5. **To a thread.** Not waiting: a function at `KW_I2C_AT_STOP` wakes it. Waiting: the function answers `KW_I2C_T_HOLD` at
   any point; the thread reads `p->f`, may call set/recv/send, then replies.
6. **Unused costs nothing.** `KW_CFG_I2C_MAP` 0: no code. No `KW_I2C_AT_BYTE`: no call per byte. A ready-made function that
   no table names is not linked.

## 3. Six commands (`tmp-i2cf/ex.c`, compiled, run on the host model and on the M3 emulator)

Address 0x48 carries four units (registers, vendor, download, queue); the queue unit is also on 0x0C. Prefixes
are left out here: `AT_x`, `C_x`, `ACK`, `NACK`, `HOLD`, `PASS`.

**1, 2: no function.** Registers; `0x30 | LEN | PARA[2] | DATA[LEN-2]` goes whole to a thread at STOP.

```c
static const struct kw_i2c_cmd reg_cmds[] = {
    { .sub = 0x00, .flags = C_R, .data = 2, .mem = (void *)id },
    { .sub = 0x02, .flags = C_RW, .data = 2, .mem = &limit, .at = AT_DATA, .fn = kw_i2c_do_sem, .obj = &limit_sem },
    { .sub = 0x10, .span = 15, .flags = C_RW | C_RUN, .data = 1, .mem = cal },
    { .sub = 0x30, .flags = C_W | C_LEN_ALL, .len = 1, .para = 2, .data = 32, .at = AT_STOP,
      .fn = kw_i2c_do_msgq, .obj = &cmd_q },
};
static const struct kw_i2c_unit reg_unit = { .cmds = reg_cmds, .n = 4, .sub_len = 1 };
```

**3: logic at every byte.** An unlock key, refused at the first wrong byte.

```c
static int unlock_fn(struct kw_i2c_frame *f, uint32_t ev) /* { .sub = 0x5A, .flags = C_W, .data = 4, .at = AT_BYTE | AT_DATA | AT_ERR } */
{
    static const uint8_t key[4] = { 0xC0, 0xDE, 0x12, 0x34 };
    if (ev == AT_BYTE) return f->byte == key[f->got - 1u] ? ACK : NACK;
    ((struct dev *)f->arg)->unlocked = (ev == AT_DATA);
    return ACK;
}
```

**4: no table can say it.** `0x40 | op | args | block | CRC`: op says how many 2-byte arguments follow, the last argument how
long the block is; the CRC covers every byte from DEV+W on.

```c
static int vend_fn(struct kw_i2c_frame *f, uint32_t ev) /* { .sub = 0x40, .flags = C_W, .para = 1, .at = AT_PARA | AT_DATA } */
{
    uint8_t *pa = kw_i2c_frame_para(f);
    if (ev == AT_PARA) {
        if (f->p == 1 && (pa[0] & 3u)) { /* the opcode is in */
            kw_i2c_frame_set(f, 1u + 2u * (pa[0] & 3u), 1);
            return ACK; /* comes again when the arguments are in */
        }
        kw_i2c_frame_set(f, f->p, (f->p > 1 && (pa[0] & 0x80u) ? pa[f->p - 1u] : 0u) + 1u);
        return f->n + f->d > f->cap ? NACK : ACK; /* refused at the byte that says the length */
    }
    if (kw_i2c_pec(0, f->b, f->n)) return NACK; /* AT_DATA: the CRC byte */
    return vend_exec(f->arg, pa, f->p, kw_i2c_frame_data(f), f->d - 1u);
}
```

**5: a state over many frames.** `0xD0 size[4]`, `0xD1 seq data...` repeated, `0xD2`. A wrong sequence number is refused before
any data; data goes straight into the page; a full page holds the clock while a thread programs it.

```c
static int dl_fn(struct kw_i2c_frame *f, uint32_t ev) /* three commands, one function; 0xD1: C_W | C_VAR, para 1, data 65535 */
{
    struct dl *s = f->arg; uint8_t *pa = kw_i2c_frame_para(f);
    if (ev == AT_ERR) { s->open = 0; return ACK; } /* a broken frame ends it */
    switch (f->sub) {
    case 0xD0: memcpy(&s->size, pa, 4); s->off = 0; s->fill = 0; s->seq = 0; s->open = 1; return ACK; /* at PARA */
    case 0xD1:
        if (ev == AT_PARA) {
            if (!s->open || pa[0] != s->seq) return NACK;
            kw_i2c_frame_recv(f, s->page + s->fill, sizeof s->page - s->fill);
            return ACK;
        }
        if (ev == AT_DATA) { s->tok = f->token; kw_sem_give(&s->work); return HOLD; } /* page full */
        s->fill = (uint16_t)((s->fill + f->got) % sizeof s->page); s->seq++; /* at STOP */
        return ACK;
    default: s->open = (s->off + s->fill == s->size) ? 2 : 0; return ACK; /* 0xD2, at STOP */
    }
}
/* thread: program the page; s->off += 256; kw_i2c_frame_recv(&port.f, s->page, 256); kw_i2c_frame_reply(&port, s->tok, ACK); */
```

**6: a different answer to every read, one function on two addresses.** DEV+R alone on 0x48 gives the next events of a queue,
one per byte clocked; on the alert address 0x0C it says who called, once.

```c
static int evq_fn(struct kw_i2c_frame *f, uint32_t ev) /* unit { .any = &evq_cmd, .sub_len = 0 }; at SUB | READ | TX | STOP */
{
    struct evq *q = f->arg;
    switch (ev) {
    case AT_SUB: return (f->b[0] & 1u) ? ACK : PASS; /* a write: the other units */
    case AT_READ:
        q->given = 0;
        if ((f->b[f->rd] >> 1) == 0x0C) {
            if (!q->alert) return NACK;
            q->alert = 0; q->out = 0x48u << 1; kw_i2c_frame_send(f, &q->out, 1);
            return ACK;
        } /* fall through */
    case AT_TX:
        if (f->port->tgt.addr == 0x0C) return NACK;
        q->out = 0;
        if (q->head != q->tail) { q->out = q->ring[q->tail]; q->tail = (q->tail + 1u) & 31u; q->given++; }
        kw_i2c_frame_send(f, &q->out, 1);
        return ACK;
    default: if (q->given > f->got) q->tail = (q->tail - 1u) & 31u; return ACK; /* STOP: an unsent event comes back */
    }
}
```

Host run (`tmp-i2cf/out.txt`): all six behave as written, each refusal at the byte named. A second claim on SUB 0x02: attach
behind gives `KW_EEXIST`; in front it is asked first.

## 4. Cost on the Cortex-M3

`kw_i2c_port_event()` with the function it calls (`tmp-i2cf/m3.txt`; `-Os`, emulator and timing table of `tmp-i2ct`, one core,
no locks); prototype core 2,078 bytes of code. Interrupt entry, driver and class core come on top: 51 instr. / 96-110 cycles
for a byte inside a block, about 100 / 184-216 for a byte that calls a handler (`i2c-target.md`, section 0).

| Event | instr. | cycles |
|---|---|---|
| byte inside SUB, LEN, PARA, DATA or the answer, no `KW_I2C_AT_BYTE` | 0 | 0 |
| byte with `KW_I2C_AT_BYTE` (key compare) / also completing DATA | 122 / 145 | 211-249 / 247-299 |
| START of a write / with a unit without SUB that passes | 86 / 239 | 161-193 / 413-495 |
| last SUB byte, command found in unit 1 / unit 3 of 3 | 295 / 379 | 488-596 / 595-731 |
| Sr DEV+R, 2 bytes from memory / DEV+R alone to a function | 112 / 248 | 191-223 / 426-496 |
| next byte from a function (`KW_I2C_AT_TX`) / STOP, with a function | 73 / 63, 90 | 128-148 / 110-138, 158-192 |

A register write of 16 bytes is 3 calls of this layer. At 48 MHz and 400 kHz a byte is 1,080 cycles: a byte with a function
(400-470 with the entry) takes 40 %; the SUB byte (670-950) needs the controller to hold the clock, as today, and is dearer
than in the present helper (243 instr. with the entry): the price of several units per address.

## 5. What changes, and what is not proven

Mapping: line -> command (`len` -> `data`); map -> unit; `map_bind*`, `_event` -> `port_bind` + `port_attach`; `map_add/remove`
-> `port_attach(first)`, `port_detach`; `L_COUNT` -> `.len = 1` or `C_RCOUNT`; `L_NOW` -> `AT_SUB`; `L_AT_END` -> `C_AT_STOP`;
`L_SENT` -> `AT_STOP` with `f->got`; auto-increment over lines -> one command with `C_RUN`; `find` -> a unit with `any` or
`sub_len` 0; `check` -> `C_PEC` or the function; `fail` -> `AT_ERR`; `act_*` -> `do_*`; `map_reply(data)`, `_get/_set` ->
`frame_send` + `frame_reply`, `val_get/_set`.

Not in the prototype, so not proven: `C_RCOUNT`, `C_PEC`, the ready-made functions on the real kernel, unbind, detach, purge,
`_held`, `_val_*`, locks, two cores, hold time-outs. The bus model stands in for the class core (not `i2c_target.c`) and answers
a hold at once. The tests of `i2c-target.md` section 6 have to be rewritten.

Open for the owner: (a) LEN stands in the write part, also for a read; a count byte inside an answer is `C_RCOUNT` or the
function's own byte. (b) LEN of 2 bytes is high byte first; else a function at `KW_I2C_AT_LEN`. (c) Rule 3: the late
`KW_I2C_AT_STOP` when Sr goes to another device.
