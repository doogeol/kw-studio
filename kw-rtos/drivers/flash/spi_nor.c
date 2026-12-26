/* Driver spi_nor: SPI NOR flash chips with 3 address bytes, up to 16 MiB. What the makers do differently is data
 * (spi_nor_parts.c).
 *
 * Rules that the code below keeps:
 *   - The lock of the bus is held from the first command of a piece to the end of its wait: a write enable and its command, a
 *     change of a status register from the read to the read-back, the OTP mode of Macronix from entry to exit.
 *   - Except for the wait of an erase, which lasts long: the bus is free meanwhile for the other chip and the other devices,
 *     and is taken for one look at the status now and then. The chip is marked in the state byte (NOR_ST_ERASE). The mark has
 *     no owner: whoever finds the chip ready removes it, so a thread that is killed in the wait leaves nothing behind.
 *   - Between two pieces of a long program or erase the bus is free for others. Whatever was known before is asked again
 *     afterwards: state of the device, chip busy, protection.
 *   - A protected address is found out before anything is sent. Many chips ignore such a command without a sign.
 *   - Status registers have one writer, nor_sr_set(). Some of their bits can be set once in the life of the chip.
 *   - No mode is entered that outlives a command, except the OTP mode: whoever starts after a reset of the CPU finds a chip
 *     that understands the plain commands.
 *   - An address passes checks that share nothing (kw/guard.h): nor_ask() and its like look at what the caller said, against
 *     the plain size; nor_issue() looks at the command that leaves, against the sealed size and the rules of the command.
 *     Every command with an address goes through nor_addr_io() or nor_begin(), and they through nor_issue(). */
#include <string.h>
#include "flash/spi_nor.h"
#include "flash/spi_nor_parts.h"
#include <kw/drivers/flash.h>
#include <kw/dtcfg/spi_nor.h>
#include <kw/guard.h>
#include <kw/kw_atomic.h>
#include "spi/spi_owner.h"
#ifndef KW_MODULE_BUILD
#include "devicetree_generated.h"           /* KW_DT_SLOT<n>_*: where the boot slots are */
#endif

typedef const struct kw_device *nor_dev_t;

static struct spi_nor_data *nor_data(nor_dev_t dev) { return dev->data; }
static const struct spi_nor_cfg *nor_cfg(nor_dev_t dev) { return dev->cfg; }

/* ---- one command ---------------------------------------------------------------------------------- */
/* A command as one number: opcode, address bytes, dummy clocks, KW_SPI_MEM_*. */
#define NOR_CMD(op, addr_len, dummy, flags) \
    ((uint32_t)(op) | (uint32_t)(addr_len) << 8 | (uint32_t)(dummy) << 16 | (uint32_t)(flags) << 24)
#define NOR_OUT     ((uint32_t)KW_SPI_MEM_OUT << 24)
#define NOR_CHECK   ((uint32_t)KW_SPI_MEM_CHECK << 24)
/* Or-ed to it, for nor_issue() alone. 1 << lg bytes: with data the piece that the command must not leave, without data what
 * it changes as a whole. A command without this only touches the bytes of its data. */
#define NOR_UNIT(lg) ((uint32_t)(lg) << 11)
#define NOR_USER    31u                     /* as lg: a command of the user that may change something. It says itself how much */
#define NOR_IN_SEC  0x80000000u             /* its address is one of the security registers, not of the array */
#define NOR_ADDR(cmd) ((cmd) >> 8 & 7u)     /* its address bytes */

/* For nor_io(), nor_addr_io() and nor_begin() only. */
static int nor_raw(nor_dev_t dev, uint32_t cmd, uint32_t addr, void *data, uint32_t len)
{
    struct kw_spi_mem_op op;

    op.opcode = (uint8_t)cmd;
    op.addr_len = (uint8_t)NOR_ADDR(cmd);
    op.dummy = (uint8_t)(cmd >> 16);
    op.flags = (uint8_t)((cmd & ~NOR_IN_SEC) >> 24);
    op.addr = addr;
    op.data = data;
    op.len = len;
    return kw_spi_mem_owner(dev, &nor_data(dev)->spi, &op);     /* the bus API refuses the chip select of a flash */
}

/* A command without an address. */
static int nor_io(nor_dev_t dev, uint32_t cmd, void *data, uint32_t len) { return nor_raw(dev, cmd, 0u, data, len); }

static int nor_cmd(nor_dev_t dev, uint32_t op) { return nor_io(dev, op, NULL, 0u); }
static int nor_get(nor_dev_t dev, uint32_t op, uint8_t *v, uint32_t n) { return nor_io(dev, op, v, n); }

static uint32_t nor_pause(nor_dev_t dev, uint32_t us)
{
    (void)dev;
    kw_drv_sleep(us);
    return us;
}

static void nor_delay(nor_dev_t dev, uint32_t us) { (void)nor_pause(dev, us); }

static uint8_t *nor_state(nor_dev_t dev) { return &nor_data(dev)->state; }

#include "spi_nor_cmd.h"

#define NOR_OP_RDSR2    0x35u               /* status register 2; NOT on Macronix, where it switches the chip to four lines */
#define NOR_OP_RDSR3    0x15u               /* status register 3; Macronix: the configuration register */
#define NOR_OP_WRSR     0x01u               /* write status register 1, and more with more bytes */
#define NOR_OP_WRSR2    0x31u               /* P25Q16H: the third register */
#define NOR_OP_WRSR3    0x11u
#define NOR_OP_WREN_VOL 0x50u               /* write enable for a volatile status write */
#define NOR_OP_RDSCUR   0x2Bu               /* Macronix: security register */
#define NOR_SCUR_FACT   0x01u                   /* OTP area locked by the factory */
#define NOR_SCUR_CUST   0x02u                   /* OTP area locked by 2Fh */
#define NOR_SCUR_FAIL   0x60u                   /* the last program or erase failed */
#define NOR_SCUR_UNITS  0x80u                   /* individual locks, for ever */
#define NOR_OP_ENSO     0xB1u               /* Macronix: enter the OTP mode, where the array is out of reach */
#define NOR_OP_EXSO     0xC1u               /* leave it */
#define NOR_OP_LOCK_ALL   0x7Eu             /* all individual locks */
#define NOR_OP_UNLOCK_ALL 0x98u

#define NOR_SR1_LOCK    0x80u               /* SRP0, SRWD */
#define NOR_SR1_QE_MX   0x40u               /* Macronix */
#define NOR_SR2_LOCK    0x01u               /* SRP1, SRL */
#define NOR_SR2_QE      0x02u
#define NOR_SR2_FAIL    0x04u
#define NOR_SR3_WPS     0x04u               /* individual locks */
#define NOR_CR_BOTTOM   0x08u               /* Macronix: ranges count from address 0; can be set once */

static uint32_t nor_is_mx(const struct spi_nor_family *f) { return (f->sr & NOR_QE_MASK) == NOR_QE_S1B6; }
static uint32_t nor_rule_b(const struct spi_nor_family *f) { return (f->prot & NOR_P_B) != 0u; }

enum { RD_PLAIN, RD_FAST, RD_DUAL, RD_QUAD, RD_QUAD_ADDR };         /* spi_nor_data.rd */

/* Longest times in milliseconds: of the data sheet, or of the node for a chip without an entry. */
#define NOR_MS_CHIP     1000u               /* C7h, where it is used: NOR_M_FASTCE */

static uint32_t nor_ms_4k(nor_dev_t dev)
{
    uint32_t t = nor_data(dev)->fam->t_4k;

    return t != 0u ? t * 10u : nor_cfg(dev)->erase_ms;
}

/* ---- the last check of an address ------------------------------------------------------------------ */
#define NOR_LINES   (KW_SPI_MEM_ADDR_2 | KW_SPI_MEM_ADDR_4)
#define NOR_LOCK    11u                     /* for a lock: the size of no erase, so that none is taken for one */
/* Commands that change the array or its individual locks, whoever sends them: the address bytes that the chip takes behind the opcode,
 * their lines, log2 of what the command changes. In another form the chip would take a part of the address for data, or data
 * for a part of the address, and work at a place that nobody has judged. */
static const uint8_t nor_change[][4] = {
    { 0x02, 3, 0, 8 }, { 0x32, 3, 0, 8 }, { 0xA2, 3, 0, 8 }, { 0x38, 3, KW_SPI_MEM_ADDR_4, 8 },
    { 0x81, 3, 0, 8 }, { 0x20, 3, 0, 12 }, { 0xD7, 3, 0, 12 }, { 0x52, 3, 0, 15 }, { 0xD8, 3, 0, 16 },
    { 0x36, 3, 0, NOR_LOCK }, { 0x39, 3, 0, NOR_LOCK }, { 0xE1, 4, 0, NOR_LOCK },
    { 0x12, 4, 0, 8 }, { 0x34, 4, 0, 8 }, { 0x3E, 4, KW_SPI_MEM_ADDR_4, 8 }, { 0x21, 4, 0, 12 }, { 0x5C, 4, 0, 15 }, { 0xDC, 4, 0, 16 },
};

/* The row of an opcode; NULL: it is not known to change anything. */
static __attribute__((noinline)) const uint8_t *nor_changes(uint32_t op)
{
    uint32_t i;

    for (i = 0u; i < sizeof nor_change / sizeof nor_change[0]; i++)
        if (nor_change[i][0] == (uint8_t)op)
            return nor_change[i];
    return NULL;
}

/* 1: this is the form in which the chip takes the opcode, and `kind`, what the sender believes that it changes (log2), is what it
 * does change. An opcode that is not in the table comes from the user only, with its address on one line. */
static __attribute__((noinline)) int nor_form(uint32_t cmd, uint32_t kind)
{
    const uint8_t *row = nor_changes(cmd);
    uint32_t lines = cmd >> 24 & NOR_LINES;

    return row != NULL ? row[1] == NOR_ADDR(cmd) && row[2] == lines && (kind == NOR_USER || row[3] == kind) :
                         kind == NOR_USER && lines == 0u;
}

/* KW_OK if ok, and if the sealed size is what the start of the chip has stored. Else KW_EGUARD, and the trip is recorded. */
static __attribute__((noinline)) int nor_judge(nor_dev_t dev, int ok, uint32_t start, uint32_t count)
{
    uint32_t site = KW_GUARD_SITE_SEAL;

    if (KW_GUARD_CHECK(SEAL, kw_seal_ok(&nor_data(dev)->top))) {
        if (KW_GUARD_CHECK(NOR_L4, ok))
            return KW_OK;
        site = KW_GUARD_SITE_NOR;
    }
    return kw_guard_trip(site, start, count);
}

/* Issue check of a command with an address: what it touches is on the chip, or in one security register, and has the form that
 * the command wants. The chip drops the address bits that it does not need: behind its end lies its start. */
static __attribute__((noinline)) int nor_issue(nor_dev_t dev, uint32_t cmd, uint32_t addr, uint32_t len)
{
    const struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t kind = cmd >> 11 & 31u, unit = kind != NOR_USER ? 1u << kind : 1u;
    uint32_t otp = (f->sec & NOR_SEC_OTP) != 0u, sec = (cmd & NOR_IN_SEC) != 0u;
    uint32_t touched = len, in = addr, end = d->top.v < SPI_NOR_MAX_SIZE ? d->top.v : SPI_NOR_MAX_SIZE, lg, reg;
    int ok = kind == 0u || sec != 0u || nor_form(cmd, kind);

    if (NOR_ADDR(cmd) == 0u && ok)
        return KW_OK;
    if (unit != 1u) {
        ok &= len != 0u ? len <= unit - (addr & (unit - 1u)) : (addr & (unit - 1u)) == 0u;
        if (len == 0u)
            touched = unit;
    } else if (len == 0u) {
        touched = 1u;                                   /* a command of the user: it has an address, whatever it does there */
    }
    if (sec != 0u) {
        lg = otp != 0u ? f->sec >> 4 : 12u;
        reg = (addr >> lg) - (f->sec2 & 15u);
        ok &= reg < ((f->sec >> 2) & 3u) && (unit == 1u || reg + 1u == d->sec_now);     /* changed is only the open one */
        in = addr & ((1u << lg) - 1u);
        end = 1u << (f->sec >> 4);
    }
    /* In the OTP mode the commands of the array change the OTP area, for ever. */
    ok &= ((d->state & NOR_ST_OTP) != 0u) == (sec & otp);
    return nor_judge(dev, ok && kw_span_ok(in, touched, end), addr, touched);
}

static int nor_addr_io(nor_dev_t dev, uint32_t cmd, uint32_t addr, void *data, uint32_t len)
{
    int r = nor_issue(dev, cmd, addr, len);

    return r == KW_OK ? nor_raw(dev, cmd, addr, data, len) : r;
}

/* First step of every operation: a chip that is still at work, or that may still be in the OTP mode, where a read gives the
 * bytes of the OTP area. */
static int nor_ready(nor_dev_t dev)
{
    struct spi_nor_data *d = nor_data(dev);
    int r = nor_settle(dev);

    if (r == KW_OK && (d->state & NOR_ST_OTP) != 0u) {
        r = nor_cmd(dev, NOR_OP_EXSO);
        if (r == KW_OK)
            d->state &= (uint8_t)~NOR_ST_OTP;
    }
    return r;
}

#if !KW_CFG_SPI_NOR_READ_ONLY
/* The sign of failure of the last program or erase, if the chip has one: KW_EIO. */
static int nor_verdict(nor_dev_t dev)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint8_t v;
    int r = KW_OK;

    if ((f->prot & NOR_P_FAIL2) != 0u) {
        r = nor_get(dev, NOR_OP_RDSR2, &v, 1u);
        if (r == KW_OK && (v & NOR_SR2_FAIL) != 0u)
            r = KW_EIO;
    }
    if ((f->prot & NOR_P_FAILB) != 0u) {
        r = nor_get(dev, NOR_OP_RDSCUR, &v, 1u);
        if (r == KW_OK && (v & NOR_SCUR_FAIL) != 0u)
            r = KW_EIO;
    }
    return r;
}

/* The write enable and its command. A chip whose command was refused is not left with an open write enable. */
static int nor_begin(nor_dev_t dev, uint32_t cmd, uint32_t addr, const void *data, uint32_t len)
{
    int r = nor_issue(dev, cmd, addr, len);

    if (r == KW_OK)
        r = nor_wren(dev);
    return r == KW_OK ? nor_raw(dev, cmd | NOR_OUT, addr, (void *)(uintptr_t)data, len) : r;
}

/* Write enable, one command that changes the chip, the wait with the bus held, and the sign of failure. */
static int nor_act(nor_dev_t dev, uint32_t cmd, uint32_t addr, const void *data, uint32_t len, uint32_t ms)
{
    int r = nor_begin(dev, cmd, addr, data, len);

    if (r == KW_OK)
        r = nor_wait(dev, ms);
    return r == KW_OK ? nor_verdict(dev) : r;
}

/* ---- an erase that leaves the bus free ------------------------------------------------------------- */
#define NOR_TICK_US     (1000000u / KW_CFG_TICK_HZ)

/* The erase that was marked has ended with r, or nobody waits for its end any more. */
static void nor_erase_ended(nor_dev_t dev, int r)
{
    struct spi_nor_data *d = nor_data(dev);

    d->state &= (uint8_t)~NOR_ST_ERASE;
    d->failed = (uint8_t)((uint32_t)d->failed << 1 | (r != KW_OK));
    d->ended++;
}

/* One look at a chip that is marked. *busy = 1: it still works. Else the mark is gone and the result is recorded for the thread
 * that began the erase. Returns an error of the bus, with the mark left as it was. */
static int nor_erase_look(nor_dev_t dev, uint32_t *busy)
{
    uint8_t sr;
    int r = nor_get(dev, NOR_OP_RDSR, &sr, 1u);

    *busy = r == KW_OK && (sr & NOR_SR_WIP) != 0u;
    if (r != KW_OK || *busy != 0u)
        return r;
    nor_data(dev)->state &= (uint8_t)~NOR_ST_BUSY;
    nor_erase_ended(dev, nor_verdict(dev));
    return KW_OK;
}

/* Longest time in milliseconds that somebody else waits for one erase command of this chip: ten times that of its slowest command. */
static uint32_t nor_patience(nor_dev_t dev)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint32_t ms = (f->misc & NOR_M_FASTCE) != 0u ? NOR_MS_CHIP : 0u;

    if (ms < f->t_64k * 100u)
        ms = f->t_64k * 100u;
    if (ms < nor_ms_4k(dev))
        ms = nor_ms_4k(dev);
    return 10u * ms;
}
#endif

/* Takes the bus for an operation on this chip, when no erase runs on it and the device is ready. *held = 1: the caller has to
 * release the bus, also after an error; 0: the bus could not be locked. */
static int nor_enter(nor_dev_t dev, uint32_t *held)
{
    const struct kw_device *bus = nor_cfg(dev)->bus;
#if !KW_CFG_SPI_NOR_READ_ONLY
    struct spi_nor_data *d = nor_data(dev);
    uint32_t waited = 0u, busy;
    uint32_t which = 0u;
#endif
    int r;

    for (;;) {
        r = kw_spi_lock(bus);
        *held = r == KW_OK;
        if (r != KW_OK)
            return r;
        if (!kw_dev_is_ready(dev))
            return KW_ENODEV;
#if !KW_CFG_SPI_NOR_READ_ONLY
        if ((d->state & NOR_ST_ERASE) != 0u) {
            r = nor_erase_look(dev, &busy);
            if (r != KW_OK)
                return r;
            if (busy != 0u) {
                if (which != d->begun) {                        /* another erase than the one before: it has its own time */
                    which = d->begun;
                    waited = 0u;
                }
                if (waited >= nor_patience(dev) * 1000u) {
                    nor_erase_ended(dev, KW_ETIMEOUT);          /* NOR_ST_BUSY stays: the next one looks once and gives up */
                    return KW_ETIMEOUT;
                }
                d->state |= NOR_ST_ASKED;
                if (kw_drv_can_block()) {
                    kw_spi_unlock(bus);
                    waited += nor_pause(dev, NOR_TICK_US);
                } else {
                    waited += nor_pause(dev, 100u);             /* the thread of the erase cannot run either */
                    kw_spi_unlock(bus);
                }
                continue;
            }
        }
#endif
        return nor_ready(dev);
    }
}

/* ---- status registers ----------------------------------------------------------------------------- */
/* Registers 1 to 3 as the chip shows them, without the bits that only report something. For nor_sr_read(). */
static int nor_sr_once(nor_dev_t dev, uint8_t s[3])
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint8_t cr[2];
    int r = nor_get(dev, NOR_OP_RDSR, &s[0], 1u);

    if (r != KW_OK)
        return r;
    s[0] &= (uint8_t)~(NOR_SR_WIP | NOR_SR_WEL);
    s[1] = s[2] = 0u;
    if (f->prot == 0u && (f->sr & NOR_QE_MASK) == NOR_QE_NONE)
        return KW_OK;                                   /* nothing is known about another register */
    if (nor_is_mx(f)) {
        r = nor_get(dev, NOR_OP_RDSR3, cr, 2u);
        s[1] = cr[0];
        if ((f->sr & NOR_R3_MASK) == NOR_R3_CR2)
            s[2] = cr[1];
        return r;
    }
    r = nor_get(dev, NOR_OP_RDSR2, &s[1], 1u);
    s[1] &= f->sec2 >> 4 == 2u ? 0x7Fu : 0x7Bu;         /* suspended; and the sign of failure, which is a lock bit on GD25Q16E */
    if (r == KW_OK && (f->sr & NOR_R3_MASK) != 0u)
        r = nor_get(dev, NOR_OP_RDSR3, &s[2], 1u);
    return r;
}

/* The same, read twice: these bits decide which address is protected and what is written into the registers, some of it for
 * ever. KW_EIO: the two reads differ. */
static int nor_sr_read(nor_dev_t dev, uint8_t s[3])
{
    uint8_t again[3];
    int r = nor_sr_once(dev, s);

    if (r == KW_OK)
        r = nor_sr_once(dev, again);
    return r == KW_OK && memcmp(again, s, 3u) != 0 ? KW_EIO : r;
}

#if !KW_CFG_SPI_NOR_READ_ONLY
static int nor_sr_write(nor_dev_t dev, uint32_t wren, uint32_t op, const uint8_t *v, uint32_t n)
{
    int r = wren == NOR_OP_WREN_VOL ? nor_cmd(dev, wren) : nor_wren(dev);

    if (r == KW_OK)
        r = nor_io(dev, op | NOR_OUT, (void *)(uintptr_t)v, n);
    return r == KW_OK ? nor_wait(dev, nor_data(dev)->fam->t_w) : r;
}

/* In spi_nor_data.unsure: a write of register 1 that clears bits of register 2 on some chips was not followed by the repair of
 * register 2: the quad enable bit may be off. Data go over one line until a change of the registers succeeds. */
#define NOR_UNSURE_QE   0x80u
#define NOR_UNSURE_R2   (NOR_UNSURE_QE | 2u)

/* After a stored write that nobody has read back the chip may hold the new value. The one-time and lock bits that this write
 * was to change, and no others, are taken from now[], which two reads agree on. */
static void nor_sr_learn(struct spi_nor_data *d, const uint8_t now[3])
{
    uint32_t i;

    if (d->unsure == 0u)
        return;
    for (i = 0u; i < 2u; i++)
        d->st[i] = (uint8_t)((d->st[i] & ~d->asked[i]) | (now[i] & d->asked[i]));
    if ((d->asked[1] & now[1] & NOR_SR2_LOCK) != 0u) {  /* the last write of a seal: all the others had been read back */
        d->unsure &= NOR_UNSURE_QE;
        d->asked[0] = d->asked[1] = 0u;
    }
}

/* Writes the registers whose value is not the one of want[], then reads all back. For nor_sr_set() only. now: what the chip
 * shows, before and after. wren: NOR_OP_WREN stores, NOR_OP_WREN_VOL does not. once: the one-time and lock bits that may
 * rise, register 1 | register 2 << 8. */
static int nor_sr_put(nor_dev_t dev, uint8_t now[3], const uint8_t want[3], uint32_t wren, uint32_t once)
{
    struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t kind = f->sr & NOR_QE_MASK, r3 = f->sr & NOR_R3_MASK, i;
    uint8_t change[3];
    int r = KW_OK;

    if ((d->unsure & NOR_UNSURE_R2) != 0u)
        once |= (uint32_t)d->st[1] << 8;                /* bits that had been set, and that a write may have cleared */
    if ((want[0] & ~now[0] & f->guard[0] & ~once & 0xFFu) != 0u || (want[1] & ~now[1] & f->guard[1] & ~(once >> 8) & 0xFFu) != 0u)
        return KW_EPERM;
    if (kind != NOR_QE_S1B6 && (now[1] & NOR_SR2_LOCK) != 0u)
        return KW_EPROT;
    /* To store a value the write is needed also where the chip shows it already, if only as a volatile setting. */
    for (i = 0u; i < 3u; i++)
        change[i] = want[i] != now[i] || (wren == NOR_OP_WREN && (want[i] != d->st[i] || (d->unsure >> i & 1u) != 0u));
    if (wren == NOR_OP_WREN) {                          /* from here until nor_sr_set() has the read-back */
        d->unsure |= (uint8_t)(change[0] | change[1] << 1 | change[2] << 2);
        if (kind != NOR_QE_S1B6)
            d->unsure |= (uint8_t)(change[0] << 1);     /* 01h writes register 2 as well, or clears bits of it */
        for (i = 0u; i < 2u; i++)
            d->asked[i] |= (uint8_t)((want[i] ^ d->st[i]) & f->guard[i]);
    }
    if (kind == NOR_QE_31H) {
        if (change[0] != 0u) {
            d->unsure |= NOR_UNSURE_QE;
            r = nor_sr_write(dev, wren, NOR_OP_WRSR, &want[0], 1u);
            if (r == KW_OK)
                r = nor_sr_read(dev, now);              /* some chips clear bits of register 2 with that write */
            change[1] |= want[1] != now[1];
        }
        if (r == KW_OK && change[1] != 0u)
            r = nor_sr_write(dev, wren, NOR_OP_WRSR2, &want[1], 1u);
    } else if (change[0] != 0u || change[1] != 0u || (r3 == NOR_R3_CR2 && change[2] != 0u)) {
        /* Macronix gets the second byte only when a bit of it changes: it holds the bottom bit, which can be set once. */
        i = kind == NOR_QE_01W ? 2u : r3 == NOR_R3_CR2 && change[2] != 0u ? 3u : change[1] != 0u ? 2u : 1u;
        r = nor_sr_write(dev, wren, NOR_OP_WRSR, want, i);
    }
    if (r == KW_OK && change[2] != 0u && r3 != NOR_R3_CR2)
        r = nor_sr_write(dev, wren, r3 == NOR_R3_11H ? NOR_OP_WRSR3 : NOR_OP_WRSR2, &want[2], 1u);
    if (r == KW_OK)
        r = nor_sr_read(dev, now);
    if (r != KW_OK || memcmp(now, want, 3u) == 0)
        return r;
    return (now[0] & NOR_SR1_LOCK) != 0u ? KW_EPROT : KW_EIO;       /* the pin WP# may hold them */
}

/* THE ONLY WAY to a status register, by nor_sr_set() below: changes the bits m[] to v[]. stored: 0 until the next reset, else
 * for good. once: as above.
 *
 * What is stored is made from the stored values, never from what the chip shows: a volatile setting would become permanent.
 * Such a setting of other bits is put back afterwards. One-time and lock bits must read as remembered: a bit that is read
 * as 1 without being it would be written back, for ever.
 *
 * KW_OK for a stored change means that the write was read back, now or earlier: behind a write that failed the registers are
 * written again, whatever they show, so that a repeated and an opposite call both do what they say. */
static int nor_sr_change(nor_dev_t dev, const uint8_t m[3], const uint8_t v[3], uint32_t stored, uint32_t once)
{
    struct spi_nor_data *d = nor_data(dev);
    const uint8_t *guard = d->fam->guard;
    uint8_t now[3], view[3], keep[3], other;
    uint32_t i;
    int r = nor_sr_read(dev, now);

    if (r != KW_OK)
        return r;
    nor_sr_learn(d, now);
    other = (uint8_t)((now[1] ^ d->st[1]) & guard[1]);
    if ((d->unsure & NOR_UNSURE_R2) != 0u)
        other &= now[1];                                /* a bit that a write has cleared is set again below */
    if ((((now[0] ^ d->st[0]) & guard[0]) | other) != 0u)
        return KW_EIO;
    for (i = 0u; i < 3u; i++) {
        view[i] = (uint8_t)(((now[i] | (i == 1u ? d->st[1] & guard[1] : 0u)) & ~m[i]) | v[i]);
        keep[i] = (uint8_t)((d->st[i] & ~m[i]) | v[i]);
    }
    if (stored != 0u && (d->unsure != 0u || memcmp(keep, d->st, 3u) != 0)) {
        r = nor_sr_put(dev, now, keep, NOR_OP_WREN, once);
        if (r != KW_OK)
            return r;
        memcpy(d->st, keep, 3u);
        d->unsure &= NOR_UNSURE_QE;
        d->asked[0] = d->asked[1] = 0u;
    }
    if (memcmp(view, now, 3u) == 0)
        return KW_OK;
    return (d->fam->prot & NOR_P_VOL) != 0u ? nor_sr_put(dev, now, view, NOR_OP_WREN_VOL, 0u) : KW_EIO;
}

static void nor_choose(nor_dev_t dev);                  /* below: the commands, by what the registers say */

static int nor_sr_set(nor_dev_t dev, const uint8_t m[3], const uint8_t v[3], uint32_t stored, uint32_t once)
{
    struct spi_nor_data *d = nor_data(dev);
    uint32_t slow = d->unsure & NOR_UNSURE_QE;
    int r = nor_sr_change(dev, m, v, stored, once);

    if (r == KW_OK) {                                   /* the registers show what they should, quad enable included */
        d->unsure &= (uint8_t)~NOR_UNSURE_QE;
        if (slow != 0u)
            nor_choose(dev);
    } else if ((d->unsure & NOR_UNSURE_QE) != 0u) {
        d->rd = RD_FAST;
        d->wr = 0u;
    }
    return r;
}
#endif

/* ---- what is protected ---------------------------------------------------------------------------- */
/* The protection field of the registers as a code of spi_nor_parts.h. */
static uint32_t nor_code(const struct spi_nor_family *f, const uint8_t s[3])
{
    if (nor_rule_b(f))
        return ((s[0] >> 2) & 15u) | ((s[1] & NOR_CR_BOTTOM) != 0u ? NOR_C_BOTTOM : 0u);
    return ((s[0] >> 2) & 7u) | ((s[0] >> 1) & (NOR_C_BOTTOM | NOR_C_4K)) | (s[1] & NOR_C_CMP);
}

/* *units = 1: the individual locks are in force, 0: the range. */
static int nor_scheme(nor_dev_t dev, const uint8_t s[3], uint32_t *units)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint8_t v = 0u;
    int r = KW_OK;

    if (f->units == NOR_U_DPB) {
        r = nor_get(dev, NOR_OP_RDSCUR, &v, 1u);
        *units = (v & NOR_SCUR_UNITS) != 0u;
    } else {
        *units = f->units == NOR_U_WPS && (s[2] & NOR_SR3_WPS) != 0u;
    }
    return r;
}

/* Size of the unit with an individual lock that holds this address. */
static uint32_t nor_unit(uint32_t size, uint32_t addr)
{
    return addr < 0x10000u || addr >= size - 0x10000u ? 0x1000u : 0x10000u;
}

static int nor_unit_get(nor_dev_t dev, uint32_t addr, uint32_t *locked)
{
    uint8_t v = 0u;
    int r = nor_addr_io(dev, nor_data(dev)->fam->units == NOR_U_DPB ? NOR_CMD(0xE0u, 4u, 0u, 0u) : NOR_CMD(0x3Du, 3u, 0u, 0u),
                        addr, &v, 1u);

    *locked = v & 1u;
    return r;
}

/* *hit = 1 if a byte of [off, off + len) is write-protected now. */
static int nor_hit(nor_dev_t dev, uint32_t off, uint32_t len, uint32_t *hit)
{
    const struct spi_nor_data *d = nor_data(dev);
    uint32_t units, addr, w[2];
    uint8_t s[3];
    int r;

    *hit = 0u;
    if (d->fam->prot == 0u)
        return KW_OK;
    r = nor_sr_read(dev, s);
    if (r == KW_OK)
        r = nor_scheme(dev, s, &units);
    if (r != KW_OK)
        return r;
    if (units == 0u) {
        spi_nor_bp_range(d->size, nor_rule_b(d->fam), nor_code(d->fam, s), w);
        *hit = (uint32_t)kw_span_meets(off, len, w[0], w[1] - w[0]);
        return KW_OK;
    }
    for (addr = off & ~(nor_unit(d->size, off) - 1u); addr < off + len && *hit == 0u && r == KW_OK; addr += nor_unit(d->size, addr))
        r = nor_unit_get(dev, addr, hit);
    return r;
}

/* Bit n of *locked: security register n is read-only for ever. */
static int nor_sec_locks(nor_dev_t dev, uint8_t *locked)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint32_t count = (f->sec >> 2) & 3u;
    uint8_t v = 0u;
    int r;

    *locked = 0u;
    if ((f->sec & NOR_SEC_OTP) != 0u) {
        r = nor_get(dev, NOR_OP_RDSCUR, &v, 1u);
        if (count == 1u)
            *locked = (v & (NOR_SCUR_CUST | NOR_SCUR_FACT)) != 0u;
        else
            *locked = (uint8_t)(((v & NOR_SCUR_CUST) != 0u ? 1u : 0u) | ((v & NOR_SCUR_FACT) != 0u ? 2u : 0u));
        return r;
    }
    if (count == 0u)
        return KW_OK;
    r = nor_get(dev, NOR_OP_RDSR2, &v, 1u);
    *locked = (uint8_t)((uint32_t)v >> (f->sec2 >> 4) & ((1u << count) - 1u));
    return r;
}

static int nor_protection(nor_dev_t dev, struct kw_flash_prot *p)
{
    const struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t units = 0u, hit = 0u, w[2];
    uint8_t s[3];
    int r;

    if (f->prot == 0u)
        return KW_ENOTSUP;
    if (!kw_span_ok(p->ask.off, p->ask.len, d->size))
        return KW_EINVAL;
    if ((d->state & NOR_ST_SIZE) != 0u)                 /* the ranges of the chip count from a size that nobody knows */
        return KW_ENOTSUP;
    r = nor_sr_read(dev, s);
    if (r == KW_OK)
        r = nor_scheme(dev, s, &units);
    if (r == KW_OK && p->ask.len != 0u)
        r = nor_hit(dev, p->ask.off, p->ask.len, &hit);
    if (r != KW_OK)
        return r;
    w[0] = w[1] = 0u;
    if (units == 0u)
        spi_nor_bp_range(d->size, nor_rule_b(f), nor_code(f, s), w);
    p->range.off = w[0];
    p->range.len = w[1] - w[0];
    p->scheme = units != 0u ? KW_FLASH_SCHEME_UNITS : KW_FLASH_SCHEME_RANGE;
    p->hit = (uint8_t)hit;
    p->sr_lock = KW_FLASH_SR_OPEN;
    if (f->seal != 0u && (s[1] & NOR_SR2_LOCK) != 0u)
        p->sr_lock = (f->seal & NOR_L_PERM) != 0u && (s[0] & NOR_SR1_LOCK) != 0u ? KW_FLASH_SR_PERM : KW_FLASH_SR_POWER;
    else if ((s[0] & NOR_SR1_LOCK) != 0u && (nor_is_mx(f) ? s[0] & NOR_SR1_QE_MX : s[1] & NOR_SR2_QE) == 0u)
        p->sr_lock = KW_FLASH_SR_PIN;
    return nor_sec_locks(dev, &p->sec_locked);
}

/* ---- changing the protection ---------------------------------------------------------------------- */
#if !KW_CFG_SPI_NOR_READ_ONLY
static int nor_unit_set(nor_dev_t dev, uint32_t addr, uint32_t lock)
{
    uint8_t v = lock != 0u ? 0xFFu : 0u;
    int r;

    if (nor_data(dev)->fam->units == NOR_U_DPB)
        r = nor_begin(dev, NOR_CMD(0xE1u, 4u, 0u, 0u) | NOR_UNIT(NOR_LOCK), addr, &v, 1u);
    else
        r = nor_begin(dev, NOR_CMD(lock != 0u ? 0x36u : 0x39u, 3u, 0u, 0u) | NOR_UNIT(NOR_LOCK), addr, NULL, 0u);
    return r == KW_OK ? nor_wait(dev, 1u) : r;
}

/* Individual locks. op: 0 exactly the range *q, else KW_FLASH_PROT_ADD or _REMOVE. */
static int nor_protect_units(nor_dev_t dev, struct kw_flash_range *q, uint32_t op)
{
    uint32_t size = nor_data(dev)->size, lo = q->off, hi = q->off + q->len, addr, unit;
    uint32_t lock = op != KW_FLASH_PROT_REMOVE, inside = 1u, got;
    int r = KW_OK;

    if (q->len != 0u) {
        lo &= ~(nor_unit(size, lo) - 1u);
        unit = nor_unit(size, hi - 1u);
        hi = (hi + unit - 1u) & ~(unit - 1u);
        if (lo != q->off || hi != q->off + q->len) {
            q->off = lo;
            q->len = hi - lo;
            return KW_ERANGE;
        }
    }
    if (op == 0u) {                                     /* one command for the larger side, then the units of the smaller one */
        inside = q->len <= size / 2u;
        lock = inside;
        r = nor_wren(dev);
        if (r == KW_OK)
            r = nor_cmd(dev, inside != 0u ? NOR_OP_UNLOCK_ALL : NOR_OP_LOCK_ALL);
        if (r == KW_OK)
            r = nor_wait(dev, 1u);
    }
    for (addr = 0u; addr < size && r == KW_OK; addr += nor_unit(size, addr))
        if ((addr >= lo && addr < hi) == (inside != 0u))
            r = nor_unit_set(dev, addr, lock);
    /* Read back: all of them, or those that were changed. */
    for (addr = 0u; addr < size && r == KW_OK; addr += nor_unit(size, addr)) {
        unit = addr >= lo && addr < hi;
        if (op != 0u && unit == 0u)
            continue;
        r = nor_unit_get(dev, addr, &got);
        if (r == KW_OK && got != (op == KW_FLASH_PROT_REMOVE ? 0u : unit))
            r = KW_EIO;
    }
    return r;
}

static int nor_protect(nor_dev_t dev, struct kw_flash_range *q, uint32_t how)
{
    const struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t base = how & (KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_STORED), op = how & ~base;
    uint32_t rule_b = nor_rule_b(f), units, want, w[2], got[2];
    uint8_t s[3], m[3] = { 0u, 0u, 0u }, v[3] = { 0u, 0u, 0u };
    int r, code;

    if (base == 0u || base == (KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_STORED) || (op & (op - 1u)) != 0u ||
        op > KW_FLASH_PROT_SCHEME_RANGE)
        return KW_EINVAL;
    if (op < KW_FLASH_PROT_SCHEME_UNITS && (q == NULL || !kw_span_ok(q->off, q->len, d->size)))
        return KW_EINVAL;
    if (f->prot == 0u)
        return KW_ENOTSUP;
    r = nor_sr_read(dev, s);
    if (r == KW_OK)
        r = nor_scheme(dev, s, &units);
    if (r != KW_OK)
        return r;

    if (op >= KW_FLASH_PROT_SCHEME_UNITS) {
        want = op == KW_FLASH_PROT_SCHEME_UNITS;
        if (f->units == 0u)
            return want != 0u ? KW_ENOTSUP : KW_OK;
        if (f->units == NOR_U_DPB)                      /* switched by a seal, and never back */
            return want == units ? KW_OK : want != 0u ? KW_EPERM : KW_ENOTSUP;
        m[2] = NOR_SR3_WPS;
        v[2] = want != 0u ? NOR_SR3_WPS : 0u;
        return nor_sr_set(dev, m, v, base & KW_FLASH_PROT_STORED, 0u);
    }
    if (units != 0u)
        return base == KW_FLASH_PROT_STORED ? KW_ENOTSUP : nor_protect_units(dev, q, op);
    if (op != 0u || (base == KW_FLASH_PROT_VOLATILE && (f->prot & NOR_P_VOL) == 0u))
        return KW_ENOTSUP;

    w[0] = q->len != 0u ? q->off : 0u;
    w[1] = w[0] + q->len;
    /* While the bottom bit of Macronix is 0 the only range that contains [0, x) is the whole chip. Handed back as "the
     * nearest", a caller that tries again would protect everything. */
    if (rule_b != 0u && (s[1] & NOR_CR_BOTTOM) == 0u && w[0] == 0u && w[1] != 0u && w[1] != d->size)
        return KW_EPERM;
    code = spi_nor_bp_find(d->size, rule_b, (s[1] & NOR_CR_BOTTOM) != 0u ? NOR_C_BOTTOM : 0u, w, got);
    if (code < 0) {
        q->off = got[0];
        q->len = got[1] - got[0];
        return KW_ERANGE;
    }
    spi_nor_bp_range(d->size, rule_b, nor_code(f, d->st), got);
    if (got[0] == w[0] && got[1] == w[1])               /* another code of the same range is stored: no reason to write */
        code = (int)nor_code(f, d->st);
    if (rule_b != 0u) {
        m[0] = 0x3Cu;
        v[0] = (uint8_t)((code & 15) << 2);
    } else {
        m[0] = 0x7Cu;
        m[1] = NOR_C_CMP;
        v[0] = (uint8_t)((code & 7) << 2 | (code & (int)(NOR_C_BOTTOM | NOR_C_4K)) << 1);
        v[1] = (uint8_t)(code & (int)NOR_C_CMP);
    }
    return nor_sr_set(dev, m, v, base & KW_FLASH_PROT_STORED, 0u);
}
#endif

/* 1: nothing is written: the board says so, or two sources tell different sizes of the chip. */
static uint32_t nor_fixed(nor_dev_t dev)
{
    return (nor_cfg(dev)->flags & SPI_NOR_F_RO) != 0u || (nor_data(dev)->state & NOR_ST_SIZE) != 0u;
}

/* ---- the entry check ------------------------------------------------------------------------------ */
/* The operations of the class. In this order: nor_ask() refuses the kinds from OP_PROTECT on for a chip of doubtful size, those
 * from OP_SEAL on behind a trip of a guard, and those from OP_WRITE on for a read-only device. */
enum {
    OP_READ, OP_PROTECTION, OP_UID, OP_SEC_READ, OP_SREG, OP_CMD, OP_PROTECT, OP_SEAL,
    OP_WRITE, OP_ERASE, OP_SEC_UNLOCK, OP_SEC_WRITE, OP_SEC_ERASE
};

/* The part of nor_ask() about calls that may change something. */
static __attribute__((noinline)) int nor_ask_change(nor_dev_t dev, uint32_t kind, uint32_t a, uint32_t b)
{
    uint32_t sreg = kind == OP_SREG && b > 0xFFu;       /* it changes a status register, and does not only read it */

    if ((kind >= OP_WRITE && nor_fixed(dev) != 0u) ||
        ((kind >= OP_PROTECT || sreg != 0u) && (nor_data(dev)->state & NOR_ST_SIZE) != 0u))
        return KW_EPERM;
    /* What a status register keeps without power is storage as well. A setting that the next reset takes back is not. */
    if ((kind >= OP_SEAL || (sreg != 0u && (a & KW_FLASH_SREG_VOLATILE) == 0u) ||
         (kind == OP_PROTECT && (a & KW_FLASH_PROT_STORED) != 0u)) && !KW_GUARD_CHECK(LATCH, !kw_guard_latched()))
        return KW_EGUARD;
    return KW_OK;
}

/* Entry check of a device that is ready: sends nothing. nor_op() asks before it takes the bus and behind that, and a write or an erase
 * of several pieces asks again for the rest whenever the bus was free. */
static int nor_ask(nor_dev_t dev, uint32_t kind, uint32_t a, const void *p, uint32_t b)
{
    const struct spi_nor_data *d = nor_data(dev);
    int r = kind >= OP_SREG ? nor_ask_change(dev, kind, a, b) : KW_OK;

    if (r != KW_OK)
        return r;
    if (kind == OP_READ || kind == OP_WRITE || kind == OP_ERASE) {
        if (!KW_GUARD_CHECK(NOR_L2, b != 0u && kw_span_ok(a, b, d->size) &&
                                    (kind != OP_ERASE || ((a | b) & (d->erase_min - 1u)) == 0u)))
            return KW_EINVAL;
        if (kind != OP_READ && kw_guard_write(dev, 0u, a, b) != KW_OK)
            return KW_EPERM;
    }
    if (kind == OP_READ || kind == OP_WRITE || kind == OP_UID || kind == OP_SEC_READ || kind == OP_SEC_WRITE)
        return kw_span_mem(p, b) &&
               (kind == OP_WRITE || kind == OP_SEC_WRITE || KW_GUARD_CHECK(MEM_M1, kw_guard_dest(p, b))) ? KW_OK : KW_EINVAL;
    return p == NULL && (kind == OP_PROTECTION || kind == OP_SREG || kind == OP_CMD) ? KW_EINVAL : KW_OK;
}

/* ---- the array ------------------------------------------------------------------------------------ */
#define QUAD_1144   (KW_SPI_MEM_ADDR_4 | KW_SPI_MEM_DATA_4)
/* Read commands, the better ones behind (spi_nor_data.rd), and the data lines they need. */
static const uint32_t nor_reads[] = {                   /* RD_* */
    NOR_CMD(NOR_OP_READ, 3u, 0u, 0u),
    NOR_CMD(0x0Bu, 3u, 8u, 0u),
    NOR_CMD(0x3Bu, 3u, 8u, KW_SPI_MEM_DATA_2),
    NOR_CMD(0x6Bu, 3u, 8u, KW_SPI_MEM_DATA_4),
    NOR_CMD(0xEBu, 3u, 6u, QUAD_1144),                  /* two of the six clocks are the mode byte: FFh, no mode is entered */
};
static const uint8_t nor_read_lines[] = { 1u, 1u, 2u, 4u, 4u };

#if !KW_CFG_SPI_NOR_READ_ONLY
/* Program commands (spi_nor_data.wr). */
static const uint32_t nor_writes[] = {
    NOR_CMD(NOR_OP_PP, 3u, 0u, 0u) | NOR_UNIT(8),
    NOR_CMD(0x32u, 3u, 0u, KW_SPI_MEM_DATA_4) | NOR_UNIT(8),
    NOR_CMD(0x38u, 3u, 0u, QUAD_1144) | NOR_UNIT(8),    /* Macronix */
};
#endif

static int nor_read(nor_dev_t dev, uint32_t off, void *buf, uint32_t len)
{
    return nor_addr_io(dev, nor_reads[nor_data(dev)->rd], off, buf, len);
}

#if !KW_CFG_SPI_NOR_READ_ONLY
static uint32_t nor_ms_program(nor_dev_t dev)
{
    uint32_t t = nor_data(dev)->fam->t_pp;

    return t != 0u ? t : nor_cfg(dev)->prog_ms;
}

/* Lets others use the bus and the chip between two pieces, and asks again whether the rest, `len` bytes at `off`, may be written (kind:
 * OP_WRITE, from p, or OP_ERASE): meanwhile a guard may have tripped, somebody may have closed the area, or a resume may have
 * found another chip. *held = 0: the bus could not be locked again, the caller must not unlock it. */
static int nor_breathe(nor_dev_t dev, uint32_t kind, uint32_t off, const void *p, uint32_t len, uint32_t *held)
{
    struct spi_nor_data *d = nor_data(dev);
    uint32_t asked = d->state & NOR_ST_ASKED;
    int r;

    d->state &= (uint8_t)~NOR_ST_ASKED;
    kw_spi_unlock(nor_cfg(dev)->bus);
    if (asked != 0u && kw_drv_can_block())
        (void)nor_pause(dev, 2u * NOR_TICK_US);         /* whoever has asked sleeps, too, up to two ticks: he comes first */
    r = nor_enter(dev, held);
    return r == KW_OK ? nor_ask(dev, kind, off, p, len) : r;
}

/* One erase command. Where the caller can sleep the bus is free while the chip works. *held as nor_breathe(): it is 1 at the
 * start. */
static int nor_erase_piece(nor_dev_t dev, uint32_t cmd, uint32_t addr, uint32_t ms, uint32_t *held)
{
    const struct kw_device *bus = nor_cfg(dev)->bus;
    struct spi_nor_data *d = nor_data(dev);
    uint32_t waited = 0u, step = 2000u, busy, later;
    uint32_t mine;
    int r;

    if (!kw_drv_can_block())
        return nor_act(dev, cmd, addr, NULL, 0u, ms);
    r = nor_begin(dev, cmd, addr, NULL, 0u);
    if (r != KW_OK)
        return r;
    d->state = (uint8_t)((d->state | NOR_ST_ERASE) & ~NOR_ST_ASKED);
    mine = ++d->begun;
    for (;;) {
        kw_spi_unlock(bus);
        waited += nor_pause(dev, step);
        if (step < 10000u)
            step += NOR_TICK_US;
        r = kw_spi_lock(bus);
        *held = r == KW_OK;
        if (r != KW_OK)
            return r;                                   /* the mark stays: the next user of the chip finishes the wait */
        later = d->ended - mine;                        /* erases that have ended behind this one; it runs: all ones */
        if (later == UINT32_MAX) {
            if (!kw_dev_is_ready(dev))
                return KW_ENODEV;
            r = nor_erase_look(dev, &busy);
            if (r != KW_OK)
                return r;
            if (busy != 0u) {
                if (waited < ms * 1000u)
                    continue;
                nor_erase_ended(dev, KW_ETIMEOUT);
                return KW_ETIMEOUT;
            }
            later = 0u;
        }
        /* With eight or more behind it nobody knows any more how it ended: an error says so. */
        return later < 8u && (d->failed >> later & 1u) == 0u ? KW_OK : KW_EIO;
    }
}

static int nor_guard(nor_dev_t dev, uint32_t off, uint32_t len)
{
    uint32_t hit;
    int r = nor_hit(dev, off, len, &hit);

    return r == KW_OK && hit != 0u ? KW_EPROT : r;
}

static int nor_write(nor_dev_t dev, uint32_t off, const uint8_t *src, uint32_t len, uint32_t *held)
{
    uint32_t piece, n;
    /* The whole of it before the first page: what cannot end well does not begin. */
    int r = nor_judge(dev, nor_data(dev)->wr < sizeof nor_writes / sizeof nor_writes[0] && kw_span_ok(off, len, nor_data(dev)->top.v),
                      off, len);

    while (len != 0u && r == KW_OK) {
        piece = NOR_SECTOR - (off & (NOR_SECTOR - 1u));     /* what is programmed under one hold of the bus */
        if (piece > len)
            piece = len;
        r = nor_guard(dev, off, piece);
        len -= piece;
        while (piece != 0u && r == KW_OK) {
            n = NOR_PAGE - (off & (NOR_PAGE - 1u));
            if (n > piece)
                n = piece;
            r = nor_act(dev, nor_writes[nor_data(dev)->wr], off, src, n, nor_ms_program(dev));
            off += n;
            src += n;
            piece -= n;
        }
        if (len != 0u && r == KW_OK)
            r = nor_breathe(dev, OP_WRITE, off, src, len, held);
    }
    return r;
}

static int nor_erase(nor_dev_t dev, uint32_t off, uint32_t len, uint32_t *held)
{
    const struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f;
    uint32_t cmd, n, ms, large, unit = d->erase_min == NOR_PAGE ? NOR_PAGE : NOR_SECTOR;
    int r = nor_judge(dev, ((off | len) & (unit - 1u)) == 0u && kw_span_ok(off, len, d->top.v), off, len);

    while (len != 0u && r == KW_OK) {
        if (d->op_4k == 0u)                             /* here, like the family: a resume between two pieces may find another chip */
            return KW_ENOTSUP;
        f = d->fam;
        large = f->t_64k != 0u;
        cmd = NOR_CMD(d->op_4k, 3u, 0u, 0u) | NOR_UNIT(12);
        n = NOR_SECTOR;
        ms = nor_ms_4k(dev);
        if (len == d->size && (f->misc & NOR_M_FASTCE) != 0u) {
            cmd = NOR_CMD(0xC7u, 0u, 0u, 0u);           /* no address: nor_issue() has nothing to look at */
            n = len;
            ms = NOR_MS_CHIP;
            r = nor_judge(dev, off == 0u && len == d->top.v, off, len);
        } else if (large != 0u && (off & 0xFFFFu) == 0u && len >= 0x10000u) {
            cmd = NOR_CMD(0xD8u, 3u, 0u, 0u) | NOR_UNIT(16);
            n = 0x10000u;
            ms = f->t_64k * 100u;
        } else if (large != 0u && (off & 0x7FFFu) == 0u && len >= 0x8000u) {
            cmd = NOR_CMD(0x52u, 3u, 0u, 0u) | NOR_UNIT(15);
            n = 0x8000u;
            ms = f->t_64k * 100u;
        } else if ((off & (NOR_SECTOR - 1u)) != 0u || len < NOR_SECTOR) {
            cmd = NOR_CMD(0x81u, 3u, 0u, 0u) | NOR_UNIT(8);
            n = NOR_PAGE;
        }
        if (r == KW_OK)
            r = nor_guard(dev, off, n);
        if (r == KW_OK)
            r = nor_erase_piece(dev, cmd, off, ms, held);
        off += n;
        len -= n;
        if (len != 0u && r == KW_OK)
            r = nor_breathe(dev, OP_ERASE, off, NULL, len, held);
    }
    return r;
}
#endif

/* ---- security registers and unique ID ------------------------------------------------------------- */
enum { SEC_READ, SEC_WRITE, SEC_ERASE };

/* May this be done with the bytes [off, off + len) of the area? open: number + 1 of the register that kw_flash_sec_unlock() has
 * opened for this call, 0: none. KW_EPERM: another one, or more than one register. KW_EPROT: it is locked for ever. */
static int nor_sec_ask(nor_dev_t dev, uint32_t what, uint32_t off, uint32_t len, uint32_t open)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint32_t lg = f->sec >> 4, size = 1u << lg, count = (f->sec >> 2) & 3u;

    if (count == 0u || (what == SEC_ERASE && (f->sec & NOR_SEC_OTP) != 0u))
        return KW_ENOTSUP;
    if (!KW_GUARD_CHECK(NOR_L2, len != 0u && kw_span_ok(off, len, count << lg) &&
                                (what != SEC_ERASE || ((off | len) & (size - 1u)) == 0u)))
        return KW_EINVAL;
#if !KW_CFG_SPI_NOR_READ_ONLY
    if (what != SEC_READ) {
        uint8_t locked;
        int r;

        if (!KW_GUARD_CHECK(NOR_SEC, (off >> lg) + 1u == open && len <= size - (off & (size - 1u))))
            return KW_EPERM;
        r = nor_sec_locks(dev, &locked);
        return r == KW_OK && ((uint32_t)locked >> (off >> lg) & 1u) != 0u ? KW_EPROT : r;
    }
#else
    (void)open;
#endif
    return KW_OK;
}

/* Behind nor_sec_ask(). */
static int nor_sec(nor_dev_t dev, uint32_t what, uint32_t off, uint8_t *buf, uint32_t len, uint32_t *held)
{
    struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t lg = f->sec >> 4, size = 1u << lg, otp = (f->sec & NOR_SEC_OTP) != 0u, n, addr;
    /* The shifts below cannot wrap, and an erase clears no more than was asked for. */
    int r = nor_judge(dev, (what != SEC_ERASE || ((off | len) & (size - 1u)) == 0u) && kw_span_ok(off, len, ((f->sec >> 2) & 3u) << lg),
                      off, len), e;

#if KW_CFG_SPI_NOR_READ_ONLY
    (void)held;
#endif
    if (r == KW_OK && otp != 0u) {
        d->state |= NOR_ST_OTP;                         /* until the way back has been acknowledged by the bus */
        r = nor_cmd(dev, NOR_OP_ENSO);
    }
    while (len != 0u && r == KW_OK) {
        n = size - (off & (size - 1u));                 /* the chip wraps inside a register, and a program inside a page */
        if (what == SEC_WRITE && n > NOR_PAGE - (off & (NOR_PAGE - 1u)))
            n = NOR_PAGE - (off & (NOR_PAGE - 1u));
        if (n > len)
            n = len;
        addr = otp != 0u ? off : ((f->sec2 & 15u) + (off >> lg)) << 12 | (off & (size - 1u));
#if !KW_CFG_SPI_NOR_READ_ONLY
        if (what == SEC_ERASE)                          /* one register, one command */
            r = nor_erase_piece(dev, NOR_CMD(0x44u, 3u, 0u, 0u) | NOR_UNIT(lg) | NOR_IN_SEC, addr, nor_ms_4k(dev), held);
        else if (what == SEC_WRITE)
            r = nor_act(dev, NOR_CMD(otp != 0u ? NOR_OP_PP : 0x42u, 3u, 0u, 0u) | NOR_UNIT(8) | NOR_IN_SEC, addr, buf, n,
                        nor_ms_program(dev));
        else
#endif
            r = nor_addr_io(dev, NOR_CMD(otp != 0u ? 0x0Bu : 0x48u, 3u, 8u, 0u) | NOR_IN_SEC, addr, buf, n);
        off += n;
        len -= n;
        if (what != SEC_ERASE)
            buf += n;
    }
    /* A chip that is still busy ignores the way back: the next operation makes it then. */
    if ((d->state & (NOR_ST_OTP | NOR_ST_BUSY)) == NOR_ST_OTP) {
        e = nor_ready(dev);
        if (r == KW_OK)
            r = e;
    }
    return r;
}

static int nor_sec_do(nor_dev_t dev, uint32_t what, uint32_t off, uint8_t *buf, uint32_t len, uint32_t open, uint32_t *held)
{
    int r = nor_sec_ask(dev, what, off, len, open);

    return r == KW_OK ? nor_sec(dev, what, off, buf, len, held) : r;
}

#if !KW_CFG_SPI_NOR_READ_ONLY
static int nor_sec_unlock(nor_dev_t dev, uint32_t reg, uint32_t key)
{
    struct spi_nor_data *d = nor_data(dev);

    if (reg >= ((d->fam->sec >> 2) & 3u))
        return KW_ENOTSUP;
    if (key != KW_FLASH_SEC_KEY(reg))
        return KW_EINVAL;
    kw_atomic_set(&d->sec_open, reg + 1u);
    return KW_OK;
}
#endif

static int nor_uid(nor_dev_t dev, uint8_t *buf, uint32_t len)
{
    uint32_t n = (nor_data(dev)->fam->misc & 3u) * 8u;

    if (n == 0u)
        return KW_ENOTSUP;
    return len < n ? KW_EINVAL : nor_addr_io(dev, NOR_CMD(0x4Bu, 3u, 8u, 0u), 0u, buf, n);
}

/* ---- locks that a program cannot take back -------------------------------------------------------- */
#if !KW_CFG_SPI_NOR_READ_ONLY
/* KW_EPERM if the lock would freeze a boot slot (partition with kw,index 1 to 4) that is protected: no update would be
 * possible any more. any: the lock protects everything, so a slot is enough. */
static int nor_slots(nor_dev_t dev, uint32_t any)
{
#if defined(KW_DT_SLOT_UNIT)
#if KW_DT_SLOT_UNIT == 1                                /* the slots are in a flash memory, counted in bytes */
    static const uint32_t slots[][2] = {
#ifdef KW_DT_SLOT1_START
        { KW_DT_SLOT1_START, KW_DT_SLOT1_COUNT },
#endif
#ifdef KW_DT_SLOT2_START
        { KW_DT_SLOT2_START, KW_DT_SLOT2_COUNT },
#endif
#ifdef KW_DT_SLOT3_START
        { KW_DT_SLOT3_START, KW_DT_SLOT3_COUNT },
#endif
#ifdef KW_DT_SLOT4_START
        { KW_DT_SLOT4_START, KW_DT_SLOT4_COUNT },
#endif
    };
    uint32_t i, hit = any;
    int r = KW_OK;

    for (i = 0u; i < sizeof slots / sizeof slots[0] && hit == 0u && r == KW_OK; i++)
        if (kw_span_ok(slots[i][0], slots[i][1], nor_data(dev)->size))      /* else: this chip does not hold it */
            r = nor_hit(dev, slots[i][0], slots[i][1], &hit);
    return r == KW_OK && hit != 0u ? KW_EPERM : r;
#endif
#endif
    (void)dev;
    (void)any;
    return KW_OK;
}

/* KW_EPERM if the range in force is not the one of kw,protect-at-start. Under a lock of the registers no start could set that
 * one any more, and the device would be gone: until power-off, or for ever. Individual locks are not in these registers. */
static int nor_start_range(nor_dev_t dev, const uint8_t s[3])
{
    const struct spi_nor_cfg *cfg = nor_cfg(dev);
    const struct spi_nor_data *d = nor_data(dev);
    uint32_t w[2], lo;

    if (cfg->n_protect != 2u || (d->fam->units == NOR_U_WPS && (s[2] & NOR_SR3_WPS) != 0u))
        return KW_OK;
    lo = cfg->protect[1] != 0u ? cfg->protect[0] : 0u;
    spi_nor_bp_range(d->size, nor_rule_b(d->fam), nor_code(d->fam, s), w);
    return w[0] == lo && w[1] == lo + cfg->protect[1] ? KW_OK : KW_EPERM;
}

/* Status registers read-only until power-off, or for ever. What freezes is what is in force. A volatile setting would end at the
 * next reset of the chip, behind the lock: so the registers are stored as they are first, and the lock is the last write.
 * Not inlined: nor_op() is on the way of every read. */
static int __attribute__((noinline)) nor_seal_sr(nor_dev_t dev, uint32_t for_ever, uint32_t slots_too)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint8_t s[3], m[3], v[3];
    uint32_t i;
    int r;

    if ((f->seal & (for_ever != 0u ? NOR_L_PERM : NOR_L_SRL | NOR_L_SRP)) == 0u)
        return KW_ENOTSUP;
    r = nor_sr_read(dev, s);
    if (r != KW_OK)
        return r;
    nor_sr_learn(nor_data(dev), s);
    if ((s[1] & NOR_SR2_LOCK) != 0u)                    /* locked already: for ever only with the other bit */
        return for_ever == 0u || (s[0] & NOR_SR1_LOCK) != 0u ? KW_OK : KW_EPROT;
    if (slots_too == 0u) {
        r = nor_slots(dev, 0u);
        if (r != KW_OK)
            return r;
    }
    r = nor_start_range(dev, s);
    if (r != KW_OK)
        return r;
    for (i = 0u; i < 3u; i++) {
        m[i] = (uint8_t)~f->guard[i];
        if (i == 2u && f->units == NOR_U_WPS)
            m[i] |= NOR_SR3_WPS;
        v[i] = s[i] & m[i];
    }
    r = nor_sr_set(dev, m, v, 1u, 0u);
    if (r != KW_OK)
        return r;
    memset(m, 0, sizeof m);
    memset(v, 0, sizeof v);
    if ((f->seal & NOR_L_SRL) == 0u) {                  /* two bits: 1, 1 is for ever, so this one settles first */
        m[0] = NOR_SR1_LOCK;
        v[0] = for_ever != 0u ? NOR_SR1_LOCK : 0u;
        r = nor_sr_set(dev, m, v, 1u, v[0]);
        if (r != KW_OK)
            return r;
        m[0] = v[0] = 0u;
    }
    m[1] = v[1] = NOR_SR2_LOCK;
    return nor_sr_set(dev, m, v, 1u, (uint32_t)NOR_SR2_LOCK << 8);
}

static int nor_seal(nor_dev_t dev, uint32_t what, uint32_t key)
{
    const struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t n = what - KW_FLASH_SEAL_SEC(0u), slots_too = key == KW_FLASH_SEAL_KEY_SLOTS(what), op, bit;
    uint8_t m[3] = { 0u, 0u, 0u }, v;
    int r;

    if (what == 0u || (what > KW_FLASH_SEAL_BOTTOM && n > 15u) || (key != KW_FLASH_SEAL_KEY(what) && slots_too == 0u))
        return KW_EINVAL;
    if (what != KW_FLASH_SEAL_SR_POWER && ((nor_cfg(dev)->flags & SPI_NOR_F_PERM) == 0u ||
                                           (nor_cfg(dev)->flags & SPI_NOR_F_RO) != 0u || d->ambiguous != 0u))
        return KW_EPERM;
    if (what <= KW_FLASH_SEAL_SR_PERM)
        return nor_seal_sr(dev, what == KW_FLASH_SEAL_SR_PERM, slots_too);
    if (what == KW_FLASH_SEAL_BOTTOM) {
        if (!nor_rule_b(f))
            return KW_ENOTSUP;
        m[1] = NOR_CR_BOTTOM;
        return nor_sr_set(dev, m, m, 1u, (uint32_t)NOR_CR_BOTTOM << 8);
    }
    if (what == KW_FLASH_SEAL_UNITS) {
        if (f->units != NOR_U_DPB)
            return KW_ENOTSUP;
        op = 0x68u;
        bit = NOR_SCUR_UNITS;
    } else {
        if (n >= ((f->sec >> 2) & 3u))
            return KW_ENOTSUP;
        if ((f->sec & NOR_SEC_REGS) != 0u) {
            m[1] = (uint8_t)(1u << ((f->sec2 >> 4) + n));
            return nor_sr_set(dev, m, m, 1u, (uint32_t)m[1] << 8);
        }
        if (n != 0u)                                    /* the half of the factory */
            return KW_ENOTSUP;
        op = 0x2Fu;
        bit = NOR_SCUR_CUST;
    }
    r = nor_get(dev, NOR_OP_RDSCUR, &v, 1u);
    if (r != KW_OK || (v & bit) != 0u)
        return r;
    if (what == KW_FLASH_SEAL_UNITS && slots_too == 0u) {
        r = nor_slots(dev, 1u);
        if (r != KW_OK)
            return r;
    }
    r = nor_wren(dev);
    if (r == KW_OK)
        r = nor_cmd(dev, op);
    if (r == KW_OK)
        r = nor_wait(dev, f->t_w);
    if (r == KW_OK)
        r = nor_get(dev, NOR_OP_RDSCUR, &v, 1u);
    return r == KW_OK && (v & bit) == 0u ? KW_EIO : r;
}
#endif

/* ---- what is left to the user --------------------------------------------------------------------- */
static int nor_sreg(nor_dev_t dev, uint32_t reg, uint32_t mask_val, uint8_t *now)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint32_t i = (reg & 0xFFu) - 1u, mask = mask_val >> 8;
    uint8_t cr[2];
    int r = KW_OK, e;

    if (i > 2u || (reg & ~(0xFFu | KW_FLASH_SREG_VOLATILE)) != 0u || mask > 0xFFu || (mask_val & ~mask & 0xFFu) != 0u)
        return KW_EINVAL;
    if (f->prot == 0u || (i == 2u && (f->sr & NOR_R3_MASK) == 0u) ||
        ((reg & KW_FLASH_SREG_VOLATILE) != 0u && (f->prot & NOR_P_VOL) == 0u))
        return KW_ENOTSUP;
    if (mask != 0u) {
#if KW_CFG_SPI_NOR_READ_ONLY
        return KW_ENOTSUP;
#else
        uint8_t m[3] = { 0u, 0u, 0u }, v[3] = { 0u, 0u, 0u };

        if ((mask & f->guard[i]) != 0u)
            return KW_EPERM;
        m[i] = (uint8_t)mask;
        v[i] = (uint8_t)mask_val;
        r = nor_sr_set(dev, m, v, (reg & KW_FLASH_SREG_VOLATILE) == 0u, 0u);
#endif
    }
    if (i == 0u) {
        e = nor_get(dev, NOR_OP_RDSR, now, 1u);
    } else if (nor_is_mx(f)) {
        e = nor_get(dev, NOR_OP_RDSR3, cr, 2u);
        *now = cr[i - 1u];
    } else {
        e = nor_get(dev, i == 1u ? NOR_OP_RDSR2 : NOR_OP_RDSR3, now, 1u);
    }
    return r != KW_OK ? r : e;
}

/* Opcodes that kw_flash_cmd() never sends, listed by the board or not: on some maker's chip they change a mode, a volatile
 * protection or a bit that can be set once, or go around nor_sr_set(), around the unlocking of a security register (42h, 44h) or
 * around KW_FLASH_CMD_WREN (06h), or erase the whole chip without an address that could be checked (60h, C7h). */
static const uint8_t nor_never[] = {
    0x01, 0x06, 0x11, 0x2C, 0x2F, 0x31, 0x35, 0x38, 0x42, 0x44, 0x50, 0x60, 0x66, 0x68, 0x77, 0x99, 0xB1, 0xB7, 0xB9, 0xC0, 0xC7,
};

static int nor_user_cmd(nor_dev_t dev, const struct kw_flash_cmd *user)
{
    const struct spi_nor_cfg *cfg = nor_cfg(dev);
    const struct kw_flash_cmd c = *user;                /* what is checked is what is sent */
    const uint8_t *row = nor_changes(c.opcode);
    uint32_t i, ok = 0u, wren = c.flags & KW_FLASH_CMD_WREN, check = c.flags & KW_SPI_MEM_CHECK, size = nor_data(dev)->size;
    uint32_t cmd = NOR_CMD(c.opcode, c.addr_len, c.dummy, c.flags & (KW_SPI_MEM_LINES | KW_SPI_MEM_OUT));
    /* May it change something? Also without the flag: an earlier command may have left a write enable in the chip. */
    uint32_t writes = row != NULL || wren != 0u || c.len == 0u || (c.flags & KW_SPI_MEM_OUT) != 0u;
    int r;

    if (nor_data(dev)->fam->prot == 0u)
        return KW_ENOTSUP;
    for (i = 0u; i < 32u; i += 8u)
        ok |= c.opcode != 0u && (cfg->user_ops >> i & 0xFFu) == c.opcode;
    for (i = 0u; i < sizeof nor_never; i++)
        if (nor_never[i] == c.opcode)
            ok = 0u;
    if (ok == 0u || ((row != NULL || wren != 0u) && (KW_CFG_SPI_NOR_READ_ONLY || nor_fixed(dev) != 0u)))
        return KW_EPERM;
    if (writes != 0u) {
        cmd |= NOR_UNIT(NOR_USER);
        if (!KW_GUARD_CHECK(LATCH, !kw_guard_latched()))
            return KW_EGUARD;
        /* An opcode that nobody knows takes its address on one line, as the known ones do that change something. */
        if (!KW_GUARD_CHECK(NOR_L2, (row == NULL || c.addr_len == row[1]) && (c.flags & NOR_LINES) == (row != NULL ? row[2] : 0u)))
            return KW_EINVAL;
    }
    if (c.addr_len > 4u || (c.len != 0u && check == 0u && !kw_span_mem(c.data, c.len)))
        return KW_EINVAL;
    if (c.len != 0u && check == 0u && (c.flags & KW_SPI_MEM_OUT) == 0u && !KW_GUARD_CHECK(MEM_M1, kw_guard_dest(c.data, c.len)))
        return KW_EINVAL;
    /* A chip ignores the address bits that it does not need: behind its end lies its start. */
    if (!KW_GUARD_CHECK(NOR_L2, c.addr_len == 0u || (c.addr < size && kw_span_ok(c.addr, c.len, size))))
        return KW_EINVAL;
    /* What else than a read the command does is not known: at most to the 64 KiB blocks that hold its bytes. */
    if (c.addr_len != 0u && writes != 0u &&
        kw_guard_write(dev, 0u, c.addr & ~0xFFFFu, ((c.addr & 0xFFFFu) + (c.len != 0u ? c.len : 1u) + 0xFFFFu) & ~0xFFFFu) != KW_OK)
        return KW_EPERM;
    /* Asked before the write enable, which would stay behind when the controller refuses the command. */
    r = nor_addr_io(dev, cmd | NOR_CHECK, c.addr, c.data, c.len);
    if (r != KW_OK || check != 0u)
        return r;
    /* Whatever it is, it may have set the chip to work: also without the flag, behind a write enable that an earlier command
     * has not used up. The next operation looks once. */
    nor_data(dev)->state |= NOR_ST_BUSY;
    if (wren != 0u)
        r = nor_wren(dev);
    if (r == KW_OK)
        r = nor_addr_io(dev, cmd, c.addr, c.data, c.len);
    return r == KW_OK && wren != 0u ? nor_wait(dev, nor_data(dev)->fam->t_64k * 100u) : r;
}

/* ---- the operations of the class ------------------------------------------------------------------ */
/* One frame around all of them. */
static int nor_op(nor_dev_t dev, uint32_t kind, uint32_t a, void *p, uint32_t b)
{
    struct spi_nor_data *d = nor_data(dev);
    uint32_t held = 0u, open = 0u, size = d->size;
    int r = kw_dev_is_ready(dev) ? nor_ask(dev, kind, a, p, b) : KW_ENODEV;

    if (r == KW_OK)
        r = nor_enter(dev, &held);
    if (r == KW_OK && (kind >= OP_SREG || d->size != size))
        r = nor_ask(dev, kind, a, p, b);                /* a resume meanwhile may have found another chip */
    if (held != 0u && kind >= OP_SEC_WRITE)
        open = kw_atomic_get(&d->sec_open);
    if (held != 0u)
        d->sec_now = (uint8_t)open;
    if (kw_atomic_get(&d->sec_open) != 0u)
        kw_atomic_set(&d->sec_open, 0u);                /* used up, whatever comes of this call */
    if (r == KW_OK) {
        switch (kind) {
        case OP_READ:       r = nor_read(dev, a, p, b); break;
        case OP_PROTECTION: r = nor_protection(dev, p); break;
        case OP_UID:        r = nor_uid(dev, p, b); break;
        case OP_SEC_READ:   r = nor_sec_do(dev, SEC_READ, a, p, b, 0u, &held); break;
        case OP_SREG:       r = nor_sreg(dev, a, b, p); break;
        case OP_CMD:        r = nor_user_cmd(dev, p); break;
#if !KW_CFG_SPI_NOR_READ_ONLY
        case OP_PROTECT:    r = nor_protect(dev, p, a); break;
        case OP_SEAL:       r = nor_seal(dev, a, b); break;
        case OP_WRITE:      r = nor_write(dev, a, p, b, &held); break;
        case OP_ERASE:      r = nor_erase(dev, a, b, &held); break;
        case OP_SEC_UNLOCK: r = nor_sec_unlock(dev, a, b); break;
        case OP_SEC_WRITE:  r = nor_sec_do(dev, SEC_WRITE, a, p, b, open, &held); break;
        case OP_SEC_ERASE:  r = nor_sec_do(dev, SEC_ERASE, a, NULL, b, open, &held); break;
#endif
        default:            r = KW_ENOTSUP; break;
        }
    }
    if (held != 0u) {
        d->sec_now = 0u;
        kw_spi_unlock(nor_cfg(dev)->bus);
    }
    return r;
}

static int spi_nor_read(nor_dev_t dev, uint32_t off, void *buf, uint32_t len) { return nor_op(dev, OP_READ, off, buf, len); }
static int spi_nor_protection(nor_dev_t dev, struct kw_flash_prot *p) { return nor_op(dev, OP_PROTECTION, 0u, p, 0u); }
static int spi_nor_uid(nor_dev_t dev, uint8_t *buf, uint32_t len) { return nor_op(dev, OP_UID, 0u, buf, len); }
static int spi_nor_sec_read(nor_dev_t dev, uint32_t off, void *buf, uint32_t len)
{
    return nor_op(dev, OP_SEC_READ, off, buf, len);
}
static int spi_nor_sreg(nor_dev_t dev, uint32_t reg, uint32_t mask_val, uint8_t *now)
{
    return nor_op(dev, OP_SREG, reg, now, mask_val);
}
static int spi_nor_cmd(nor_dev_t dev, const struct kw_flash_cmd *c) { return nor_op(dev, OP_CMD, 0u, (void *)(uintptr_t)c, 0u); }
#if !KW_CFG_SPI_NOR_READ_ONLY
static int spi_nor_protect(nor_dev_t dev, struct kw_flash_range *r, uint32_t how) { return nor_op(dev, OP_PROTECT, how, r, 0u); }
static int spi_nor_seal(nor_dev_t dev, uint32_t what, uint32_t key) { return nor_op(dev, OP_SEAL, what, NULL, key); }
static int spi_nor_write(nor_dev_t dev, uint32_t off, const void *buf, uint32_t len)
{
    return nor_op(dev, OP_WRITE, off, (void *)(uintptr_t)buf, len);
}
static int spi_nor_erase(nor_dev_t dev, uint32_t off, uint32_t len) { return nor_op(dev, OP_ERASE, off, NULL, len); }
static int spi_nor_sec_write(nor_dev_t dev, uint32_t off, const void *buf, uint32_t len)
{
    return nor_op(dev, OP_SEC_WRITE, off, (void *)(uintptr_t)buf, len);
}
static int spi_nor_sec_erase(nor_dev_t dev, uint32_t off, uint32_t len) { return nor_op(dev, OP_SEC_ERASE, off, NULL, len); }
static int spi_nor_sec_unlock(nor_dev_t dev, uint32_t reg, uint32_t key) { return nor_op(dev, OP_SEC_UNLOCK, reg, NULL, key); }
#endif

/* A resume makes the description of the chip anew under the lock of the bus: who only reads it takes the lock, too, but sends
 * nothing and does not wait for an erase. */
static int nor_snapshot_lock(nor_dev_t dev)
{
    const struct kw_device *bus = nor_cfg(dev)->bus;
    int r;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    r = kw_spi_lock(bus);
    if (r == KW_OK && !kw_dev_is_ready(dev)) {
        kw_spi_unlock(bus);
        return KW_ENODEV;
    }
    return r;
}

static int spi_nor_geometry(nor_dev_t dev, struct kw_storage_geometry *g)
{
    int r = nor_snapshot_lock(dev);

    if (r != KW_OK)
        return r;
    g->unit = 1u;
    g->count = nor_data(dev)->size;
    g->erase_units = NOR_SECTOR;
    g->flags = KW_STORAGE_F_AND_WRITE;
    if (KW_CFG_SPI_NOR_READ_ONLY || nor_fixed(dev) != 0u)
        g->flags |= KW_STORAGE_F_READ_ONLY;
    kw_spi_unlock(nor_cfg(dev)->bus);
    return KW_OK;
}

static uint32_t nor_caps(const struct spi_nor_data *d)
{
    const struct spi_nor_family *f = d->fam;
    uint32_t doubt = (d->state & NOR_ST_SIZE) != 0u ? KW_FLASH_CAP_SIZE_DOUBT : 0u;
    uint32_t c = KW_FLASH_CAP_ERASE_32K | KW_FLASH_CAP_ERASE_64K | KW_FLASH_CAP_PROT | doubt;

    if (d->part == 0u)
        return KW_FLASH_CAP_UNKNOWN | doubt;
    if (d->erase_min == NOR_PAGE)
        c |= KW_FLASH_CAP_ERASE_PAGE;
    if ((f->sr & NOR_QE_MASK) != 0u)
        c |= KW_FLASH_CAP_QUAD;
    if ((f->prot & NOR_P_VOL) != 0u)
        c |= KW_FLASH_CAP_PROT_VOLATILE;
    if ((f->prot & NOR_P_B) != 0u)
        c |= KW_FLASH_CAP_BOTTOM_ONEWAY;
    if ((f->prot & (NOR_P_FAIL2 | NOR_P_FAILB)) != 0u)
        c |= KW_FLASH_CAP_FAIL_BITS;
    if (f->units != 0u)
        c |= f->units == NOR_U_DPB ? KW_FLASH_CAP_UNITS | KW_FLASH_CAP_UNITS_ONEWAY : KW_FLASH_CAP_UNITS;
    if (f->sec != 0u)
        c |= (f->sec & NOR_SEC_REGS) != 0u ? KW_FLASH_CAP_SEC | KW_FLASH_CAP_SEC_ERASE : KW_FLASH_CAP_SEC;
    if (f->seal != 0u)
        c |= KW_FLASH_CAP_SEAL_POWER;
    if ((f->seal & NOR_L_PERM) != 0u && d->ambiguous == 0u)
        c |= KW_FLASH_CAP_SEAL_PERM;
    return d->ambiguous != 0u ? c | KW_FLASH_CAP_AMBIGUOUS : c;
}

static int spi_nor_info(nor_dev_t dev, struct kw_flash_info *fi)
{
    const struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f;
    int r = nor_snapshot_lock(dev);

    if (r != KW_OK)
        return r;
    f = d->fam;
    memset(fi, 0, sizeof *fi);
    fi->size = d->size;
    fi->caps = nor_caps(d);
    memcpy(fi->id, d->id, sizeof fi->id);
    fi->part = d->part;
    fi->lines_rd = nor_read_lines[d->rd];
    fi->lines_wr = d->wr != 0u ? 4u : 1u;
    fi->sec_count = (f->sec >> 2) & 3u;
    fi->uid_len = (uint8_t)((f->misc & 3u) * 8u);
    fi->sec_size = f->sec != 0u ? (uint16_t)(1u << (f->sec >> 4)) : 0u;
    fi->erase_min = d->erase_min;
    fi->ms_erase_4k = (uint16_t)nor_ms_4k(dev);
    fi->ms_erase_64k = f->t_64k != 0u ? (uint16_t)(f->t_64k * 100u) : fi->ms_erase_4k;
    kw_spi_unlock(nor_cfg(dev)->bus);
    return KW_OK;
}

/* ---- start ---------------------------------------------------------------------------------------- */
#define START_HZ    33000000u               /* what every chip takes: until its entry is known */
#define MHZ         1000000u

static int nor_can(nor_dev_t dev, uint32_t cmd)
{
    return nor_addr_io(dev, cmd | NOR_CHECK, 0u, NULL, 1u) == KW_OK;
}

/* Chooses the read and the program command and the clock: what the board has wired, the chip has enabled and the
 * controller can make, if it is faster than one line. One configuration serves all commands. */
static void nor_choose(nor_dev_t dev)
{
    const struct spi_nor_cfg *cfg = nor_cfg(dev);
    struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t hz1 = cfg->max_hz, hz4 = f->mhz4 * MHZ, quad, i, lines;

    d->wr = 0u;
    d->rd = RD_PLAIN;
    if (d->part != 0u || (cfg->flags & SPI_NOR_F_FAST_READ) != 0u)
        d->rd = RD_FAST;
    if (d->part != 0u && hz1 > f->mhz * MHZ)
        hz1 = f->mhz * MHZ;
    d->spi.hz = hz1;
    if (d->part == 0u)
        return;
    if (hz4 > hz1)
        hz4 = hz1;
    quad = nor_is_mx(f) ? d->st[0] & NOR_SR1_QE_MX : d->st[1] & NOR_SR2_QE;
    for (i = RD_QUAD_ADDR; i > RD_FAST; i--) {
        lines = nor_read_lines[i];
        if (cfg->rx_width < lines || (lines == 4u && quad == 0u) || hz4 * lines <= hz1)
            continue;
        if (i == RD_QUAD_ADDR && (cfg->tx_width != 4u || ((f->sr & NOR_DC_SR2) != 0u && (d->st[1] & 0x10u) != 0u) ||
                                  ((f->sr & NOR_DC_SR3) != 0u && (d->st[2] & 0x01u) != 0u)))
            continue;
        d->spi.hz = hz4;
        if (nor_can(dev, nor_reads[i])) {
            d->rd = (uint8_t)i;
            break;
        }
        d->spi.hz = hz1;
    }
#if !KW_CFG_SPI_NOR_READ_ONLY
    i = (f->misc & NOR_M_PP38) != 0u ? 2u : 1u;
    if (d->rd >= RD_QUAD && cfg->tx_width == 4u && nor_can(dev, nor_writes[i] | NOR_OUT))
        d->wr = (uint8_t)i;
#endif
}

#if KW_CFG_SPI_NOR_SFDP
static uint32_t nor_le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* The table of parameters of the chip (JEDEC JESD216): the size, and for a chip without an entry the 4 KiB erase command.
 * *size stays 0 if there is no such table. */
static int nor_sfdp(nor_dev_t dev, uint32_t *size)
{
    const uint32_t cmd = NOR_CMD(0x5Au, 3u, 8u, 0u);
    struct spi_nor_data *d = nor_data(dev);
    uint8_t h[16];
    uint32_t v;
    int r = nor_addr_io(dev, cmd, 0u, h, sizeof h);

    /* Header, and the pointer to the first table, which has at least 9 words. */
    if (r != KW_OK || nor_le32(h) != 0x50444653u || h[8] != 0u || h[11] < 9u)
        return r;
    v = nor_le32(&h[12]) & 0xFFFFFFu;
    if (!kw_span_ok(v, 8u, SPI_NOR_MAX_SIZE))
        return KW_OK;
    r = nor_addr_io(dev, cmd, v, h, 8u);
    if (r != KW_OK)
        return r;
    v = nor_le32(&h[4]);
    *size = (v & 0x80000000u) != 0u ? 0xFFFFFFFFu : v / 8u + 1u;            /* highest bit number, or a power of two */
    if (d->part == 0u)                                  /* no other opcode is taken for one that erases 4 KiB */
        d->op_4k = (h[0] & 3u) == 1u && (h[1] == NOR_OP_SE4K || h[1] == 0xD7u) ? h[1] : 0u;
    return KW_OK;
}
#endif

/* 1: a chip with 3 address bytes can have this size. */
static uint32_t nor_plausible(uint32_t size) { return size >= 0x10000u && size <= SPI_NOR_MAX_SIZE && (size & (size - 1u)) == 0u; }

/* The size of the chip, from two sources: the capacity code of its ID (Macronix counts from 30h on its 1.8 V parts) and its own
 * table. One that is silent is no contradiction. If they differ the smaller size is taken, and nothing is written. The node is
 * asked last: it must not say more than the chip has, and counts alone only if neither source says anything. */
static int nor_find_size(nor_dev_t dev)
{
    struct spi_nor_data *d = nor_data(dev);
    uint32_t code = d->id[2], want = nor_cfg(dev)->size, size, most, told = 0u;
    int r = KW_OK;

    if (d->id[0] == 0xC2u && code >= 0x30u)
        code -= 0x20u;
    size = code > 0x18u && code <= 0x22u ? 0xFFFFFFFFu : nor_size(code);
#if KW_CFG_SPI_NOR_SFDP
    r = nor_sfdp(dev, &told);
#endif
    if (r != KW_OK)
        return r;
    if (size == 0u)
        size = told;
    most = size;
    if (!KW_GUARD_CHECK(NOR_L1, told == 0u || told == size)) {
        d->state |= NOR_ST_SIZE;
        if (nor_plausible(told) != 0u && told < size)
            size = told;
        else if (nor_plausible(told) != 0u)
            most = told;
    }
    if (size > SPI_NOR_MAX_SIZE)
        return KW_ENOTSUP;
    if (size == 0u)
        size = most = want;
    if (nor_plausible(size) == 0u || most < want)
        return KW_EINVAL;
    d->size = size;
    kw_seal_set(&d->top, size);
    return KW_OK;
}

/* A known chip that is idle: ends whatever volatile state an earlier program has left (protection, dummy clocks, page size,
 * burst wrap, OTP mode). */
static int nor_renew(nor_dev_t dev)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    int r = nor_cmd(dev, NOR_OP_RSTEN);

    if (r == KW_OK)
        r = nor_cmd(dev, NOR_OP_RST);
    if (r != KW_OK)
        return r;
    nor_delay(dev, NOR_RESET_US);
    r = nor_wait(dev, f->t_w);
    return r == KW_OK && (f->sec & NOR_SEC_OTP) != 0u ? nor_cmd(dev, NOR_OP_EXSO) : r;
}

/* Behind nor_renew() the registers show their stored values. Everything that is ever written into them is made from this copy. */
static int nor_known(nor_dev_t dev)
{
    struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    int r = nor_sr_read(dev, d->st);

    if (r != KW_OK)
        return r;
    if ((f->misc & NOR_M_PAGE) != 0u && !((f->misc & NOR_M_DP) != 0u && (d->st[2] & 0x80u) != 0u))
        d->erase_min = NOR_PAGE;
#if !KW_CFG_SPI_NOR_READ_ONLY
    if (nor_cfg(dev)->rx_width == 4u && (f->sr & NOR_QE_MASK) != NOR_QE_NONE) {
        /* Once in the life of the chip: the bit is stored. If it does not set, fewer lines are used. */
        uint32_t i = nor_is_mx(f) ? 0u : 1u;
        uint8_t m[3] = { 0u, 0u, 0u };

        m[i] = i == 0u ? NOR_SR1_QE_MX : NOR_SR2_QE;
        (void)nor_sr_set(dev, m, m, 1u, (uint32_t)m[0] | (uint32_t)m[1] << 8);
        r = nor_ready(dev);
    }
#endif
    return r;
}

static int nor_start(nor_dev_t dev)
{
    const struct spi_nor_cfg *cfg = nor_cfg(dev);
    struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_part *p;
    static const struct spi_nor_family unknown;
    uint8_t ones = 0xFFu;
    int r;

    d->spi = (struct kw_spi_config){ .hz = cfg->max_hz < START_HZ ? cfg->max_hz : START_HZ, .mode = KW_SPI_MODE_0,
                                     .bits = 8u, .cs = cfg->cs };
#if !KW_CFG_SPI_NOR_READ_ONLY
    if (d->begun != d->ended)                           /* nobody saw the end of an erase: the suspend gave up */
        nor_erase_ended(dev, KW_EIO);
#endif
    d->state = NOR_ST_READY;
    d->unsure = d->asked[0] = d->asked[1] = 0u;
    d->fam = &unknown;
    d->part = 0u;
    d->ambiguous = 0u;
    d->erase_min = NOR_SECTOR;
    d->op_4k = NOR_OP_SE4K;
    kw_atomic_set(&d->sec_open, 0u);
    d->sec_now = 0u;
    kw_seal_set(&d->top, SPI_NOR_MAX_SIZE);             /* until the size is known: what 3 address bytes reach */
    /* Two bytes of ones end a continuous read that other software may have left; they are no command otherwise. */
    r = nor_io(dev, NOR_CMD(0xFFu, 0u, 0u, KW_SPI_MEM_OUT), &ones, 1u);
    if (r == KW_OK)
        r = nor_detect(dev, d->id, 10u * cfg->erase_ms);
    if (r != KW_OK)
        return r;
    p = spi_nor_find_part(d->id, cfg->part);
    if (cfg->part != 0u && (p == NULL || memcmp(p->id, d->id, sizeof d->id) != 0))
        return KW_ENODEV;
    if (p != NULL) {
        d->fam = spi_nor_family_of(p);
        d->part = p->part;
        d->ambiguous = cfg->part == 0u && (p->flags & NOR_PF_SHARED_ID) != 0u;
    }
    if (p != NULL)
        r = nor_renew(dev);
    if (r == KW_OK)
        r = nor_find_size(dev);
    if (r == KW_OK && p != NULL)
        r = nor_known(dev);
    if (r != KW_OK)
        return r;
    nor_choose(dev);
#if !KW_CFG_SPI_NOR_READ_ONLY
    if (cfg->n_protect != 0u && (d->state & NOR_ST_SIZE) == 0u) {       /* else nothing is written, and no range is known */
        struct kw_flash_range q;

        if (cfg->n_protect != 2u)
            return KW_EINVAL;
        q.off = cfg->protect[0];
        q.len = cfg->protect[1];
        r = nor_protect(dev, &q, KW_FLASH_PROT_VOLATILE);
        if (r == KW_ENOTSUP)                            /* this chip knows only the stored form */
            r = nor_protect(dev, &q, KW_FLASH_PROT_STORED);
    }
#endif
    return r;
}

/* Start of a chip, for probe and resume: finds out what it is, resets it, enables four lines if the board has them, chooses
 * the commands and applies kw,protect-at-start. A chip whose ID and table (SFDP) tell different sizes starts with the smaller
 * one and is not written: NOR_ST_SIZE. Can be repeated.
 *   KW_OK
 *   KW_ENODEV    no chip answers (the driver core takes that for "not fitted"), or the node names a part with another ID
 *   KW_ETIMEOUT  a chip answers but stays busy for 10 x kw,erase-timeout-ms
 *   KW_ENOTSUP   the chip is larger than 16 MiB, or kw,protect-at-start on a chip without protection
 *   KW_EINVAL    nothing tells the size, or something that no such chip has, the chip is smaller than the node says, or a
 *                malformed kw,protect-at-start
 *   KW_EIO       two reads of the status registers differ, or the protection did not set
 *   KW_ERANGE, KW_EPERM, KW_EPROT   kw,protect-at-start cannot be set: kw_flash_protect()
 *   other        an error of the bus controller, unchanged
 *   KW_EGUARD    not the driver core calls: a chip in use, which may be erasing, would be reset. Nothing was sent
 * Thread or boot. */
static int spi_nor_hw_init(const struct kw_device *dev)
{
    int r = kw_spi_flash_life(dev, KW_SPI_LIFE_START);
    const struct kw_device *bus = nor_cfg(dev)->bus;

    if (r == KW_OK)
        r = kw_spi_lock(bus);
    if (r != KW_OK)
        return r;
    r = nor_start(dev);
    kw_spi_unlock(bus);
    return r;
}

/* Waits for the piece that runs: by taking the bus, and for an erase until the chip is ready. The next piece finds a device that
 * is not ready. A chip that does not come to an end, or that cannot be asked, does not keep the system from sleeping. */
static int spi_nor_suspend(const struct kw_device *dev)
{
    int r = kw_spi_flash_life(dev, KW_SPI_LIFE_STOP);
    const struct kw_device *bus = nor_cfg(dev)->bus;
#if !KW_CFG_SPI_NOR_READ_ONLY
    uint32_t waited = 0u, busy;
#endif

    if (r != KW_OK)
        return r;
    for (;;) {
        r = kw_spi_bus_lock(bus);
        if (r != KW_OK)
            return r;
#if !KW_CFG_SPI_NOR_READ_ONLY
        if ((nor_data(dev)->state & NOR_ST_ERASE) != 0u && nor_erase_look(dev, &busy) == KW_OK && busy != 0u &&
            waited < nor_patience(dev) * 1000u) {
            kw_spi_bus_unlock(bus);
            waited += nor_pause(dev, NOR_TICK_US);
            continue;
        }
#endif
        kw_spi_bus_unlock(bus);
        return KW_OK;
    }
}

static void spi_nor_remove(const struct kw_device *dev) { (void)spi_nor_suspend(dev); }

const struct kw_flash_ops spi_nor_api = {
    .read = spi_nor_read, .geometry = spi_nor_geometry, .info = spi_nor_info,
    .protection = spi_nor_protection, .sreg = spi_nor_sreg, .sec_read = spi_nor_sec_read, .uid = spi_nor_uid, .cmd = spi_nor_cmd,
#if !KW_CFG_SPI_NOR_READ_ONLY
    .write = spi_nor_write, .erase = spi_nor_erase, .protect = spi_nor_protect, .seal = spi_nor_seal,
    .sec_write = spi_nor_sec_write, .sec_erase = spi_nor_sec_erase, .sec_unlock = spi_nor_sec_unlock,
#endif
};

const struct kw_driver kw_drv_spi_nor = {
    .probe = spi_nor_hw_init, .remove = spi_nor_remove, .suspend = spi_nor_suspend, .resume = spi_nor_hw_init, .api = &spi_nor_api,
};
