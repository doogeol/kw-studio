/* SPI NOR flash behind the callbacks of the application (kw/spinor.h). It uses the kernel only, not the driver model.
 *
 * A chip ignores the address bits that it does not need: behind its end lies its start, and an erase there destroys what
 * nobody named. So every request passes two checks that share nothing (kw/guard.h): nor_span() looks at what the caller said,
 * in blocks; nor_issue() looks at the address on the wire, against the sealed size and the rules of the command. */
#include <kw/guard.h>
#include <kw/kw.h>
#include <kw/spinor.h>

typedef kw_spinor_t *nor_dev_t;
#define NOR_MAX_POLLS   4000000u    /* the only bound of a wait whose pauses the application makes */
#define NOR_TICK_US     (1000000u / KW_CFG_TICK_HZ)

/* ---- one chip-select cycle ------------------------------------------------------------------------ */
static void nor_io(nor_dev_t n, const uint8_t *hdr, uint32_t hdr_len, const void *tx, void *rx, uint32_t len)
{
    n->select(n->ctx, 1);
    n->xfer(n->ctx, hdr, NULL, hdr_len);
    if (len != 0u)
        n->xfer(n->ctx, tx, rx, len);
    n->select(n->ctx, 0);
}

static int nor_get(nor_dev_t n, uint32_t op, uint8_t *v, uint32_t len)
{
    uint8_t opcode = (uint8_t)op;

    nor_io(n, &opcode, 1u, NULL, v, len);
    return KW_OK;
}

static int nor_cmd(nor_dev_t n, uint32_t op) { return nor_get(n, op, NULL, 0u); }

/* Sleeps where the caller may block, else spins. kw_drv_sleep() is not here: it belongs to the driver model. */
static uint32_t nor_pause(nor_dev_t n, uint32_t us)
{
    kw_tick_t t0;
    uint32_t ticks;

    if (n->wait != NULL) {
        n->wait(n->ctx);
        return 0u;
    }
    if (((kw_cores_online() >> kw_core_id()) & 1u) != 0u) {
        t0 = kw_tick_get();
        if (kw_thread_sleep((us + NOR_TICK_US - 1u) / NOR_TICK_US + 1u) == KW_OK) {
            ticks = (uint32_t)(kw_tick_get() - t0);         /* fewer than asked for if somebody woke the thread */
            return ticks > 1u ? (ticks - 1u) * NOR_TICK_US : 0u;
        }
    }
    kw_busy_wait(us);
    return us;
}

#if KW_CFG_SPI_NOR_SOFT_RESET
static void nor_delay(nor_dev_t n, uint32_t us)
{
    (void)n;
    kw_busy_wait(us);
}
#endif

static uint8_t *nor_state(nor_dev_t n) { return &n->state; }

#include "spi_nor_cmd.h"

/* Called from two places each, and small only if they stay functions. */
#define NOR_SHARED __attribute__((noinline))

/* ---- the two checks of a request ------------------------------------------------------------------- */
#define NOR_ADDR_END    0x1000000u      /* 3 address bytes reach no further, whatever size is stored */

/* Issue check. What a command touches follows from its opcode: an erase clears a whole sector, though it carries no data. */
static int nor_issue(const kw_spinor_t *n, uint32_t op, uint32_t addr, uint32_t len)
{
    uint32_t touched = len, end = n->top.v < NOR_ADDR_END ? n->top.v : NOR_ADDR_END, site = KW_GUARD_SITE_SEAL;
    int form = len != 0u;

    if (op == NOR_OP_SE4K) {
        form = len == 0u && (addr & (NOR_SECTOR - 1u)) == 0u;
        touched = NOR_SECTOR;
    } else if (op == NOR_OP_PP) {
        form = form && len <= NOR_PAGE - (addr & (NOR_PAGE - 1u));
    } else {
        form = form && op == NOR_OP_READ;
    }
    if (KW_GUARD_CHECK(SEAL, kw_seal_ok(&n->top))) {
        if (KW_GUARD_CHECK(SPINOR_L4, form && kw_span_ok(addr, touched, end)))
            return KW_OK;
        site = KW_GUARD_SITE_SPINOR;
    }
    return kw_guard_trip(site, addr, touched);
}

/* Entry check, then the way from blocks to bytes. KW_OK and *addr; KW_EINVAL: no such block, or the piece leaves its block.
 * KW_EGUARD: the product or the sum wraps, or the piece leaves the chip. That cannot be behind the entry check; it is asked
 * here because a wrapped address looks like a good one to nor_issue(), and because a program of many pages must stop before
 * its first one. */
static NOR_SHARED int nor_span(const kw_spinor_t *n, uint32_t block, uint32_t off, uint32_t size, uint32_t *addr)
{
    if (!KW_GUARD_CHECK(SPINOR_L2, block < n->dev.block_count && kw_span_ok(off, size, NOR_SECTOR)))
        return KW_EINVAL;
    if (!KW_GUARD_CHECK(SPINOR_L4, kw_span_mul(block, NOR_SECTOR, addr) && kw_span_add(*addr, off, addr) &&
                                   (kw_span_ok(*addr, size, n->top.v) || !kw_seal_ok(&n->top))))    /* nor_issue() tells */
        return kw_guard_trip(KW_GUARD_SITE_SPINOR, block, size);
    return KW_OK;
}

/* THE ONLY SENDER of an address. It also enables the write in front of a program or an erase, behind the check: a chip whose
 * request was refused is not left with an open write enable. KW_EGUARD: nothing was sent. */
static NOR_SHARED int nor_addr_io(nor_dev_t n, uint32_t op, uint32_t addr, const void *tx, void *rx, uint32_t len)
{
    const uint8_t hdr[4] = { (uint8_t)op, (uint8_t)(addr >> 16), (uint8_t)(addr >> 8), (uint8_t)addr };
    int r = nor_issue(n, op, addr, len);

    if (r == KW_OK && op != NOR_OP_READ)
        r = nor_wren(n);
    if (r == KW_OK)
        nor_io(n, hdr, sizeof hdr, tx, rx, len);
    return r;
}

/* ---- the block device ----------------------------------------------------------------------------- */
#define PROGRAM_MS  100u
#define ERASE_MS    3000u

static int nor_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    nor_dev_t n = ctx;
    uint32_t addr;
    int r = KW_GUARD_CHECK(MEM_M1, kw_guard_dest(buf, size)) ? nor_span(n, block, off, size, &addr) : KW_EINVAL;

    if (r != KW_OK || size == 0u)
        return r;
    r = nor_settle(n);
    return r == KW_OK ? nor_addr_io(n, NOR_OP_READ, addr, NULL, buf, size) : r;
}

/* In front of a program and an erase: 0, or 1: a guard has tripped since the start, nothing is written any more. */
static int nor_locked(void) { return !KW_GUARD_CHECK(LATCH, !kw_guard_latched()); }

static int nor_prog(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size)
{
    nor_dev_t n = ctx;
    const uint8_t *p = buf;
    uint32_t addr, len;
    int r = nor_locked() ? KW_EGUARD : kw_span_mem(buf, size) ? nor_span(n, block, off, size, &addr) : KW_EINVAL;

    if (r != KW_OK || size == 0u)
        return r;
    r = nor_settle(n);
    while (size != 0u && r == KW_OK) {
        len = NOR_PAGE - (addr & (NOR_PAGE - 1u));          /* the address wraps at the end of a page */
        if (len > size)
            len = size;
        r = nor_addr_io(n, NOR_OP_PP, addr, p, NULL, len);
        if (r != KW_OK)
            break;
        r = nor_wait(n, PROGRAM_MS);
        addr += len;
        p += len;
        size -= len;
    }
    return r;
}

static int nor_erase(void *ctx, uint32_t block)
{
    nor_dev_t n = ctx;
    uint32_t addr;
    int r = nor_locked() ? KW_EGUARD : nor_span(n, block, 0u, NOR_SECTOR, &addr);

    if (r == KW_OK)
        r = nor_settle(n);
    if (r == KW_OK)
        r = nor_addr_io(n, NOR_OP_SE4K, addr, NULL, NULL, 0u);
    return r == KW_OK ? nor_wait(n, ERASE_MS) : r;
}

int kw_spinor_init(kw_spinor_t *nor, uint32_t size_bytes)
{
    uint32_t chip;

    if (nor == NULL || nor->select == NULL || nor->xfer == NULL)
        return KW_EINVAL;
    nor->state = NOR_ST_READY;
    if (nor_detect(nor, nor->id, 10u * ERASE_MS) != KW_OK)
        return KW_EIO;
    chip = nor_size(nor->id[2]);                            /* 0: unknown, or beyond 3 address bytes */
    if (size_bytes == 0u)
        size_bytes = chip;
    if (!KW_GUARD_CHECK(SPINOR_L1, chip == 0u || size_bytes <= chip))       /* the board says more than there is */
        return KW_EINVAL;
    if (size_bytes > 0x1000000u || size_bytes < 4u * NOR_SECTOR || size_bytes % NOR_SECTOR != 0u)
        return KW_EINVAL;
    nor->size = size_bytes;
    kw_seal_set(&nor->top, chip != 0u && chip < size_bytes ? chip : size_bytes);
    nor->dev = (kw_blockdev_t){
        .read = nor_read, .prog = nor_prog, .erase = nor_erase, .sync = NULL, .ctx = nor,
        .read_size = 1u, .prog_size = 1u, .block_size = NOR_SECTOR, .block_count = size_bytes / NOR_SECTOR,
    };
    return KW_OK;
}
