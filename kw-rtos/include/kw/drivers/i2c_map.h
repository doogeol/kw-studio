/* Frames for the target role of class i2c (KW_CFG_I2C_MAP): what another controller writes to and reads from one of our
 * addresses, command by command, with the code of the application in control.
 *
 * On the bus a frame looks like this; every count begins at 0, and only the application knows them:
 *
 *     write   DEV+W | SUB[s] | LEN[l] | PARA[p] | DATA[d] | STOP
 *     read    DEV+W | SUB[s] | LEN[l] | PARA[p] | repeated START, DEV+R | DATA[d] | STOP
 *             DEV+R | DATA[d] | STOP                                  a read alone: s = l = p = 0
 *
 * A COMMAND is what one SUB means. Its function sees the whole frame, address bytes included, at the points that the
 * command names (`at`): at the SUB, at every byte, when a part is complete, at the read, at STOP, at an error. There it
 * says how long the next parts are, acknowledges, refuses or holds the clock, and gives the answer. Between two points
 * the class core collects the bytes without a call. A command without a function follows its fixed rules: a register is
 * a constant. A UNIT is one function of a device: a table of commands, or one command for every SUB. A PORT is one own
 * address of a controller. Several units can share a port, and one unit can serve several ports; the USE that links the
 * two carries the argument of the unit there: the state that outlives a frame.
 *
 *     static const struct kw_i2c_cmd cmds[] = {
 *         { .sub = 0x00, .flags = KW_I2C_C_R,  .data = 1, .mem = (void *)&id },
 *         { .sub = 0x02, .flags = KW_I2C_C_RW, .data = 2, .mem = &limit,
 *           .at = KW_I2C_AT_DATA, .fn = kw_i2c_do_sem, .obj = &limit_changed },
 *         { .sub = 0x40, .flags = KW_I2C_C_W, .para = 1, .at = KW_I2C_AT_PARA | KW_I2C_AT_DATA, .fn = my_command },
 *     };
 *     static const struct kw_i2c_unit unit = { .cmds = cmds, .n = 3, .sub_len = 1 };
 *     static struct kw_i2c_port port;
 *     static struct kw_i2c_use use;
 *     static uint8_t room[40];
 *     r = kw_i2c_port_bind(&port, bus, &(struct kw_i2c_target){ .addr = 0x48 }, room, sizeof room);
 *     r = kw_i2c_port_attach(&port, &use, &unit, &my_state, 0);
 *
 * Who gets a frame. The units of the port are asked in the order in which they were attached, those with the shorter SUB
 * first. A unit claims a SUB with its table, else with `any`; the first claim wins, and its function may pass the frame
 * on at KW_I2C_AT_SUB. Nobody: NACK. A SUB of more than 4 bytes, or one whose length its own bytes tell, belongs to a
 * unit with sub_len 0, whose function takes it as PARA. A read alone goes to the units with sub_len 0 first, else to the
 * command of the last write frame of the port, unless that one was refused, or broke
 * off, right behind its SUB.
 *
 * A write part that a repeated START ends stays open if no DATA came and the command may be read: the read that follows
 * goes on with it. The class does not see a repeated START for another device: then KW_I2C_AT_STOP comes late, at the
 * next START for this port. How many bytes PARA has may be known to nobody before its end: KW_I2C_C_PVAR.
 *
 * Nothing is dropped in silence. A byte behind the last one that is expected, DATA that may not be written and a byte
 * that does not fit into the room of the port are answered with NACK, as far as the controller can; a frame that ends
 * inside SUB, LEN, PARA or DATA (without KW_I2C_C_VAR) is dropped. Each is counted in kw_i2c_port.stat[], and the
 * command gets KW_I2C_AT_ERR.
 *
 * All of it stands on kw_i2c_target_register(); a protocol that is no sequence of frames is a handler of its own there. */
#ifndef KW_DRIVERS_I2C_MAP_H
#define KW_DRIVERS_I2C_MAP_H

#include <kw/drivers/i2c.h>

#if KW_CFG_I2C_MAP
struct kw_i2c_cmd;
struct kw_i2c_port;

/* ---- the frame ------------------------------------------------------------------------------------------------------- */
/* Where the function of a command runs: bits of kw_i2c_cmd.at, and `ev` of the call. The point of a part that is empty
 * comes together with the point before it, in this order. A received byte is answered by the last call that it causes. */
#define KW_I2C_AT_SUB  0x0001u      /* SUB is complete (sub_len 0: the address byte) and this command has claimed it */
#define KW_I2C_AT_BYTE 0x0002u      /* every byte behind SUB: f->byte; f->n and f->got count it already. It comes before the
                                     * point that the byte completes */
#define KW_I2C_AT_LEN  0x0004u      /* LEN is in: f->len. The function says what it counts: kw_i2c_frame_set() */
#define KW_I2C_AT_PARA 0x0008u      /* f->p bytes of PARA are in. The function may ask for more, then the point comes again */
#define KW_I2C_AT_DATA 0x0010u      /* write: f->d bytes of DATA are in (it may ask for more, too), or the room of
                                     * kw_i2c_frame_recv() is full. Not when STOP comes earlier */
#define KW_I2C_AT_READ 0x0020u      /* DEV+R, behind a repeated START or alone, before its ACK: give the answer. Without one the
                                     * rule answers from `mem` */
#define KW_I2C_AT_TX   0x0040u      /* everything given went out and more is wanted: give 1 byte or many. None, or a negative
                                     * result: 0xFF is sent to the end. f->got: bytes sent so far */
#define KW_I2C_AT_STOP 0x0080u      /* the frame has ended without an error. f->got: bytes of DATA received, or sent. A
                                     * negative result is only counted (KW_I2C_FAIL_REFUSED): there is no byte to refuse */
#define KW_I2C_AT_ERR  0x0100u      /* the frame was refused, by the function itself too, cut short or broken: f->why. The
                                     * result is ignored. A frame that this command has claimed ends with exactly one of
                                     * KW_I2C_AT_STOP and KW_I2C_AT_ERR, unless its unit or port goes */
/* A result of KW_I2C_AT_SUB, besides KW_I2C_T_*: the frame is not ours, the next unit that claims this SUB gets it. */
#define KW_I2C_F_PASS  2

/* Why a frame has failed: f->why, index of kw_i2c_port.stat[]. */
enum {
    KW_I2C_FAIL_UNKNOWN,            /* nobody claims the SUB */
    KW_I2C_FAIL_ACCESS,             /* a write to what may only be read, or the other way round */
    KW_I2C_FAIL_LENGTH,             /* too many bytes, too few, or no room for them */
    KW_I2C_FAIL_REFUSED,            /* the function said no, or could not hold */
    KW_I2C_FAIL_CHECK,              /* wrong PEC (KW_I2C_C_PEC) */
    KW_I2C_FAIL_ABORT,              /* bus error, or a hold took too long */
    KW_I2C_FAIL_N
};

/* A frame from START to STOP. The function may read everything and changes it only with the calls below. */
struct kw_i2c_frame {
    uint8_t *b;                     /* every byte as it stood on the bus: b[0] DEV+W (or DEV+R), SUB, LEN, PARA, DATA; b[rd]
                                     * DEV+R. Without the DATA that went to the room of kw_i2c_frame_recv() */
    uint32_t d;                     /* bytes of DATA: expected, or the answer of the rule */
    uint32_t got;                   /* bytes of DATA received, or sent */
    uint16_t n, cap;                /* bytes in b, and its size: an answer may be built behind them (kw_i2c_frame_room()) */
    uint16_t p;                     /* bytes of PARA */
    uint16_t rd;                    /* index of DEV+R in b; 0: none, or the read came alone */
    uint8_t  s, l;                  /* bytes of SUB and of LEN */
    uint8_t  byte;                  /* the byte that has just come */
    uint8_t  why;                   /* KW_I2C_AT_ERR: KW_I2C_FAIL_* */
    uint8_t  ph, fl;                /* class */
    uint16_t idx;                   /* sub - cmd->sub: which one of a run */
    uint32_t sub, len;              /* SUB and LEN as numbers; len 0 before it is in, and without LEN */
    const struct kw_i2c_cmd *cmd;   /* the command: cmd->obj and cmd->aux are the function's own */
    void    *arg;                   /* that of kw_i2c_port_attach(): the state that outlives the frame */
    struct kw_i2c_port *port;
    uint32_t token;                 /* names a hold that begins with this call; never 0 */
    uint8_t *io;                    /* class: the room or the answer, and its bytes */
    uint16_t ion;
    uint8_t  sr;                    /* 1: the exchange began with a repeated START; at KW_I2C_AT_STOP: it ended with one. It
                                     * tells a read right behind a write with DATA from a read alone, after a STOP */
};
/* Function of a command; ev: one KW_I2C_AT_* that the command asked for. Returns
 *   KW_I2C_T_ACK    go on: the byte is acknowledged
 *   negative        NACK: the rest of the frame is refused and KW_I2C_AT_ERR follows
 *   KW_I2C_T_HOLD   the clock is held until a thread calls kw_i2c_frame_reply(f->port, f->token, ...), at most hold_ms of the
 *                   port. The points that are still due at this byte run inside that call; one of them that holds again is a
 *                   refusal. A refusal, too, on a controller without KW_I2C_TCAP_HOLD
 *   KW_I2C_F_PASS   at KW_I2C_AT_SUB only
 * Context as kw_i2c_target_fn: the interrupt handler, or kw_i2c_frame_reply() with interrupts masked. One function runs
 * at a time, whatever the controller, so units that share memory need no lock among themselves. */
typedef int (*kw_i2c_cmd_fn)(struct kw_i2c_frame *f, uint32_t ev);

/* ---- commands and units ---------------------------------------------------------------------------------------------- */
#define KW_I2C_C_R       0x0001u    /* may be read, behind a repeated START or alone later */
#define KW_I2C_C_W       0x0002u    /* DATA may be written */
#define KW_I2C_C_RW      0x0003u
#define KW_I2C_C_VAR     0x0004u    /* write: 0 to d bytes of DATA, STOP ends them. Without it fewer are an error; none at all are
                                     * the write part of a read if the command has KW_I2C_C_R */
#define KW_I2C_C_LEN_ALL 0x0008u    /* LEN counts PARA and DATA; else DATA alone. Not with KW_I2C_AT_LEN */
#define KW_I2C_C_AT_STOP 0x0010u    /* `mem` is written at a STOP without error; else with the last byte of DATA */
#define KW_I2C_C_RUN     0x0020u    /* `mem` is one run of span + 1 bytes: DATA goes on through it from SUB to its end, and may stop
                                     * before. `data` is not used */
#define KW_I2C_C_RCOUNT  0x0040u    /* the answer of the rule begins with a count byte */
#define KW_I2C_C_PEC     0x0080u    /* one more byte follows DATA, the SMBus PEC over the whole frame: the rule checks it before
                                     * anything is stored, and makes it behind its own answer. f->d and f->got count it, LEN,
                                     * `data` and the count byte do not. Not with kw_i2c_frame_recv(): KW_I2C_FAIL_CHECK */
#define KW_I2C_C_HOLD    0x0100u    /* the ready-made functions hold the clock: a thread calls kw_i2c_frame_reply() */
#define KW_I2C_C_PVAR    0x0200u    /* PARA has 0 to f->p bytes: a repeated START or STOP inside it is no error. f->p is then the
                                     * number that came, there is no DATA and no KW_I2C_AT_PARA, and the frame goes on with
                                     * the read or with KW_I2C_AT_STOP */

/* A command: 28 bytes, constant. Without fn it is the fixed rules alone. */
struct kw_i2c_cmd {
    uint32_t sub;                   /* the first SUB */
    uint16_t span;                  /* so many more follow it, of the same kind: f->idx */
    uint16_t flags;                 /* KW_I2C_C_* */
    uint8_t  len;                   /* bytes of LEN: 0, 1 or 2 (high byte first) */
    uint8_t  para;                  /* bytes of PARA, until the function says otherwise */
    uint16_t data;                  /* bytes of DATA; with LEN or KW_I2C_C_VAR the most */
    uint16_t at;                    /* KW_I2C_AT_*: where fn runs */
    uint16_t aux;                   /* for fn; the ready-made ones: bits */
    void    *mem;                   /* rule: span + 1 items of `data` bytes. DATA is copied there in one piece and the answer
                                     * comes from there. NULL: the function does it */
    kw_i2c_cmd_fn fn;
    void    *obj;                   /* for fn; the ready-made ones: semaphore, thread, event object, work item, queue */
};

#define KW_I2C_U_SUB_LE 0x01u       /* SUB comes with its low byte first; else the high one */
/* A unit, one function of a device: 12 bytes, constant. */
struct kw_i2c_unit {
    const struct kw_i2c_cmd *cmds;  /* sorted by sub, without overlap; or NULL */
    const struct kw_i2c_cmd *any;   /* every other SUB of this length: f->sub, f->idx (its low half); or NULL */
    uint16_t n;                     /* commands in cmds */
    uint8_t  sub_len;               /* s: 0 to 4. 0: the unit has the frame from the address byte on, and SUB is 0 */
    uint8_t  flags;                 /* KW_I2C_U_* */
};
/* A unit on a port: 12 bytes, filled by kw_i2c_port_attach(). It has to live until it is detached. */
struct kw_i2c_use {
    struct kw_i2c_use *next;
    const struct kw_i2c_unit *unit;
    void *arg;
};

/* ---- ports ----------------------------------------------------------------------------------------------------------- */
/* One own address of a controller, or a group with a mask. Filled by kw_i2c_port_bind(). */
struct kw_i2c_port {
    struct kw_i2c_frame f;
    const struct kw_device *bus;
    uint16_t stat[KW_I2C_FAIL_N];   /* counters; they stop at 65535. Any context may read them, and set them to 0 */
    /* The rest belongs to the class. */
    uint8_t  smin;                  /* the shortest SUB of its units */
    uint8_t  pend;                  /* the frame waits for its repeated START */
    uint8_t  held;                  /* the clock is held */
    uint8_t  in;                    /* core that runs a function, + 1 */
    uint8_t  late;                  /* what a thread has asked for while the clock is held: */
    uint16_t late_p, late_n;
    uint32_t late_d;
    uint8_t *late_io;
    struct kw_i2c_use *uses, *use;  /* all; that of the frame */
    struct kw_i2c_use *last;        /* that of the last write frame, its command and SUB: for a read alone */
    const struct kw_i2c_cmd *last_cmd;
    uint32_t last_sub;
    struct kw_i2c_target tgt;
#if KW_CFG_MODULES
    struct kw_i2c_port *next;
#endif
};

/* Begins to answer to as->addr of bus, with mask, hold_ms and flags of `as`, whose fn and arg are not used; `as` is
 * copied. buf: cap bytes (2 to 65535) for the bytes that are kept: 1 + s + l + p + d of the longest frame, and for a
 * read that follows them 1 for DEV+R and the answer if it is built there, as the rule does. The port has no unit yet and
 * refuses every frame: kw_i2c_port_attach(). KW_OK; KW_EINVAL; else the error of kw_i2c_target_register(). Thread. */
int kw_i2c_port_bind(struct kw_i2c_port *p, const struct kw_device *bus, const struct kw_i2c_target *as, void *buf, uint32_t cap);
/* The end of it, as kw_i2c_target_unregister(): on return no function of the port runs or is called again, its units are
 * detached and all its memory is free. Results and context as there. */
int kw_i2c_port_unbind(struct kw_i2c_port *p);
/* Adds `unit` behind those that are there, or with first != 0 in front of them: there it is asked before the others and
 * may take a SUB away from them. arg: f->arg of its frames. From the next frame on. KW_OK;
 *   KW_EEXIST    first is 0, and a command of the table shares a SUB with one of another unit of the same sub_len
 *   KW_EBUSY     u is attached to this port already
 *   KW_EINVAL    the port is not bound, sub_len above 4, table not sorted, LEN of more than 2 bytes, points without a
 *                function, a rule that needs more room than the port has, a count byte for more than 255 bytes, a rule with
 *                memory for a command that has every SUB of its length
 * Any context but a function. */
int kw_i2c_port_attach(struct kw_i2c_port *p, struct kw_i2c_use *u, const struct kw_i2c_unit *unit, void *arg, int first);
/* Takes the unit away. On return u, the unit, arg and every buffer that its function gave are not used any more; a frame
 * on it is refused to its end without another call, and a clock that was held for it is free. KW_OK; KW_ENOENT: it is
 * not on this port. Thread. */
int kw_i2c_port_detach(struct kw_i2c_port *p, struct kw_i2c_use *u);

/* ---- parts: for the function, and for the thread that holds the frame ------------------------------------------------ */
/* A thread uses them between a hold and its kw_i2c_frame_reply(); they take effect with that reply, and not at all if it
 * is too late. One thread at a time answers for a port. It may read &port->f meanwhile; if it takes longer than the hold
 * may last, the frame there can already be the next one, and only the result of the reply tells. */

/* PARA has p bytes in all (at most 65535), and DATA d (with KW_I2C_C_PEC: the PEC included); d UINT32_MAX and
 * KW_I2C_C_VAR: DATA without a limit. At any point before STOP. Not fewer than have come: such a number counts as those
 * that have; PARA is fixed once DATA has come, and in a read. A part that grows gets its point again when it is
 * complete. */
void kw_i2c_frame_set(struct kw_i2c_frame *f, uint32_t p, uint32_t d);
/* The next bytes of DATA go straight to buf, up to len (at most 65535) of them, and not into f->b. Up to KW_I2C_AT_PARA,
 * or at KW_I2C_AT_DATA, which comes also when buf is full: give the next room there, else the frame is refused. buf is
 * in use until then, or until the frame ends. */
void kw_i2c_frame_recv(struct kw_i2c_frame *f, void *buf, uint32_t len);
/* The answer or its next piece, at KW_I2C_AT_READ and KW_I2C_AT_TX: len bytes (at most 65535) of buf, which stay
 * unchanged until the next point. */
void kw_i2c_frame_send(struct kw_i2c_frame *f, const void *buf, uint32_t len);
/* Place in the room of the port where an answer may be built: f->cap - f->n bytes. Contexts of all three: function, or
 * the thread that holds. */
static inline uint8_t *kw_i2c_frame_room(const struct kw_i2c_frame *f) { return f->b + f->n; }
/* The first byte of PARA. */
static inline uint8_t *kw_i2c_frame_para(const struct kw_i2c_frame *f) { return f->b + 1u + f->s + f->l; }
/* The first byte of DATA that was received into f->b. */
static inline uint8_t *kw_i2c_frame_data(const struct kw_i2c_frame *f) { return f->b + 1u + f->s + f->l + f->p; }
/* CRC-8 with polynomial 0x07, the PEC of SMBus, over len bytes of buf, carried on from crc (at the beginning 0). Over a
 * whole frame with its right PEC it is 0: kw_i2c_pec(0, f->b, f->n). Any context. */
uint8_t kw_i2c_pec(uint8_t crc, const void *buf, uint32_t len);

/* Ends the hold `token` (f->token of the call that held): verdict KW_I2C_T_ACK, and the frame goes on, or negative:
 * refused. What the thread has asked for with the calls above takes effect, and the points still due at that byte run in
 * here. KW_OK; KW_ENOENT: that hold is over (answered, timed out, bus error, detached, unbound); KW_EINVAL: verdict
 * above 0. Any context but a function. */
int kw_i2c_frame_reply(struct kw_i2c_port *p, uint32_t token, int verdict);
/* The token of the hold that waits on p now, for a thread that was woken without a message; 0: none. Any context but a
 * function. */
uint32_t kw_i2c_port_held(struct kw_i2c_port *p);

/* ---- values that the rules serve ------------------------------------------------------------------------------------- */
/* Copies len bytes of a value out of `mem` of a command, or into it, in one piece: no frame and no function of any port
 * is in between. Any context but a function, which may read and write them as they are. */
void kw_i2c_val_get(void *dst, const void *mem, uint32_t len);
void kw_i2c_val_set(void *mem, const void *src, uint32_t len);

/* ---- ready-made functions -------------------------------------------------------------------------------------------- */
/* For kw_i2c_cmd.fn, at any point; one that no table names is not in the image. With KW_I2C_C_HOLD they answer
 * KW_I2C_T_HOLD, and the thread goes on with kw_i2c_frame_reply(); at KW_I2C_AT_STOP and KW_I2C_AT_ERR there is nothing
 * to hold. */

/* Gives the semaphore cmd->obj. */
int kw_i2c_do_sem(struct kw_i2c_frame *f, uint32_t ev);
/* Sets the notification bits cmd->aux of the thread cmd->obj. A thread that has ended: refused. */
int kw_i2c_do_notify(struct kw_i2c_frame *f, uint32_t ev);
/* Sets the bits cmd->aux of the event object cmd->obj. */
int kw_i2c_do_evt(struct kw_i2c_frame *f, uint32_t ev);
#if KW_CFG_WORKQ
/* Submits the work item cmd->obj to kw_sys_workq. One that waits already will see the new state. */
int kw_i2c_do_work(struct kw_i2c_frame *f, uint32_t ev);
#endif
/* Sends a struct kw_i2c_rec with the bytes of PARA and DATA that are in f->b to the queue cmd->obj. The items of the
 * queue have offsetof(struct kw_i2c_rec, data) bytes and room for the longest data, KW_CFG_I2C_REC_MAX together at most.
 * A full queue, or an item that is too small: refused. */
int kw_i2c_do_msgq(struct kw_i2c_frame *f, uint32_t ev);

/* The message of kw_i2c_do_msgq(). */
struct kw_i2c_rec {
    struct kw_i2c_port *port;
    uint32_t token;                 /* of the hold: for kw_i2c_frame_reply(). 0: nothing is held */
    uint32_t sub;
    uint16_t len;                   /* bytes of data */
    uint16_t ev;                    /* KW_I2C_AT_* */
    uint8_t  data[];                /* PARA, then DATA, a PEC included */
};

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/* For the unload of a module, called by kw_dev_cb_purge(): unbinds every port and detaches every unit that lies in [lo,
 * hi) or refers to it. Returns their number. Thread. */
uint32_t kw_i2c_map_purge(uintptr_t lo, uintptr_t hi);
#endif
#endif /* KW_CFG_I2C_MAP */

#endif /* KW_DRIVERS_I2C_MAP_H */
