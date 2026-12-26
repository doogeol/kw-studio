/* Host test: the chip select of a flash is closed for everybody but its driver (kw/drivers/spi.h, spi/spi_owner.h). On the kernel
 * stand-in, with flash chips and plain devices side by side on four kinds of controllers.
 *
 * The judge is in the models of the controllers: whoever selects a flash while the test has not announced a call of its driver
 * breaks a rule, whatever he is told. A refused call has to leave no trace at all. */
#include <stdio.h>
#include <string.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/spi.h>
#include <kw/guard.h>
#include "flash/spi_nor.h"
#include "kw_stub_kernel.h"
#include "kw_sweep.h"
#include "nor_chip_model.h"
#include "spi/spi_owner.h"
#include "spi/xqspi.h"
#include "spi/xspi.h"
#include "spi_plain_model.h"
#include "spi_world.h"

KW_SWEEP_MAIN
static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the world ---------------------------------------------------------------------------------------- */
static const struct kw_device *const bus_of[4] = { &kw_dev_spi0, &kw_dev_spi1, &kw_dev_spi2, &kw_dev_spi3 };
/* The closed lines of spi_guard.overlay.dts, and a line of each controller that is free. */
static const struct { uint32_t bus, cs; const struct kw_device *owner; } closed[] = {
    { 0, 0, &kw_dev_nor0 }, { 0, 2, &kw_dev_nor1 }, { 1, 1, NULL }, { 2, 0, &kw_dev_nor2 }, { 3, 0, &kw_dev_nor3 },
};
#define CLOSED (sizeof closed / sizeof closed[0])
static const uint32_t free_line[4] = { 1, 0, 1, 1 };

#define ARRAY (4u << 20)
static uint8_t array[CLOSED][ARRAY];
static struct nor_chip chip[CLOSED];
static struct spi_plain plain[4];
static const uint8_t answer[8] = { 0x81, 0x42, 0x24, 0x18, 0xC3, 0x5A, 0x7E, 0x99 };

static uint32_t selects(uint32_t bus) { return SPI_WORLD_IS_Q(bus) ? spi_q[bus].selects : spi_hw[bus].selects; }
static struct kw_spi_bus *class_part(uint32_t bus) { return bus_of[bus]->data; }
static uint32_t line_mask(uint32_t bus)
{
    uint32_t i, m = 0;

    for (i = 0; i < CLOSED; i++)
        m |= closed[i].bus == bus ? 1u << closed[i].cs : 0u;
    return m;
}
/* Nobody but the drivers from now on; `all`: no line at all may be selected. */
static void watch_lines(int all)
{
    uint32_t i;

    for (i = 0; i < 4u; i++)
        spi_world_close(i, all ? 0xFFu : line_mask(i));
}
static void driver_works(void)
{
    uint32_t i;

    for (i = 0; i < 4u; i++)
        spi_world_close(i, 0u);
}

static void after_reset(void)
{
    memset(&kw_guard_record, 0, sizeof kw_guard_record);
    memset(kw_guard_seen, 0, sizeof kw_guard_seen);
}
static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}
/* What got through is counted for the controls (kw_sweep.h), and the test goes on. */
static int clean(void)
{
    int ok = kw_sim_violations == 0u;

    if (!ok) {
        if (kw_sweep_harm++ < 5u)
            printf("  got through: %s\n", kw_sim_last_violation());
        kw_sim_violations = 0u;
    }
    return ok;
}

static void world(void)
{
    static const struct kw_device nobody;
    uint32_t i;

    kw_spi_test_flash.owner = &nobody;                      /* the row for devices of a test: not used here */
    kw_sim_bus_reset();
    kw_stub_reset();
    spi_world_map(&kw_sim_host_env);
    for (i = 0; i < CLOSED; i++) {
        const struct kw_sim_model_cfg cfg = { .param = { nor_chip_find("W25Q32JV") }, .link = { array[i] } };

        nor_chip_init(&chip[i], &kw_sim_host_env, &cfg);
        spi_world_attach(closed[i].bus, closed[i].cs, &chip[i].pins);
        memcpy(array[i] + 0x1000u, "0123456789abcdef", 16);
    }
    for (i = 0; i < 4u; i++) {
        spi_plain_init(&plain[i], answer);
        spi_world_attach(i, free_line[i], &plain[i].pins);
    }
    for (i = 0; i < KW_DT_NUM_DEVICES; i++)
        memset(kw_devices[i]->state, 0, sizeof *kw_devices[i]->state);
#if KW_DT_CLASS_DMA > 0
    spi_world_unclaim();
#endif
    kw_guard_all_open = 1;
    after_reset();
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(&kw_dev_nor0) && kw_dev_is_ready(&kw_dev_nor1) && kw_dev_is_ready(&kw_dev_nor2) &&
          kw_dev_is_ready(&kw_dev_nor3));
    CHECK(clean() && trip().trips == 0u);
    watch_lines(0);
}

/* ---- the calls ---------------------------------------------------------------------------------------- */
static struct kw_spi_config config(uint32_t cs) { return (struct kw_spi_config){ 25000000u, KW_SPI_MODE_0, 8u, (uint8_t)cs, 0u }; }

/* A command that would erase, sent in every way that the class has. */
enum { TRANSFER, HELD, MEM, MEM_HELD, WRITE_READ, MEM_CHECK, WAYS };
static int call(uint32_t way, uint32_t bus, uint32_t cs)
{
    static const uint8_t cmd[4] = { 0x20, 0, 0, 0 };
    const struct kw_device *dev = bus_of[bus];
    const struct kw_spi_config cfg = config(cs);
    const struct kw_spi_buf buf = { cmd, NULL, sizeof cmd };
    struct kw_spi_mem_op op = { .opcode = 0x20, .addr_len = 3u };
    uint8_t back[2];

    switch (way) {
    case TRANSFER:   return kw_spi_transfer(dev, &cfg, &buf, 1u);
    case HELD:       return kw_spi_transfer_held(dev, &cfg, &buf, 1u);
    case MEM:        return kw_spi_mem(dev, &cfg, &op);
    case MEM_HELD:   return kw_spi_mem_held(dev, &cfg, &op);
    case WRITE_READ: return kw_spi_write_then_read(dev, &cfg, cmd, 4u, back, 2u);
    default:         op.flags = KW_SPI_MEM_CHECK; return kw_spi_mem(dev, &cfg, &op);
    }
}
/* Past the class core: the table of the controller, which anybody can read. */
static int jump(uint32_t bus, uint32_t cs, int mem)
{
    static const uint8_t cmd[4] = { 0x20, 0, 0, 0 };
    const struct kw_spi_ops *ops = KW_API(bus_of[bus], struct kw_spi_ops);
    const struct kw_spi_config cfg = config(cs);
    const struct kw_spi_buf buf = { cmd, NULL, sizeof cmd };
    const struct kw_spi_mem_op op = { .opcode = 0x20, .addr_len = 3u };

    return mem ? ops->mem(bus_of[bus], &cfg, &op) : ops->transfer(bus_of[bus], &cfg, &buf, 1u);
}
static int can_jump(uint32_t bus, int mem)                  /* the operation exists and does something */
{
    return mem ? KW_API(bus_of[bus], struct kw_spi_ops)->mem != NULL : !SPI_WORLD_IS_Q(bus) && bus != 3u;
}
/* A trip for this line, no line selected since `before`, the lock as it was. */
static int tripped(uint32_t bus, uint32_t cs, uint32_t before)
{
    const struct kw_guard_trip t = trip();

    return t.trips == 1u && t.latched == 1u && t.site == KW_GUARD_SITE_SPI_CS && t.start == (uint32_t)(uintptr_t)bus_of[bus] &&
           t.count == cs && selects(bus) == before;
}

/* A read of the plain device of a controller. 1: exact on both sides. */
static int plain_works(uint32_t bus)
{
    const struct kw_spi_config cfg = config(free_line[bus]);
    uint8_t in[6] = { 0 };
    const struct kw_spi_mem_op op = { .opcode = 0x3Cu, .addr_len = 3u, .addr = 0x010203u, .data = in, .len = sizeof in };
    const uint32_t before = plain[bus].selects;

    return kw_spi_mem(bus_of[bus], &cfg, &op) == KW_OK && plain[bus].selects == before + 1u && plain[bus].bytes == 10u &&
           memcmp(plain[bus].in, "\x3C\x01\x02\x03", 4) == 0 && memcmp(in, answer + 4, 4) == 0 && in[4] == 0x99u && in[5] == 0x99u;
}
static int flash_works(uint32_t i)
{
    uint8_t b[16] = { 0 };
    int r;

    driver_works();
    r = kw_flash_read(closed[i].owner, 0x1000u, b, sizeof b);
    watch_lines(0);
    return r == KW_OK && memcmp(b, "0123456789abcdef", 16) == 0;
}

/* ---- the entry ---------------------------------------------------------------------------------------- */
static void test_entry(void)
{
    uint32_t i, way, high;

    world();
    for (i = 0; i < CLOSED; i++)
        for (high = 0; high < 2u; high++)
            for (way = 0; way < WAYS; way++) {
                const uint32_t bus = closed[i].bus, cs = closed[i].cs + 8u * high;          /* 8 more: no controller has it */
                const uint64_t accesses = kw_sim_access_count();
                const int held = way == HELD || way == MEM_HELD;
                int r;

                after_reset();
                if (held)
                    CHECK(kw_spi_lock(bus_of[bus]) == KW_OK);
                r = call(way, bus, cs);
                CHECK(r == KW_EPERM);
                CHECK(kw_guard_seen[KW_GUARD_SPI_ENTRY] == 1u && trip().trips == 0u && kw_sim_access_count() == accesses);
                CHECK(class_part(bus)->lock.nest == (uint32_t)held);
                if (held)
                    kw_spi_unlock(bus_of[bus]);
                CHECK(clean());
            }
    after_reset();
    for (i = 0; i < 4u; i++)
        CHECK(plain_works(i));
    for (i = 0; i < CLOSED; i++)
        CHECK(closed[i].owner == NULL || flash_works(i));
    CHECK(clean() && trip().trips == 0u && kw_guard_seen[KW_GUARD_SPI_ISSUE] == 0u);
}

/* Arguments first, then the line, then the state of the controller. */
static void test_order(void)
{
    struct kw_spi_config cfg = config(0u);
    const struct kw_spi_buf empty = { NULL, NULL, 0u };
    const struct kw_spi_mem_op far = { .addr_len = 3u, .addr = 0x01000000u };

    world();
    CHECK(kw_spi_transfer(&kw_dev_spi0, &cfg, &empty, 1u) == KW_EINVAL && kw_spi_mem(&kw_dev_spi0, &cfg, &far) == KW_EINVAL);
    cfg.hz = 0u;
    CHECK(kw_spi_mem(&kw_dev_spi0, &cfg, &(struct kw_spi_mem_op){ .opcode = 6u }) == KW_EINVAL);
    driver_works();                                         /* a chip may be put to sleep */
    CHECK(kw_pm_suspend() == KW_OK);
    watch_lines(0);
    CHECK(call(TRANSFER, 0u, 0u) == KW_EPERM && call(MEM, 0u, 2u) == KW_EPERM);
    CHECK(call(TRANSFER, 0u, 1u) == KW_ENODEV && call(MEM, 0u, 1u) == KW_ENODEV);
    CHECK(clean() && trip().trips == 0u);
}

/* ---- the controller ----------------------------------------------------------------------------------- */
static void test_jump(void)
{
    static const uint8_t data[4] = { 1, 2, 3, 4 };
    uint32_t i, mem, held, done = 0;
    uint64_t accesses;

    world();
    for (i = 0; i < CLOSED; i++)
        for (mem = 0; mem < 2u; mem++)
            for (held = 0; held < 2u; held++) {
                const uint32_t bus = closed[i].bus, before = selects(bus);
                int r;

                if (!can_jump(bus, (int)mem))
                    continue;
                after_reset();
                CHECK(plain_works(bus));                    /* another configuration is in force */
                if (held)
                    CHECK(kw_spi_lock(bus_of[bus]) == KW_OK);
                accesses = kw_sim_access_count();
                r = jump(bus, closed[i].cs, (int)mem);
                CHECK(kw_sim_access_count() == accesses);   /* the set-up has not written the number either */
                if (held)
                    kw_spi_unlock(bus_of[bus]);
                CHECK(r == KW_EGUARD);
                CHECK(tripped(bus, closed[i].cs, before + 1u));
                CHECK(kw_guard_seen[KW_GUARD_SPI_ISSUE] == held && kw_guard_seen[KW_GUARD_SPI_HELD] == 1u - held);
                CHECK(clean());
                CHECK(class_part(bus)->lock.nest == 0u && plain_works(bus));
                if (closed[i].owner != NULL) {              /* reads go on, writes wait for the reset */
                    CHECK(flash_works(i));
                    CHECK(kw_flash_write(closed[i].owner, 0x2000u, data, 4u) == KW_EGUARD);
                }
                CHECK(clean());
                done++;
            }
    CHECK(done >= 10u);
}

/* A free line without the lock: nothing happens, and nothing has tripped. With the lock it is what the class core does. */
static void test_jump_to_a_free_line(void)
{
    uint32_t bus, mem, isr;

    world();
    for (bus = 0; bus < 4u; bus++)
        for (mem = 0; mem < 2u; mem++) {
            if (!can_jump(bus, (int)mem))
                continue;
            after_reset();
            CHECK(plain_works(bus));
            for (isr = 0; isr < 2u; isr++) {
                const struct kw_spi_bus was = *class_part(bus);
                const uint64_t accesses = kw_sim_access_count();
                int r;

                CHECK(isr == 0u || kw_spi_lock(bus_of[bus]) == KW_OK);          /* the thread below the handler holds the bus */
                kw_stub_pretend(NULL, isr);
                r = jump(bus, free_line[bus], (int)mem);
                kw_stub_pretend(NULL, 0u);
                CHECK(r == KW_EPERM && kw_sim_access_count() == accesses && trip().trips == 0u);
                CHECK(kw_guard_seen[KW_GUARD_SPI_HELD] == isr + 1u && memcmp(&class_part(bus)->cur, &was.cur, sizeof was.cur) == 0);
                if (isr != 0u)
                    kw_spi_unlock(bus_of[bus]);
            }
            CHECK(kw_spi_lock(bus_of[bus]) == KW_OK);
            CHECK(jump(bus, free_line[bus], (int)mem) == KW_OK);
            kw_spi_unlock(bus_of[bus]);
            CHECK(clean() && plain_works(bus));
        }
}

static void put_line(uint32_t bus, uint32_t cs)             /* the word that the driver writes, as a wild write leaves it */
{
    uint32_t *ctrl = SPI_WORLD_IS_Q(bus) ? &((struct xqspi_data *)bus_of[bus]->data)->ctrl : &((struct xspi_data *)bus_of[bus]->data)->ctrl;

    *ctrl = (*ctrl & ~0x700u) | cs << 8;
}
static void test_wrong_word(void)
{
    uint32_t i;

    world();
    for (i = 0; i < CLOSED; i++) {
        const uint32_t bus = closed[i].bus;
        const struct kw_spi_config cfg = config(free_line[bus]);
        const struct kw_spi_buf buf = { answer, NULL, 8u };
        const struct kw_spi_mem_op op = { .opcode = 0x06 };
        uint32_t way, before;

        for (way = 0; way < 2u; way++) {
            if (!can_jump(bus, (int)way) && !(way == 1u && bus == 2u))
                continue;
            after_reset();
            CHECK(plain_works(bus));                        /* its configuration is in force */
            before = selects(bus);
            put_line(bus, closed[i].cs);
            CHECK((way == 0u ? kw_spi_transfer(bus_of[bus], &cfg, &buf, 1u) : kw_spi_mem(bus_of[bus], &cfg, &op)) == KW_EGUARD);
            CHECK(tripped(bus, closed[i].cs, before));
            CHECK(clean() && plain_works(bus) && class_part(bus)->lock.nest == 0u);
        }
        /* The same, but it is the note of what is in force that is wrong. */
        after_reset();
        if (closed[i].owner != NULL)
            CHECK(flash_works(i));
        else
            put_line(bus, closed[i].cs);
        class_part(bus)->cur = cfg;
        before = selects(bus);
        CHECK(kw_spi_mem(bus_of[bus], &cfg, &op) == KW_EGUARD && tripped(bus, closed[i].cs, before));
        CHECK(clean() && plain_works(bus));
    }
}

/* The word changes while the transfer runs: at each access of it, and by a receive buffer that lies on it. What goes out for the
 * rest of the transfer is the word that was checked. */
static void line_to_flash(void *arg) { put_line(*(const uint32_t *)arg, closed[0].cs); }
static void test_word_in_flight(void)
{
    static uint32_t bus = 0u;                               /* an xspi: an xqspi writes the number only while it sets itself up */
    const struct kw_spi_config cfg = config(free_line[bus]);
    uint32_t n, *word, before;
    uint8_t in[4];
    struct kw_spi_buf bufs[2] = { { NULL, in, 4u }, { "\x20\x00\x00\x00", NULL, 4u } };

    if (!can_jump(bus, 0))
        return;
    for (n = 1u; n < 40u; n++) {
        world();
        CHECK(plain_works(bus));
        before = plain[bus].selects;
        kw_sim_at_access(n, line_to_flash, &bus);
        CHECK(kw_spi_transfer(bus_of[bus], &cfg, bufs, 2u) == KW_OK);
        kw_sim_at_access(1000000u, line_to_flash, &bus);
        CHECK(clean() && plain[bus].selects == before + 1u && plain[bus].bytes == 8u && plain[bus].in[4] == 0x20u);
    }
    world();
    CHECK(plain_works(bus));
    word = &((struct xspi_data *)bus_of[bus]->data)->ctrl;
    n = (*word & ~0x700u) | closed[0].cs << 8;
    memcpy(plain[bus].answer, &n, sizeof n);                /* the device answers with a word that names the flash */
    bufs[0].rx = word;
    CHECK(kw_spi_transfer(bus_of[bus], &cfg, bufs, 2u) == KW_OK && *word == n);
    CHECK(clean() && plain[bus].bytes == 8u);
    after_reset();
    CHECK(kw_spi_transfer(bus_of[bus], &cfg, bufs + 1, 1u) == KW_EGUARD && trip().site == KW_GUARD_SITE_SPI_CS && clean());
}

/* ---- the door ----------------------------------------------------------------------------------------- */
static int door(const struct kw_device *owner, uint32_t cs, uint8_t *id)
{
    const struct kw_spi_config cfg = config(cs);
    const struct kw_spi_mem_op op = { .opcode = 0x9F, .data = id, .len = 3u };

    return kw_spi_mem_owner(owner, &cfg, &op);
}
static void test_door(void)
{
    uint8_t id[3] = { 0 };
    const struct kw_spi_config cfg = config(0u);
    const uint32_t buses = 4u;
    uint32_t i;

    world();
    for (i = 0; i < buses; i++)
        CHECK(kw_spi_lock(bus_of[i]) == KW_OK);
    CHECK(door(&kw_dev_spi0, 0u, id) == KW_EPERM);          /* no flash */
    CHECK(door(NULL, 1u, id) == KW_EPERM);                  /* the row of the disabled node has no owner; nobody is not its owner */
    CHECK(kw_spi_mem_owner(&kw_dev_nor0, NULL, NULL) == KW_EINVAL);
    CHECK(kw_spi_mem_owner(&kw_dev_nor0, &cfg, &(struct kw_spi_mem_op){ .addr_len = 5u }) == KW_EINVAL);
    CHECK(clean() && trip().trips == 0u);
    driver_works();
    CHECK(door(&kw_dev_nor0, 0u, id) == KW_OK && id[0] == 0xEFu && id[2] == 0x16u);
    watch_lines(0);
    for (i = 0; i < buses; i++)
        kw_spi_unlock(bus_of[i]);
    CHECK(kw_spi_lock(&kw_dev_spi3) == KW_OK);              /* another bus than that of the chip */
    CHECK(door(&kw_dev_nor0, 0u, id) == KW_EPERM);
    kw_spi_unlock(&kw_dev_spi3);
    CHECK(clean() && trip().trips == 0u);
}

/* The driver has the line in RAM. */
static void test_wrong_line(void)
{
    static const uint8_t data[4] = { 1, 2, 3, 4 };
    struct spi_nor_data *d = kw_dev_nor0.data;
    uint8_t b[16], id[3];
    const struct kw_flash_cmd rdid = { .opcode = 0x9F, .data = id, .len = 3u };
    struct kw_flash_prot prot;
    uint32_t what, n;

    world();
    for (n = 0; n < 3u; n++) {
        const uint32_t wrong = n == 0u ? 2u : n == 1u ? 1u : 3u;       /* the other flash, a device, nothing */

        for (what = 0; what < 5u; what++) {
            int r;

            after_reset();
            watch_lines(1);
            d->spi.cs = (uint8_t)wrong;
            r = what == 0u ? kw_flash_read(&kw_dev_nor0, 0x1000u, b, sizeof b) : what == 1u ? kw_flash_write(&kw_dev_nor0, 0x2000u, data, 4u) :
                what == 2u ? kw_flash_erase(&kw_dev_nor0, 0x1000u, 0x1000u) : what == 3u ? kw_flash_protection(&kw_dev_nor0, &prot) :
                kw_flash_cmd(&kw_dev_nor0, &rdid);
            CHECK(r == KW_EGUARD);
            CHECK(trip().trips != 0u && trip().site == KW_GUARD_SITE_SPI_CS && trip().count == wrong);
            CHECK(clean() && class_part(0)->lock.nest == 0u);
            d->spi.cs = 0u;
            watch_lines(0);
            CHECK(memcmp(array[0] + 0x1000u, "0123456789abcdef", 16) == 0 && memcmp(array[1] + 0x1000u, "0123456789abcdef", 16) == 0);
        }
    }
    after_reset();
    CHECK(flash_works(0) && flash_works(1) && clean());
}

/* ---- the pass ----------------------------------------------------------------------------------------- */
static void test_pass_ends(void)
{
    uint8_t id[3];
    uint32_t i, how;

    world();
    for (i = 0; i < CLOSED; i++) {
        const uint32_t bus = closed[i].bus;

        for (how = 0; closed[i].owner != NULL && how < 3u; how++) {
            uint32_t before;
            int r;

            after_reset();
            CHECK(kw_spi_lock(bus_of[bus]) == KW_OK);
            driver_works();
            if (how == 1u)                                  /* the controller does not come to an end */
                *(SPI_WORLD_IS_Q(bus) ? &spi_q[bus].lose : &spi_hw[bus].lose) = 1u;
            if (how == 2u)
                r = kw_spi_mem_owner(closed[i].owner, NULL, NULL);
            else
                r = door(closed[i].owner, closed[i].cs, id);
            CHECK(r == (how == 0u ? KW_OK : how == 1u ? KW_ETIMEOUT : KW_EINVAL) && trip().trips == 0u);
            watch_lines(0);
            before = selects(bus);
            CHECK(jump(bus, closed[i].cs, can_jump(bus, 1)) == KW_EGUARD && tripped(bus, closed[i].cs, before));
            CHECK(clean());
            kw_spi_unlock(bus_of[bus]);
        }
    }
}

/* Somebody else, in the middle of a command: another thread that jumps past the lock, a handler, or the same thread to another line. */
static struct { uint32_t bus, cs, isr, calls, ask; kw_thread_t *who; int result, mem; } guest;
static kw_thread_t other;
static void guest_comes(void *arg)
{
    (void)arg;
    guest.calls++;
    kw_stub_pretend(guest.who, guest.isr);
    /* ask: only for the pass. The controller lets nobody come so far who does not hold the bus. */
    guest.result = guest.ask ? kw_spi_pass(bus_of[guest.bus], guest.cs) : jump(guest.bus, guest.cs, guest.mem);
    kw_stub_pretend(NULL, 0u);
}
static void test_pass_is_personal(void)
{
    uint32_t i, k, n;

    for (i = 0; i < CLOSED; i++)
        for (k = 0; closed[i].owner != NULL && k < (i == 0u ? 6u : 4u); k++)            /* k & 1: a handler; 4, 5: the other flash */
            for (n = 6u; n < 40u; n += 5u) {
                const uint32_t bus = closed[i].bus;
                uint8_t b[64];
                uint32_t before;

                world();
                memset(array[i] + 0x3000u, (int)(0x40u + n), sizeof b);
                before = selects(bus);
                memset(&guest, 0, sizeof guest);
                guest.bus = bus;
                guest.cs = k >= 4u ? 2u : closed[i].cs;
                guest.who = k == 0u || k == 2u ? &other : NULL;
                guest.isr = k == 1u || k == 3u;
                guest.ask = k == 2u || k == 3u || k == 5u;
                guest.mem = can_jump(bus, 1);
                driver_works();
                spi_world_close(bus, line_mask(bus) & ~(1u << closed[i].cs));
                kw_sim_at_access(n, guest_comes, NULL);
                CHECK(kw_flash_read(closed[i].owner, 0x3000u, b, sizeof b) == KW_OK);
                CHECK(guest.calls == 1u && guest.result == KW_EGUARD);
                CHECK(tripped(bus, guest.cs, before + 1u) && b[0] == 0x40u + n && memcmp(b, b + 1, sizeof b - 1u) == 0);
                CHECK(clean());
            }
}

/* The guest without a pass comes in the middle of the transfer of a plain device: the rest of that one must not go to the flash. */
static void test_guest_in_a_transfer(void)
{
    uint32_t i, n, came = 0;

    for (i = 0; i < CLOSED; i++)
        for (n = 1u; n < 40u; n++) {
            const uint32_t bus = closed[i].bus;
            uint32_t commands;

            world();
            CHECK(plain_works(bus));
            memset(&guest, 0, sizeof guest);
            guest.bus = bus;
            guest.cs = closed[i].cs;
            guest.who = &other;
            guest.mem = can_jump(bus, 1);
            commands = chip[i].count[0x3C] + chip[i].count[0x20];
            kw_sim_at_access(n, guest_comes, NULL);
            CHECK(plain_works(bus));
            came += guest.calls;
            CHECK(guest.calls == 0u || guest.result == KW_EGUARD);
            kw_sim_at_access(1000000u, guest_comes, NULL);
            CHECK(clean() && chip[i].count[0x3C] + chip[i].count[0x20] == commands);
        }
    CHECK(came > 50u);
}

/* A guest without the lock who wants only a free line: inside a command of the driver of the flash, and overtaken by it. */
static uint8_t page[32];
static void driver_comes(void *arg)
{
    (void)arg;
    guest.calls++;
    kw_stub_pretend(&other, 0u);
    guest.result = kw_flash_read(closed[guest.cs].owner, 0x3000u, page, sizeof page);
    kw_stub_pretend(NULL, 0u);
}
static void test_guest_on_a_free_line(void)
{
    uint32_t i, k, n, m, came = 0, overtaken = 0;

    for (i = 0; i < CLOSED; i++) {
        const uint32_t bus = closed[i].bus;

        for (k = 0; closed[i].owner != NULL && k < 4u; k++)
            for (n = 1u; n < 120u; n += 1u + (k >> 1)) {
                int r;

                world();
                driver_works();
                memset(array[i] + 0x3000u, k < 2u ? 0x5A : 0xFF, 256);
                for (m = 0; m < sizeof page; m++)
                    page[m] = (uint8_t)(0x20u + m);
                memset(&guest, 0, sizeof guest);
                guest.bus = bus;
                guest.cs = free_line[bus];
                guest.who = (k & 1u) == 0u ? &other : NULL;
                guest.isr = k & 1u;
                guest.mem = can_jump(bus, 1);
                kw_sim_at_access(n, guest_comes, NULL);
                r = k < 2u ? kw_flash_read(closed[i].owner, 0x3000u, page, sizeof page) : kw_flash_write(closed[i].owner, 0x3000u, page, sizeof page);
                kw_sim_at_access(1000000u, guest_comes, NULL);
                CHECK(r == KW_OK && memcmp(array[i] + 0x3000u, page, sizeof page) == 0 && array[i][0x3020u] == (k < 2u ? 0x5Au : 0xFFu));
                CHECK(guest.calls == 0u || guest.result == KW_EPERM);
                CHECK(clean() && trip().trips == 0u);
                came += guest.calls;
            }
        for (n = 1u; closed[i].owner != NULL && n < 20u; n++) {     /* a thread of a high priority uses the flash */
            uint32_t before;

            world();
            driver_works();
            memset(&guest, 0, sizeof guest);
            guest.cs = i;
            before = chip[i].count[0x20];
            kw_sim_at_access(n, driver_comes, NULL);
            (void)jump(bus, free_line[bus], can_jump(bus, 1));
            kw_sim_at_access(1000000u, driver_comes, NULL);
            overtaken += guest.calls;
            CHECK(chip[i].count[0x20] == before && clean() && (guest.calls == 0u || guest.result == KW_OK));
            CHECK(kw_flash_read(closed[i].owner, 0x3000u, page, sizeof page) == KW_OK && clean());
        }
    }
    CHECK(came > 500u && overtaken == 0u);                  /* not one access: there is no moment at which it could be overtaken */
}

/* The life cycle of a controller, which anybody can read in dev->drv. Out of the hands of the driver core: refused, nothing touched. */
static int live(const struct kw_device *dev, uint32_t what)
{
    const struct kw_driver *drv = dev->drv;

    if (what < 3u)
        return what == 0u ? drv->probe(dev) : what == 1u ? drv->resume(dev) : drv->suspend(dev);
    if (what == 3u)
        drv->remove(dev);
    else
        kw_spi_bus_init(dev);
    return KW_EGUARD;                                       /* these two return nothing: the trip has to say it */
}
static int life_tripped(const struct kw_device *dev, uint32_t what)
{
    const struct kw_guard_trip t = trip();

    return t.trips == 1u && t.site == KW_GUARD_SITE_SPI_CS && t.start == (uint32_t)(uintptr_t)dev &&
           t.count == (what == 2u || what == 3u ? KW_SPI_LIFE_STOP : KW_SPI_LIFE_START);
}
static void test_life(void)
{
    uint32_t bus, what, twin;

    world();
    for (bus = 0; bus < 4u; bus++)
        for (what = 0; what < 5u; what++)
            for (twin = 0; twin < 2u; twin++) {
                struct kw_devstate state = { .state = what == 2u || what == 3u ? KW_DEV_STOPPING : KW_DEV_STARTING };
                struct kw_device copy;
                const struct kw_device *dev = bus_of[bus];
                struct kw_spi_bus was;
                uint64_t accesses;

                if (twin != 0u) {                           /* a copy of the device whose state says what the caller likes */
                    if (what == 4u)
                        continue;                           /* looks at the device alone, and a copy has no flash */
                    memcpy(&copy, dev, sizeof copy);
                    copy.state = &state;
                    dev = &copy;
                }
                after_reset();
                CHECK(plain_works(bus) && kw_spi_lock(bus_of[bus]) == KW_OK);
                was = *class_part(bus);
                accesses = kw_sim_access_count();
                CHECK(live(dev, what) == KW_EGUARD && life_tripped(dev, what));
                CHECK(kw_sim_access_count() == accesses && memcmp(class_part(bus), &was, sizeof was) == 0);
                kw_spi_unlock(bus_of[bus]);
                CHECK(clean() && plain_works(bus));
            }
    after_reset();
    driver_works();
    CHECK(kw_pm_suspend() == KW_OK && kw_pm_resume() == 0 && trip().trips == 0u);        /* the driver core may */
    watch_lines(0);
    for (bus = 0; bus < CLOSED; bus++)
        CHECK(plain_works(closed[bus].bus) && (closed[bus].owner == NULL || flash_works(bus)));
    CHECK(clean() && trip().trips == 0u);
}
/* The same in the middle of a page program whose data are commands of the chip: a chip select that falls there and comes back for the
 * rest of the data would send them. */
static void life_comes(void *arg)
{
    (void)arg;
    guest.calls++;
    kw_stub_pretend(&other, 0u);
    guest.result = live(bus_of[guest.bus], guest.cs);
    kw_stub_pretend(NULL, 0u);
}
static void test_life_in_a_program(void)
{
    static const uint8_t erase_all[8] = { 0xC7, 0xC7, 0xC7, 0xC7, 0xC7, 0xC7, 0xC7, 0xC7 };
    uint32_t i, n, what, came = 0;

    for (i = 0; i < CLOSED; i++)
        for (what = 0; closed[i].owner != NULL && what < 2u; what++)
            for (n = 1u; n < 60u; n += 2u) {
                uint32_t before;

                world();
                driver_works();
                memset(array[i] + 0x3000u, 0xFF, 16);
                before = chip[i].count[0xC7];
                memset(&guest, 0, sizeof guest);
                guest.bus = closed[i].bus;
                guest.cs = what;
                kw_sim_at_access(n, life_comes, NULL);
                (void)kw_flash_write(closed[i].owner, 0x3000u, erase_all, sizeof erase_all);
                kw_sim_at_access(1000000u, life_comes, NULL);
                CHECK(chip[i].count[0xC7] == before && (guest.calls == 0u || (guest.result == KW_EGUARD && life_tripped(bus_of[guest.bus], what))));
                CHECK(clean() && class_part(guest.bus)->lock.nest == 0u);
                came += guest.calls;
            }
    CHECK(came > 100u);
}

/* Beside the flash everything is as without it. */
static void test_neighbours(void)
{
    uint8_t in[8];
    const struct kw_spi_buf buf = { "\x01\x02\x03\x04\x05\x06\x07\x08", in, sizeof in };
    uint32_t i, k;

    world();
    for (k = 0; k < 3u; k++)
        for (i = 0; i < CLOSED; i++) {
            const uint32_t bus = closed[i].bus;
            const struct kw_spi_config cfg = config(free_line[bus]);

            CHECK(plain_works(bus) && (closed[i].owner == NULL || flash_works(i)));
            if (!can_jump(bus, 0))
                continue;
            memset(in, 0, sizeof in);
            CHECK(kw_spi_transfer(bus_of[bus], &cfg, &buf, 1u) == KW_OK && memcmp(in, answer, 8) == 0 && memcmp(plain[bus].in, buf.tx, 8) == 0);
            CHECK(kw_spi_lock(bus_of[bus]) == KW_OK && kw_spi_transfer_held(bus_of[bus], &cfg, &buf, 1u) == KW_OK);
            kw_spi_unlock(bus_of[bus]);
        }
    CHECK(clean() && trip().trips == 0u && kw_guard_seen[KW_GUARD_SPI_ENTRY] + kw_guard_seen[KW_GUARD_SPI_HELD] + kw_guard_seen[KW_GUARD_SPI_LIFE] + kw_guard_seen[KW_GUARD_SPI_ISSUE] + kw_guard_seen[KW_GUARD_SPI_OWNER] == 0u);
}

int main(void)
{
    test_entry();
    test_order();
    test_jump();
    test_jump_to_a_free_line();
    test_wrong_word();
    test_word_in_flight();
    test_door();
    test_wrong_line();
    test_pass_ends();
    test_pass_is_personal();
    test_guest_in_a_transfer();
    test_guest_on_a_free_line();
    test_life();
    test_life_in_a_program();
    test_neighbours();
    kw_sweep_verdict();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
