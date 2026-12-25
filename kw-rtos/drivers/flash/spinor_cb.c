/* SPI NOR flash behind the callbacks of the application (kw/spinor.h). It uses the kernel only, not the driver model. */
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

static void nor_addr_io(nor_dev_t n, uint32_t op, uint32_t addr, const void *tx, void *rx, uint32_t len)
{
    const uint8_t hdr[4] = { (uint8_t)op, (uint8_t)(addr >> 16), (uint8_t)(addr >> 8), (uint8_t)addr };

    nor_io(n, hdr, sizeof hdr, tx, rx, len);
}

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

/* ---- the block device ----------------------------------------------------------------------------- */
#define PROGRAM_MS  100u
#define ERASE_MS    3000u

/* Check before multiplying the block number or truncating an address to three bytes. */
static int nor_range(nor_dev_t n, uint32_t block, uint32_t off, uint32_t size)
{
    if (block >= n->dev.block_count || off > NOR_SECTOR || size > NOR_SECTOR - off)
        return KW_EINVAL;
    return nor_settle(n);
}

static int nor_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    nor_dev_t n = ctx;
    int r = nor_range(n, block, off, size);

    if (r == KW_OK)
        nor_addr_io(n, NOR_OP_READ, block * NOR_SECTOR + off, NULL, buf, size);
    return r;
}

static int nor_prog(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size)
{
    nor_dev_t n = ctx;
    const uint8_t *p = buf;
    uint32_t addr, len;
    int r = nor_range(n, block, off, size);

    if (r != KW_OK)
        return r;
    addr = block * NOR_SECTOR + off;

    while (size != 0u && r == KW_OK) {
        len = NOR_PAGE - (addr & (NOR_PAGE - 1u));          /* the address wraps at the end of a page */
        if (len > size)
            len = size;
        r = nor_wren(n);
        if (r != KW_OK)
            break;
        nor_addr_io(n, NOR_OP_PP, addr, p, NULL, len);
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
    int r = nor_range(n, block, 0u, NOR_SECTOR);

    if (r == KW_OK)
        r = nor_wren(n);
    if (r != KW_OK)
        return r;
    nor_addr_io(n, NOR_OP_SE4K, block * NOR_SECTOR, NULL, NULL, 0u);
    return nor_wait(n, ERASE_MS);
}

int kw_spinor_init(kw_spinor_t *nor, uint32_t size_bytes)
{
    if (nor == NULL || nor->select == NULL || nor->xfer == NULL)
        return KW_EINVAL;
    nor->state = NOR_ST_READY;
    if (nor_detect(nor, nor->id, 10u * ERASE_MS) != KW_OK)
        return KW_EIO;
    if (size_bytes == 0u)
        size_bytes = nor_size(nor->id[2]);                  /* 0 again: unknown, or beyond 3 address bytes */
    if (size_bytes > 0x1000000u || size_bytes < 4u * NOR_SECTOR || size_bytes % NOR_SECTOR != 0u)
        return KW_EINVAL;
    nor->size = size_bytes;
    nor->dev = (kw_blockdev_t){
        .read = nor_read, .prog = nor_prog, .erase = nor_erase, .sync = NULL, .ctx = nor,
        .read_size = 1u, .prog_size = 1u, .block_size = NOR_SECTOR, .block_count = size_bytes / NOR_SECTOR,
    };
    return KW_OK;
}
