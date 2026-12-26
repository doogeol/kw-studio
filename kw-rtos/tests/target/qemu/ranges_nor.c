/* The range checks of driver spi_nor as 32-bit code, against the same questions in 64 bits: the host runs them with more judges
 * (tests/drivers/flash/test_flash_guard.c). The bus is not there: whoever sends a command here has lost, but for the read of a
 * request that is right. Without a kernel, from main(). */
#include <string.h>
#include "../../harness/kw_sweep.h"
#include "../kernel/test_image.h"
#include <kw/drivers/spi.h>

/* The runner reads these. */
KW_USED volatile uint32_t failed_at, pairs, refused, done;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

static struct kw_spi_mem_op sent;
static uint32_t commands;
static int send(const struct kw_device *owner, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    (void)owner; (void)cfg;
    sent = *op;
    commands++;
    if ((op->flags & (KW_SPI_MEM_OUT | KW_SPI_MEM_CHECK)) == 0u && op->len <= 4u)
        memset(op->data, 0, op->len);           /* a register of the chip: the driver looks at what it has read */
    return KW_OK;
}
static int core_calls(const struct kw_device *flash, uint32_t what) { (void)flash; (void)what; return KW_OK; }
static int grant(const struct kw_device *bus) { (void)bus; return KW_OK; }
static void give(const struct kw_device *bus) { (void)bus; }

#define kw_spi_mem_owner  send
#define kw_spi_flash_life core_calls
#define kw_spi_lock       grant
#define kw_spi_unlock     give
#define kw_spi_bus_lock   grant
#define kw_spi_bus_unlock give
#include "../../../drivers/flash/spi_nor.c"

static struct spi_nor_data chip;
static const struct spi_nor_cfg cfg;
static struct kw_devstate state;
static const struct kw_device dev = { &spi_nor_api, &cfg, &chip, &state, &kw_drv_spi_nor };
static uint8_t data[4];

static void check_array(uint32_t size)
{
    static const struct { uint32_t cmd, touched; } erases[] = {
        { NOR_CMD(0x81, 3, 0, 0) | NOR_UNIT(8), 0x100 }, { NOR_CMD(0x20, 3, 0, 0) | NOR_UNIT(12), 0x1000 },
        { NOR_CMD(0xD8, 3, 0, 0) | NOR_UNIT(16), 0x10000 },
    };
    static struct kw_sweep_set offs, lens;
    uint32_t i, j, before;

    chip.size = size;
    kw_seal_set(&chip.top, size);
    kw_sweep_edges(&offs, size, 4096);
    kw_sweep_add(&offs, 0x01001000u);
    kw_sweep_add(&offs, 0xFFFFF000u);
    kw_sweep_edges(&lens, size, 4096);
    kw_sweep_add(&lens, 0xFFFFF000u);
    for (i = 0; i < offs.n; i++) {
        const uint32_t a = offs.v[i];

        for (j = 0; j < lens.n; j++, pairs++) {
            const uint32_t n = lens.v[j];
            const int in = n != 0u && kw_sweep_in(a, n, size), whole = a % 4096u == 0u && n % 4096u == 0u;
            /* data[] is no buffer of n bytes: nobody touches it, but it must not reach around the end of the addresses. */
            const int fits = n <= UINTPTR_MAX - (uintptr_t)data;

            before = commands;
            memset(&kw_guard_record, 0, sizeof kw_guard_record);    /* as after a reset: a trip would refuse the rest */
            MUST(nor_ask(&dev, OP_WRITE, a, data, n) == (in && fits ? KW_OK : KW_EINVAL));
            MUST(nor_ask(&dev, OP_ERASE, a, NULL, n) == (in && whole ? KW_OK : KW_EINVAL));
            MUST(kw_flash_read(&dev, a, data, n) == (in && fits ? KW_OK : KW_EINVAL) && commands == before + (in && fits));
            MUST(!(in && fits) || (sent.addr == a && sent.len == n));
            if (n == 0u)
                continue;
            before = commands;
            MUST(nor_addr_io(&dev, NOR_CMD(0x0B, 3, 8, 0), a, data, n) == (in ? KW_OK : KW_EGUARD) && commands == before + in);
            MUST(nor_issue(&dev, nor_writes[0], a, n) == (in && a % 256u + (uint64_t)n <= 256u ? KW_OK : KW_EGUARD));
            refused += !in;
        }
        for (j = 0; j < 3u; j++)
            MUST(nor_issue(&dev, erases[j].cmd, a, 0) ==
                 (kw_sweep_in(a, erases[j].touched, size) && a % erases[j].touched == 0u ? KW_OK : KW_EGUARD));
    }
}

static void check_registers(void)
{
    static const struct spi_nor_family three = { .sec = NOR_SEC(NOR_SEC_REGS, 3, 10), .sec2 = 0x31 };
    static struct kw_sweep_set offs, lens;
    uint32_t i, j, before;

    chip.fam = &three;
    kw_sweep_edges(&offs, 3072, 1024);
    kw_sweep_add(&offs, 0x40000000u);               /* the number of the register times 4 KiB leaves 32 bits: register 0 */
    kw_sweep_edges(&lens, 3072, 1024);
    for (i = 0; i < offs.n; i++)
        for (j = 0; j < lens.n; j++, pairs++) {
            const uint32_t off = offs.v[i], n = lens.v[j];
            const int in = n != 0u && kw_sweep_in(off, n, 3072), one = in && off % 1024u + n <= 1024u;

            before = commands;
            MUST(kw_flash_sec_read(&dev, off, data, n) == (in ? KW_OK : KW_EINVAL) && (commands != before) == in);
            before = commands;
            MUST(kw_flash_sec_write(&dev, off, data, n) == (in ? KW_EPERM : KW_EINVAL) && commands == before);
            MUST(nor_sec_ask(&dev, SEC_ERASE, off, n, 2) != KW_OK || (one && off == 1024u && n == 1024u));
            refused += !in;
        }
    chip.fam = NULL;
}

int main(void)
{
    static const struct spi_nor_family none;
    struct kw_guard_trip t;

    state.state = KW_DEV_READY;
    chip.erase_min = NOR_SECTOR;
    chip.state = NOR_ST_READY;
    chip.fam = &none;
    check_array(0x10000u);
    check_array(0x400000u);
    check_array(0x01000000u);
    MUST(nor_issue(&dev, nor_reads[0], 0x01000000u, 1) == KW_EGUARD);
    kw_guard_get(&t);
    MUST(t.trips != 0u && t.latched == 1u && kw_flash_write(&dev, 0, data, 4) == KW_EGUARD);
    memset(&kw_guard_record, 0, sizeof kw_guard_record);
    check_registers();
    kw_guard_get(&t);
    MUST(t.trips == 0u);
    done = 1;
    if (done)                                       /* always; the compiler does not know it */
        finish(0);
    kw_kernel_start();                              /* not reached: refers to the kernel */
    return 0;
}
