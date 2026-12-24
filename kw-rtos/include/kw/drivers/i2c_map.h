/* Sub-addresses for the target role of class i2c (KW_CFG_I2C_MAP): what another controller writes to and reads from one of our
 * addresses, given as a table.
 *
 * A write is "sub-address, data"; a read answers from the sub-address that the last write has left. Each LINE of the table
 * says for one sub-address, or for a run of them, how long a value is, who may read or write it, where it lies, and what
 * happens: nothing more (memory), a function in the interrupt handler, or an event for a thread, with the data or without. A
 * MAP is a sorted table of lines and the hooks that replace parts of the protocol. A PORT is one own address of a controller
 * that is served by a map; several ports may share one map.
 *
 *     static const struct kw_i2c_line lines[] = {
 *         { .sub = 0x00, .len = 1, .flags = KW_I2C_L_R,  .mem = (void *)&id },
 *         { .sub = 0x02, .len = 2, .flags = KW_I2C_L_RW, .mem = &limit, .fn = kw_i2c_act_sem, .obj = &limit_changed },
 *     };
 *     KW_I2C_MAP_DEFINE(my_map, lines, 1, 0);
 *     static struct kw_i2c_port port;
 *     static uint8_t stage[2];
 *     r = kw_i2c_map_bind(&port, &my_map, bus, 0x48, stage, sizeof stage);
 *
 * All of it stands on kw_i2c_target_register() and is a handler like any other: a protocol that does not fit here is
 * written as a handler of its own, which may pass events on to kw_i2c_map_event().
 *
 * Values. A plain range of bytes (len 1, memory, no check bytes, not KW_I2C_L_NOINC) is written straight into its memory and
 * read out of it, with one call of the action for each write. Every other value is collected in the stage of the port and
 * copied in one piece, so neither side ever sees half a value; threads use kw_i2c_map_get() and kw_i2c_map_set() for the
 * same reason.
 *
 * Nothing is dropped in silence. An unknown sub-address, a write to a read-only line, a byte too many, a count above len, wrong
 * check bytes and an action that says no (its queue is full) are answered with NACK, as far as the controller can, and counted
 * in kw_i2c_port.stat[]; a value that is cut short is dropped and counted. A read of what cannot be read is refused, or gives
 * 0xFF. */
#ifndef KW_DRIVERS_I2C_MAP_H
#define KW_DRIVERS_I2C_MAP_H

#include <kw/drivers/i2c.h>

#if KW_CFG_I2C_MAP
/* ---- lines ------------------------------------------------------------------------------------------------ */
#define KW_I2C_L_R      0x0001u     /* may be read */
#define KW_I2C_L_W      0x0002u     /* may be written */
#define KW_I2C_L_RW     0x0003u
#define KW_I2C_L_VAR    0x0004u     /* write: 1 to len bytes; the end of the exchange ends the value */
#define KW_I2C_L_COUNT  0x0008u     /* a count byte (0 to len) stands in front of the data, in both directions */
#define KW_I2C_L_NOW    0x0010u     /* command (len 0): act at the sub-address byte, before its ACK; else at STOP. One with check
                                     * bytes acts at the last of them, if they are right, with this flag or without. In a map
                                     * without sub-addresses "at the sub-address byte" is at the address of the system */
#define KW_I2C_L_AT_END 0x0020u     /* store and act when the exchange has ended without an error. A longer frame is dropped */
#define KW_I2C_L_NOINC  0x0040u     /* the sub-address stays after a value: a stream, a FIFO */
#define KW_I2C_L_HOLD   0x0080u     /* the ready-made actions answer KW_I2C_T_HOLD: a thread calls kw_i2c_map_reply() */
#define KW_I2C_L_SENT   0x0100u     /* after a read: fn with KW_I2C_OP_SENT. Not for a plain range of bytes */
#define KW_I2C_L_NOCHK  0x0200u     /* no check bytes on this line */

struct kw_i2c_port;
struct kw_i2c_line;

/* Why an action is called: kw_i2c_acc.op. */
#define KW_I2C_OP_WRITE 0u          /* a value has arrived: data, len. It is in the memory of the line already */
#define KW_I2C_OP_READ  1u          /* a value is wanted: fill data (room: len bytes, preset from the memory of the line) and set
                                     * len, 1 or more */
#define KW_I2C_OP_CMD   2u          /* the sub-address alone was written; no data */
#define KW_I2C_OP_SENT  3u          /* len bytes of the value, count and check bytes included, went out */
/* One access, for the time of the call. */
struct kw_i2c_acc {
    struct kw_i2c_port *port;       /* port->tok: the token for kw_i2c_map_reply(), if the action answers KW_I2C_T_HOLD */
    uint32_t sub;                   /* sub-address; of a plain range of bytes the first one that was written */
    uint8_t *data;
    uint16_t len;
    uint8_t  op;                    /* KW_I2C_OP_* */
    uint8_t  reserved;
};
/* An action. It runs in the interrupt handler, with the locks of controller and map held: it may call what the handler of a
 * target may call (kw_i2c_target_fn), and no kw_i2c_map_*(). It is called at the last byte of the value, before its ACK; for a
 * plain range of bytes when the exchange ends or the range is full; see KW_I2C_L_NOW and KW_I2C_L_AT_END.
 * Returns KW_OK; a negative value: the byte is refused and counted; KW_I2C_T_HOLD: the clock is held until
 * kw_i2c_map_reply(). When the exchange is over already, or for KW_I2C_OP_SENT, there is nothing left to refuse or to hold. */
typedef int (*kw_i2c_act_fn)(const struct kw_i2c_line *l, struct kw_i2c_acc *a);

/* One line of a table: 24 bytes, constant. */
struct kw_i2c_line {
    uint32_t sub;                   /* first sub-address */
    uint16_t span;                  /* how many more follow it with values of the same kind */
    uint16_t len;                   /* bytes of a value; with VAR or COUNT the most; 0: a command */
    uint16_t flags;                 /* KW_I2C_L_* */
    uint16_t aux;                   /* for fn: the bits of kw_i2c_act_notify() and kw_i2c_act_evt() */
    void    *mem;                   /* (span + 1) x len bytes, or NULL */
    kw_i2c_act_fn fn;               /* or NULL: memory only */
    void    *obj;                   /* for fn: semaphore, thread, event object, work item, queue, or its own */
};
/* A line that is added at run time with kw_i2c_map_add(). */
struct kw_i2c_dline {
    struct kw_i2c_dline *next;      /* map */
    struct kw_i2c_line line;
};

/* ---- maps --------------------------------------------------------------------------------------------------- */
#define KW_I2C_MAP_SUB_LE 0x01u     /* the low byte of a sub-address comes first; else the high one */
#define KW_I2C_MAP_NOINC  0x02u     /* KW_I2C_L_NOINC for every line */

/* Why something was refused or dropped: index into kw_i2c_port.stat[]. */
enum {
    KW_I2C_FAIL_UNKNOWN,            /* no line has the sub-address */
    KW_I2C_FAIL_ACCESS,             /* write to a read-only line, or the other way round */
    KW_I2C_FAIL_LENGTH,             /* too many bytes, or too few */
    KW_I2C_FAIL_REFUSED,            /* the action said no */
    KW_I2C_FAIL_CHECK,              /* wrong check bytes */
    KW_I2C_FAIL_ABORT,              /* the exchange ended with an error */
    KW_I2C_FAIL_N
};

/* The variable part of a map: 20 bytes, all zero at first. Map only. */
struct kw_i2c_map_data {
    kw_spinlock_t lock;
    struct kw_i2c_dline *dyn;
    struct kw_i2c_port *ports;
    struct kw_i2c_map_data *next;
    const struct kw_i2c_map *map;   /* NULL: not in the list of maps */
};
/* A map: 28 bytes, constant. Made with KW_I2C_MAP_DEFINE(). */
struct kw_i2c_map {
    const struct kw_i2c_line *lines;    /* sorted by sub, without overlap */
    uint16_t n;
    uint8_t  sub_len;               /* bytes of a sub-address: 0 to KW_CFG_I2C_MAP_SUB_MAX. Above 4 it needs find. 0: every
                                     * exchange begins at sub-address 0 */
    uint8_t  flags;                 /* KW_I2C_MAP_* */
    uint8_t  chk_len;               /* check bytes behind the data of every line without KW_I2C_L_NOCHK */
    uint8_t  reserved[3];
    /* The hooks run in the interrupt handler, as actions do. Each may be NULL.
     * find: replaces decoding and lookup: key: the sub_len bytes of the sub-address. Sets p->sub and returns the line l that
     * has it (l->sub to l->sub + l->span), of the table or another one, or NULL. An added line for p->sub wins, too. There is
     * no auto-increment from one line to the next then. */
    const struct kw_i2c_line *(*find)(struct kw_i2c_port *p, const uint8_t *key);
    /* check: a->data: count byte and data, a->len bytes. KW_I2C_OP_WRITE: KW_OK if the check bytes behind them are right.
     * KW_I2C_OP_READ: writes them there. Ready-made: kw_i2c_check_sum8(), kw_i2c_check_pec(). */
    int  (*check)(const struct kw_i2c_acc *a);
    /* fail: called after every count in p->stat[why]. */
    void (*fail)(struct kw_i2c_port *p, uint32_t why);
    struct kw_i2c_map_data *d;
};
/* Defines the constant map `name` and its variable part. table: array of lines; sublen, mflags: sub_len and flags; behind them
 * hooks: KW_I2C_MAP_DEFINE(m, lines, 1, 0, .check = kw_i2c_check_sum8, .chk_len = 1); */
#define KW_I2C_MAP_DEFINE(name, table, sublen, mflags, ...)                                         \
    static struct kw_i2c_map_data name##_data;                                                       \
    const struct kw_i2c_map name = { .lines = (table), .n = sizeof(table) / sizeof((table)[0]),     \
        .sub_len = (sublen), .flags = (mflags), .d = &name##_data, __VA_ARGS__ }

/* ---- ports --------------------------------------------------------------------------------------------------- */
/* One own address with a map: 68 bytes with KW_CFG_I2C_MAP_SUB_MAX 4. It has to live from bind to unbind. */
struct kw_i2c_port {
    const struct kw_i2c_map *map;   /* first: a new bind clears what is behind it */
    const struct kw_device *bus;
    const struct kw_i2c_line *cur;  /* the line of sub, or NULL */
    uint8_t *stage;
    uint32_t sub;                   /* the sub-address: where the next value goes to or comes from */
    uint32_t tok;                   /* token of a hold that begins now, or has begun; 0 when an exchange ends */
    uint16_t stage_len;
    uint16_t n;                     /* bytes of the value in the stage */
    uint8_t  ph;                    /* PH_* in i2c_map.c */
    uint8_t  held;                  /* an action has answered KW_I2C_T_HOLD */
    uint8_t  addr;                  /* the address byte of the exchange: address << 1 | read */
    uint8_t  stale;                 /* a line was added: cur has to be looked up again */
    uint8_t  key[KW_CFG_I2C_MAP_SUB_MAX];           /* the sub-address as it came */
    uint16_t stat[KW_I2C_FAIL_N];   /* counters; they stop at 65535. Any context may read them, and set them to 0 */
    struct kw_i2c_port *next;
    struct kw_i2c_target tgt;
};

/* Serves own address addr (7 bits) of `bus` with m. stage: room for the longest value that is no plain byte range, with count
 * and check bytes (stage_len bytes, at most 65535); NULL and 0 if there is none. The port must not be bound. KW_OK;
 *   KW_EINVAL    the table is not sorted, or lines overlap; sub_len does not fit; a line needs a larger stage; a line with a
 *                count byte is longer than 255
 *   else         as kw_i2c_target_register()
 * Thread. */
int kw_i2c_map_bind(struct kw_i2c_port *p, const struct kw_i2c_map *m, const struct kw_device *bus, uint32_t addr,
                    void *stage, uint32_t stage_len);
/* The same with everything that a target can be told: as->addr, mask, hold_ms and flags are taken over; as->fn: NULL, or a
 * handler of your own, called with as->arg, which looks at each event and passes on what it does not deal with itself:
 * return kw_i2c_map_event(port, event, x). *as is copied. Results and context of kw_i2c_map_bind(). */
int kw_i2c_map_bind_target(struct kw_i2c_port *p, const struct kw_i2c_map *m, const struct kw_device *bus,
                           const struct kw_i2c_target *as, void *stage, uint32_t stage_len);
/* Ends either, with all that kw_i2c_target_unregister() promises: on return the port, its stage and its map are not used any
 * more. Results of that function. Thread. */
int kw_i2c_map_unbind(struct kw_i2c_port *p);
/* The handler of a port, for an event of an exchange that the port has seen from its START on. Contexts and results:
 * kw_i2c_target_fn. */
int kw_i2c_map_event(void *port, uint32_t event, struct kw_i2c_txn *x);

/* ---- lines that come and go ---------------------------------------------------------------------------------- */
/* Adds a line: it wins over the table, and over lines added before, for its sub-addresses, in an exchange that is in progress
 * from the next value or sub-address on. dl has to live until it is removed. A value that is too long for the stage of a port
 * is refused there. KW_OK; KW_EINVAL: a count byte cannot say len; KW_EBUSY: dl is in this map already. Any context but an
 * action. */
int kw_i2c_map_add(const struct kw_i2c_map *m, struct kw_i2c_dline *dl);
/* Removes it. On return neither the line nor what it refers to is used any more, and its function does not run; an exchange
 * that was on it is refused to its end. (A write that the action holds is complete: its hold goes on until it is answered or
 * its time is up.) KW_OK; KW_ENOENT. Thread. */
int kw_i2c_map_remove(const struct kw_i2c_map *m, struct kw_i2c_dline *dl);

/* ---- for threads --------------------------------------------------------------------------------------------- */
/* Answers the hold `token` (kw_i2c_rec.token, or port->tok inside the action). A read: data, len: the value, copied; at most
 * the len of the line, at least 1 unless the line has a count byte. A write: they are ignored. verdict: KW_OK, or negative: the
 * byte is refused, a read gives 0xFF. KW_OK; KW_ENOENT: that hold is over (time, bus error, unbind, line removed) and nothing
 * has changed. Any context but the handler. */
int kw_i2c_map_reply(struct kw_i2c_port *p, uint32_t token, int verdict, const void *data, uint32_t len);
/* The token of the hold that waits now, or 0: for a thread that was woken without a message. Any context but the handler. */
uint32_t kw_i2c_map_held(struct kw_i2c_port *p);
/* Copy len bytes of values in the memory of a line in one piece, against the handler on any core: out of it, into it. Short
 * copies: interrupts are masked. Any context but an action of the map. */
void kw_i2c_map_get(const struct kw_i2c_map *m, void *dst, const void *mem, uint32_t len);
static inline void kw_i2c_map_set(const struct kw_i2c_map *m, void *mem, const void *src, uint32_t len)
{
    kw_i2c_map_get(m, mem, src, len);           /* the lock is what matters, not the direction */
}

/* ---- ready-made actions and checks --------------------------------------------------------------------------- */
/* Their context is that of every action. An image holds those that its tables name. They act on WRITE and CMD, and on READ only
 * with KW_I2C_L_HOLD, where they ask a thread for the value. */
/* Gives semaphore l->obj; at its maximum the thread has been told already. */
int kw_i2c_act_sem(const struct kw_i2c_line *l, struct kw_i2c_acc *a);
/* Sets the bits l->aux in the notification bits of thread l->obj. */
int kw_i2c_act_notify(const struct kw_i2c_line *l, struct kw_i2c_acc *a);
/* Sets the bits l->aux in event object l->obj. */
int kw_i2c_act_evt(const struct kw_i2c_line *l, struct kw_i2c_acc *a);
#if KW_CFG_WORKQ
/* Submits work item l->obj to kw_sys_workq. One that waits already will see the new value. */
int kw_i2c_act_work(const struct kw_i2c_line *l, struct kw_i2c_acc *a);
#endif
/* Sends a struct kw_i2c_rec with the data to queue l->obj. The items of the queue have offsetof(struct kw_i2c_rec, data) bytes
 * and the data, at most KW_CFG_I2C_REC_MAX. A full queue refuses the value. */
int kw_i2c_act_msgq(const struct kw_i2c_line *l, struct kw_i2c_acc *a);
struct kw_i2c_rec {
    struct kw_i2c_port *port;
    uint32_t token;                 /* for kw_i2c_map_reply(), on a line with KW_I2C_L_HOLD; 0: nobody waits for an answer (the
                                     * exchange was over when the value was complete) */
    uint32_t sub;
    uint16_t len;                   /* bytes in data; KW_I2C_OP_READ: the longest value, and data is empty */
    uint8_t  op;                    /* KW_I2C_OP_* */
    uint8_t  reserved;
    uint8_t  data[];
};
/* One check byte: the sum of the sub-address, of everything behind it and of the check byte is 0 modulo 256. */
int kw_i2c_check_sum8(const struct kw_i2c_acc *a);
/* One check byte: the packet error code of SMBus, CRC-8 with polynomial 0x07 over the exchange from the address byte on. A read
 * counts address byte (write), sub-address, address byte (read), data; without a sub-address the last two. */
int kw_i2c_check_pec(const struct kw_i2c_acc *a);

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/* For the unload of a module, called by kw_dev_cb_purge(): unbinds the ports and removes the lines that lie in [lo, hi) or
 * refer to it, as kw_i2c_map_unbind() and kw_i2c_map_remove() do. Returns their number. Thread. */
uint32_t kw_i2c_map_purge(uintptr_t lo, uintptr_t hi);
#endif
#endif /* KW_CFG_I2C_MAP */

#endif /* KW_DRIVERS_I2C_MAP_H */
