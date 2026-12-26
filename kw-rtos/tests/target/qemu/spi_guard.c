/* The chip select of a flash as 32-bit code on the real kernel: every way of the bus API is refused at the entry, a jump into the
 * controller trips the guard, also of a second thread in the middle of a command of the driver, and the driver itself works. The
 * host has the whole test (tests/drivers/spi/test_spi_guard.c). */
#include <string.h>
#include "../kernel/test_image.h"
#include "devicetree_generated.h"
#include <kw/drivers/flash.h>
#include <kw/drivers/spi.h>
#include <kw/guard.h>
#include "ramspi.h"

/* The runner reads these. */
KW_USED volatile uint32_t failed_at, refused, tripped, guests, done;

static kw_thread_t tmain, tguest;
static uint32_t smain[512] TEST_STACK, sguest[256] TEST_STACK;
static kw_sem_t come, gone;
static volatile int guest_entry, guest_jump;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

#define BUS   (&kw_dev_spi0)
#define DATA  ((struct ramspi_data *)kw_dev_spi0.data)
static const struct kw_spi_config to_flash = { .hz = 1000000u, .bits = 8, .cs = 0 }, to_device = { .hz = 1000000u, .bits = 8, .cs = 1 };
static const struct kw_spi_mem_op erase = { .opcode = 0x20, .addr_len = 3 };

static int jump(const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op) { return KW_API(BUS, struct kw_spi_ops)->mem(BUS, cfg, op); }
static uint32_t trips(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    MUST(t.trips == 0u || (t.site == KW_GUARD_SITE_SPI_CS && t.start == (uint32_t)(uintptr_t)BUS && t.count == 0u && t.latched == 1u));
    return t.trips;
}
static void after_reset(void) { kw_guard_record = (struct kw_guard_trip){ 0 }; }

static void flash_reads(void)
{
    uint8_t b[24];
    uint32_t i;

    MUST(kw_flash_read(&kw_dev_nor0, 0x12345u, b, sizeof b) == KW_OK);
    for (i = 0u; i < sizeof b; i++)
        MUST(b[i] == ramspi_byte(0x12345u + i));
}

static void guest(void *arg)
{
    (void)arg;
    for (;;) {
        (void)kw_sem_take(&come, KW_FOREVER);
        guest_entry = kw_spi_mem(BUS, &to_flash, &erase);
        guest_jump = jump(&to_flash, &erase);
        guests++;
        (void)kw_sem_give(&gone);
    }
}
static void let_the_guest_in(void)
{
    (void)kw_sem_give(&come);
    (void)kw_sem_take(&gone, KW_FOREVER);
}

static void main_thread(void *arg)
{
    static const uint8_t cmd[4] = { 0x20 };
    static const struct kw_spi_buf buf = { .tx = cmd, .len = 4 };
    uint8_t b[4] = { 0 };
    const struct kw_spi_mem_op read = { .opcode = 0x3C, .data = b, .len = sizeof b };
    uint32_t before, i;

    (void)arg;
    MUST(kw_dev_init(1) == 0 && kw_dev_is_ready(&kw_dev_nor0));
    flash_reads();
    before = DATA->selects[0];
    DATA->changes = 0u;                                     /* the start of the driver may have sent some */
    MUST(kw_spi_transfer(BUS, &to_flash, &buf, 1) == KW_EPERM && kw_spi_mem(BUS, &to_flash, &erase) == KW_EPERM);
    MUST(kw_spi_write_then_read(BUS, &to_flash, cmd, 4, b, 4) == KW_EPERM && kw_spi_lock(BUS) == KW_OK);
    MUST(kw_spi_transfer_held(BUS, &to_flash, &buf, 1) == KW_EPERM && kw_spi_mem_held(BUS, &to_flash, &erase) == KW_EPERM);
    kw_spi_unlock(BUS);
    refused = 5u;
    MUST(trips() == 0u);
    MUST(kw_spi_mem(BUS, &to_device, &read) == KW_OK && b[0] == 0x5Au && b[3] == 0x5Au);

    MUST(jump(&to_flash, &erase) == KW_EGUARD && trips() == 1u);
    MUST(jump(&to_device, &read) == KW_EPERM && trips() == 1u);     /* the bus is not mine; with the lock the line is free */
    MUST(kw_spi_lock(BUS) == KW_OK && jump(&to_device, &read) == KW_OK && jump(&to_flash, &erase) == KW_EGUARD && trips() == 2u);
    kw_spi_unlock(BUS);
    /* The word that goes to the hardware, not what the caller says. */
    MUST(kw_spi_mem(BUS, &to_device, &read) == KW_OK);
    DATA->ctrl = 0u;
    MUST(kw_spi_mem(BUS, &to_device, &read) == KW_EGUARD && trips() == 3u);
    MUST(kw_spi_mem(BUS, &to_device, &read) == KW_OK && DATA->selects[0] == before && DATA->changes == 0u);
    MUST(kw_flash_write(&kw_dev_nor0, 0u, cmd, 1u) == KW_EGUARD && DATA->changes == 0u);
    flash_reads();
    tripped = trips();
    after_reset();

    /* Another thread, while a command of the driver is on its way. */
    for (i = 1u; i <= 20u; i++) {
        DATA->inside = let_the_guest_in;
        flash_reads();
        MUST(guests == i && guest_entry == KW_EPERM && guest_jump == KW_EGUARD && trips() == i && DATA->changes == 0u);
    }
    after_reset();
    done = 1u;
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    kw_sem_init(&come, 0, 0);
    kw_sem_init(&gone, 0, 0);
    MUST(kw_dev_init(0) == 0);
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof smain, 4, KW_AFFINITY_ANY);
    (void)kw_thread_create(&tguest, "guest", guest, NULL, sguest, sizeof sguest, 5, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
