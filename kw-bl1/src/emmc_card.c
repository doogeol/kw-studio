/* kw-bl1: the eMMC device: identification, choice of the boot area, read and write of one block. Everything that
 * depends on the controller is behind the host_*() functions. One data line, single blocks, polling. */
#include "bl1.h"
#include "emmc_host.h"

static uint8_t sector, area_now;

/* An identification that ends half way. The image that starts now comes from another medium or the stream, nobody calls
 * emmc_done(), and the device has to be idle at the jump all the same (contract 7): so CMD0 goes out here. */
static int give_up(void)
{
    emmc_done();
    return -1;
}

int emmc_init(void)
{
    uint32_t r, n;

    area_now = 0;
    if (host_init())
        return -1;
    bl1_delay_ms(KW_CHIP_EMMC_POWER_MS);                /* >= 74 clocks at 400 kHz; the supply, if BL1 is the first to use it */
    host_cmd(HC_CMD0_INIT, 0, 0);                       /* whatever DAT0 shows: legal in every state */
    for (n = 0; ; n++) {
        if (n == 1000)
            return give_up();                           /* not ready after about 1 s */
        if (!host_cmd(HC_CMD1, 0x40FF8080u, &r)) {
            if (r & 0x80000000u)
                break;
        } else {
            if (n >= 50)
                return give_up();                       /* silent: no device */
            host_cmd(HC_CMD0_INIT, 0, 0);               /* it may have missed CMD0 while its supply was rising */
        }
        bl1_delay_ms(1);
    }
    sector = (uint8_t)((r >> 30) & 1u);
    if (host_cmd(HC_CMD2, 0, 0) || host_cmd(HC_CMD3, 1u << 16, &r) || host_cmd(HC_CMD7, 1u << 16, &r) ||
        host_clock(KW_CHIP_EMMC_DIV_XFER))
        return give_up();
    return 0;
}

static int sw(uint32_t arg)
{
    uint32_t r;

    if (host_cmd(HC_CMD6, arg, &r) || host_cmd(HC_CMD13, 1u << 16, &r))
        return -1;
    return (r & 0x1F80u) == 0x0900u ? 0 : -1;           /* tran, READY_FOR_DATA, no SWITCH_ERROR */
}

static int emmc_area(uint32_t area)
{
    if (area == area_now)
        return 0;
    area_now = 0xFF;
    if (sw(0x02B30700u) || (area && sw(0x01B30000u | area << 8)))
        return -1;
    area_now = (uint8_t)area;
    return 0;
}

int emmc_read(uint32_t area, uint32_t lba, uint8_t *dst)
{
    uint32_t r, t;

    for (t = 0; t < 2; t++) {
        if (!(KW_BL1_EMMC == KW_MEDIUM_EMMC_BOOT && emmc_area(area)) &&
            !host_cmd(HC_CMD17, sector ? lba : lba << 9, &r) && !host_read512(dst))
            return 0;
        if (emmc_init())                                /* the one recovery, for every error: again from the controller reset */
            break;
    }
    return -1;
}

void emmc_done(void)
{
    host_cmd(HC_CMD0, 0, 0);
}

int emmc_write(uint32_t area, uint32_t lba, const uint8_t *src)
{
    uint32_t r, cmd = HC_CMD24;

    if (!(KW_BL1_EMMC == KW_MEDIUM_EMMC_BOOT && emmc_area(area))) {
        if (KW_BL1_EMMC_RELIABLE && !host_cmd(HC_CMD23, 0x80000001u, &r))
            cmd = HC_CMD25;                             /* reliable write of one sector: old or new after a power cut */
        if (!host_cmd(cmd, sector ? lba : lba << 9, &r) && !host_write512(src) &&
            !host_cmd(HC_CMD13, 1u << 16, &r) && (r & 0xFDF81E00u) == 0x0800u)
            return 0;                                   /* no error bit, state tran */
    }
    emmc_init();                                        /* a refused block can leave the device in the receive state: */
    return -1;                                          /* start it again; the write is not repeated (no trial then) */
}
