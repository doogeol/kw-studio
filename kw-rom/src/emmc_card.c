/* kw-rom: eMMC device: identification, choice of the area, read of single blocks. Commands 0, 1, 2, 3, 6, 7, 13 and 17
 * only, one data line, at most 400 kHz until CMD7 and at most 20 MHz after it (contract 3.1). There is one recovery
 * for every error: everything again from the controller reset. */
#include "rom.h"
#include "emmc_host.h"

static uint8_t sector, area_now;

/* An identification that ends half way. The image that starts now comes from another medium or the stream, nobody calls
 * emmc_done(), and the device has to be idle at the jump all the same (contract 7): so CMD0 goes out here. */
static int give_up(void)
{
    emmc_done();
    return -1;
}

static int identify(void)
{
    uint32_t r, n;

    area_now = 0;
    if (host_init())
        return -1;
    rom_delay_ms(KW_CHIP_EMMC_POWER_MS);                /* supply ramp of the device; >= 74 clocks at 400 kHz */
    if (host_cmd(HC_CMD0_INIT, 0, 0))                   /* sent whatever DAT0 shows: legal in every state */
        return -1;                                      /* no answer is due: the host is dead or DAT0 stays low */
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
        rom_delay_ms(1);
    }
    sector = (uint8_t)((r >> 30) & 1u);
    if (host_cmd(HC_CMD2, 0, 0) || host_cmd(HC_CMD3, 1u << 16, &r) || host_cmd(HC_CMD7, 1u << 16, &r) ||
        host_clock(KW_CHIP_EMMC_DIV_XFER))
        return give_up();
    return 0;
}

/* The answer to CMD1 is the only one without a CRC, and its bit 30 decides what every address means. "Sector" where it is
 * "byte" shows itself at the first block whose address is no multiple of 512: the device refuses it. "Byte" where it is
 * "sector" does not: the wrong blocks exist, and a confirmed image would count as unconfirmed. So "byte", which only devices
 * up to 2 GB say, is never believed at once: the second identification decides. */
int emmc_init(void)
{
    if (identify())
        return -1;
    return sector ? 0 : identify();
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
        if (!(KW_ROM_EMMC == KW_MEDIUM_EMMC_BOOT && emmc_area(area)) &&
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
