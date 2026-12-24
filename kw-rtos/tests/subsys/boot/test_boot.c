/* The start of a firmware from the information block (kw/boot.h): what it accepts, how many cores and which clock follow from
 * it, and requests from one start to the next. The simulated RAM is that of boot_stub.c, one block per number of cores.
 *
 * The executables differ in KW_CFG_CPU_HZ, KW_CFG_BOARD_CLOCK_INIT, the cores of the chip and KW_CFG_STORAGE (CMakeLists.txt):
 * 48 MHz is the clock of vector I1, 8 MHz that of I2 and I3. */
#include <setjmp.h>
#include "boot_stub.h"
#include "kw_test.h"
#include <kw/boot.h>
#include <kw/crc.h>
#include <kw/kw_arch.h>
#include "vectors.h"

#define CPUS     KW_BOOT_NUM_CPUS       /* of the chip; the build is for KW_CFG_NUM_CORES */
#define USED(c)  ((c) < KW_CFG_NUM_CORES ? (c) : KW_CFG_NUM_CORES)
#define FATAL    1000                   /* + code */
#define RESET    2000
#define RQ       ((const uint8_t *)boot_stub_ram + 36)

/* Neither the fatal hook nor the reset comes back: the test goes on where it has called. */
static jmp_buf away;
static int armed;
static int synced;                      /* calls of kw_storage_sync_all() */

static void __attribute__((noreturn)) leave(int how)
{
    if (!armed) {
        printf("  unexpected end %d\n", how);
        exit(2);
    }
    armed = 0;
    longjmp(away, how);
}

void kw_fatal_hook(int code, kw_thread_t *thread) { (void)thread; leave(FATAL + code); }
void kw_arch_reset(void) { leave(RESET + synced); }

#if KW_CFG_STORAGE
int kw_storage_sync_all(void)           /* a device that fails: the reset comes all the same */
{
    synced++;
    return KW_EIO;
}
#endif

/* What the reset code does. Returns the result, or FATAL + code. */
static int start(void)
{
    int how = setjmp(away);

    if (how)
        return how;
    armed = 1;
    how = kw_boot_init();
    armed = 0;
    return how;
}

static struct kw_boot_info from_vector(const uint8_t *bytes)
{
    struct kw_boot_info i;

    memcpy(&i, bytes, sizeof(i));
    return i;
}

/* A block without any peculiarity: storage, power-on, no loader, clock unknown. */
static struct kw_boot_info usual(void)
{
    struct kw_boot_info i = from_vector(vector_i1);

    i.cores = CPUS;
    i.flags = 0;
    i.clk_hz = 0;
    return i;
}

/* Puts a block with a fitting CRC into RAM and starts the firmware. */
static int start_with(const struct kw_boot_info *i)
{
    (void)boot_stub_reset(i);
    return start();
}

static void put_info(const uint8_t *bytes) { memcpy((uint8_t *)boot_stub_ram + 4, bytes, 32); }
static void put_request(const uint8_t *bytes) { memcpy((uint8_t *)boot_stub_ram + 36, bytes, 12); }

/* A start that finds no loader. */
static int alone(int result)
{
    return result == KW_ENOENT && kw_boot_info() == NULL && kw_boot_cores() == 1 && !kw_boot_clock_ready() &&
           !kw_boot_trial_pending();
}

/* ---- the information block -------------------------------------------------------------------------- */
static void test_boot_vectors(void)
{
    static const uint8_t *const vectors[] = { vector_i1, vector_i2, vector_i3 };
    unsigned v;

    for (v = 0; v < 3; v++) {
        struct kw_boot_info want = from_vector(vectors[v]);
        int fits = CPUS >= 2 && (KW_CFG_BOARD_CLOCK_INIT || want.clk_hz == KW_CFG_CPU_HZ);

        boot_stub_power_on(v);
        put_info(vectors[v]);                               /* byte for byte: for 2 cores */
        CHECK(start() == (fits ? KW_OK : FATAL + 6));
        want.cores = 1;                                     /* the same for a chip with one core and this clock */
        want.clk_hz = KW_CFG_CPU_HZ;
        boot_stub_seal(&want);
        CHECK(start_with(&want) == KW_OK);
        CHECK(kw_boot_info() != NULL && memcmp(kw_boot_info(), &want, sizeof(want)) == 0);
        CHECK(kw_boot_info() != &KW_BOOT_SHARE->info);
        CHECK(kw_boot_cores() == 1);
    }
    put_info(vector_i1);                                    /* I4: one changed byte */
    ((uint8_t *)boot_stub_ram)[0x12] = 0x04;
    CHECK(alone(start()));
}

static void test_boot_every_bit(void)
{
    struct kw_boot_info good = usual();
    int bit, wrong = 0;

    good.flags = KW_BOOT_F_CLK;
    good.clk_hz = KW_CFG_CPU_HZ;
    CHECK(start_with(&good) == KW_OK && kw_boot_info() != NULL && kw_boot_cores() == USED(CPUS) && kw_boot_clock_ready());
    for (bit = 0; bit < 256; bit++) {
        (void)boot_stub_reset(&good);
        ((uint8_t *)boot_stub_ram)[4 + bit / 8] ^= (uint8_t)(1u << bit % 8);
        wrong += !alone(start());
    }
    CHECK(wrong == 0);
}

static void test_boot_no_block(void)
{
    static const uint8_t fill[] = { 0x00, 0xFF, 0xA5 };
    struct kw_boot_info i = usual();
    uint32_t seed, v;
    int wrong = 0;

    for (seed = 0; seed < 100; seed++) {
        boot_stub_power_on(seed);
        wrong += !alone(start());
        wrong += kw_boot_request_bits() != 0;
    }
    CHECK(wrong == 0);
    for (v = 0; v < sizeof(fill); v++) {
        memset(boot_stub_ram, fill[v], sizeof(boot_stub_ram));
        CHECK(alone(start()));
    }
    /* Another version, with its CRC: nothing of it counts, however many cores it seems to name. */
    for (v = 0; v < 4; v++) {
        i.version = v == 3 ? 0x00010001u : v;
        i.cores = 200;
        CHECK(v == KW_BOOT_SHARE_VERSION ? start_with(&i) == FATAL + 6 : alone(start_with(&i)));
    }
}

static void test_boot_cores(void)
{
    struct kw_boot_info i = usual();
    uint32_t c;

    for (c = 1; c <= CPUS; c++) {
        i.cores = (uint8_t)c;
        CHECK(start_with(&i) == KW_OK && kw_boot_info()->cores == c);
        CHECK(kw_boot_cores() == USED(c));                  /* the others stay parked */
    }
    for (c = CPUS + 1; c <= 255; c += c < CPUS + 3 ? 1 : 50) {
        i.cores = (uint8_t)c;
        CHECK(start_with(&i) == FATAL + 6);
        CHECK(kw_boot_cores() == KW_CFG_NUM_CORES);         /* also for a program whose hook returns */
    }
}

/* ---- the clock ------------------------------------------------------------------------------------- */
/* flag 5, rate, what kw_boot_clock_ready() says, whether a board without a clock hook may go on */
static const struct { uint8_t flags; uint32_t hz; int ready, fits; } clocks[] = {
    { KW_BOOT_F_CLK, KW_CFG_CPU_HZ,         1, 1 },
    { KW_BOOT_F_CLK, KW_CFG_CPU_HZ + 1u,    0, 0 },
    { KW_BOOT_F_CLK, KW_CFG_CPU_HZ / 2u,    0, 0 },
    { KW_BOOT_F_CLK, 0,                     0, 0 },         /* changed, and nobody knows to what */
    { 0,             KW_CFG_CPU_HZ,         0, 1 },         /* the reset clock */
    { 0,             KW_CFG_CPU_HZ * 2u,    0, 0 },
    { 0,             0,                     0, 1 },         /* unknown, as after the reset */
    { 0xFF & ~KW_BOOT_F_CLK, KW_CFG_CPU_HZ, 0, 1 },         /* the other flags do not matter */
    { 0xFF,          KW_CFG_CPU_HZ,         1, 1 },
};

static void test_boot_clock(void)
{
    struct kw_boot_info i = usual();
    unsigned n;

    for (n = 0; n < sizeof(clocks) / sizeof(clocks[0]); n++) {
        i.flags = clocks[n].flags;
        i.clk_hz = clocks[n].hz;
        /* A board with a hook sets its clock itself, whatever it finds. */
        CHECK(start_with(&i) == (KW_CFG_BOARD_CLOCK_INIT || clocks[n].fits ? KW_OK : FATAL + 6));
        CHECK(kw_boot_clock_ready() == clocks[n].ready);
    }
}

/* ---- requests -------------------------------------------------------------------------------------- */
static void check_request(const uint8_t *found, uint32_t bits, int taken)
{
    struct kw_boot_info i = usual();
    static const uint8_t empty[12] = { 0x4B, 0x52, 0x51, 0x31, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF };

    (void)boot_stub_reset(&i);
    put_request(found);
    CHECK(start() == KW_OK);
    CHECK(kw_boot_request_bits() == bits);
    CHECK(memcmp(RQ, taken ? empty : found, 12) == 0);
    CHECK(start() == KW_OK && kw_boot_request_bits() == 0);     /* each bit acts once */
}

static void test_boot_request_found(void)
{
    check_request(vector_r1, 0, 1);
    check_request(vector_r2, 0, 0);
    check_request(vector_r3, KW_BOOT_REQ_NO_MODULES, 1);
    check_request(vector_r4, 0, 1);
    check_request(vector_r1_seen, 0, 1);
    check_request(vector_r3_seen, KW_BOOT_REQ_NO_MODULES, 1);
}

static void test_boot_request_written(void)
{
    struct kw_boot_info i = usual();
    uint32_t seed;

    /* Over whatever RAM holds, the bytes of the contract. */
    for (seed = 0; seed < 20; seed++) {
        boot_stub_power_on(seed);
        CHECK(kw_boot_request(KW_BOOT_REQ_TRY_FW(4) | KW_BOOT_REQ_WDT(10), 0) == KW_OK);
        CHECK(memcmp(RQ, vector_r1, 12) == 0);
    }
    put_request(vector_r2);                                 /* not valid: nothing of it is kept */
    CHECK(kw_boot_request(KW_BOOT_REQ_RECOVERY, 0) == KW_OK && memcmp(RQ, vector_r4, 12) == 0);
    CHECK(kw_boot_request(KW_BOOT_REQ_TRY_BL1(1), 0xFFFFFFFFu) == KW_OK);
    CHECK(kw_boot_request(KW_BOOT_REQ_NO_MODULES, 0) == KW_OK && memcmp(RQ, vector_r3, 12) == 0);
    CHECK(kw_boot_request(0, KW_BOOT_REQ_TRY_BL1(3)) == KW_OK && memcmp(RQ, vector_r3_seen, 12) == 0);
    CHECK(kw_boot_request(KW_BOOT_REQ_NO_MODULES, KW_BOOT_REQ_NO_MODULES) == KW_OK && memcmp(RQ, vector_r3_seen, 12) == 0);

    /* Through a reset: the stage before takes its bits, the firmware finds its own, once. */
    CHECK(kw_boot_request(KW_BOOT_REQ_TRY_BL1(1), 0) == KW_OK);
    CHECK(boot_stub_reset(&i) == 0x00010001u && memcmp(RQ, vector_r3_seen, 12) == 0);
    CHECK(start() == KW_OK && kw_boot_request_bits() == KW_BOOT_REQ_NO_MODULES);
    CHECK(boot_stub_reset(&i) == 0 && start() == KW_OK && kw_boot_request_bits() == 0);
    /* A debugger starts the firmware: no block, but the request is as good as ever. */
    CHECK(kw_boot_request(KW_BOOT_REQ_NO_MODULES, 0) == KW_OK);
    KW_BOOT_SHARE->info.crc ^= 1;
    CHECK(boot_stub_reset(NULL) == KW_BOOT_REQ_NO_MODULES && alone(start()) && kw_boot_request_bits() == KW_BOOT_REQ_NO_MODULES);
}

/* KW_BOOT_REQ_TRIAL_SENT stays while the start is a trial, of the firmware or of the loader, and goes in every other. */
static void test_boot_trial(void)
{
    struct kw_boot_info i = usual();
    int fw, bl1;

    for (fw = KW_BOOT_HOW_NONE; fw <= KW_BOOT_HOW_STREAM; fw++) {
        for (bl1 = KW_BOOT_HOW_NONE; bl1 <= KW_BOOT_HOW_STREAM; bl1++) {
            int trial = fw == KW_BOOT_HOW_TRIAL || bl1 == KW_BOOT_HOW_TRIAL;

            i.fw_how = (uint8_t)fw;
            i.bl1_how = (uint8_t)bl1;
            CHECK(kw_boot_request(KW_BOOT_REQ_TRY_FW(4) | KW_BOOT_REQ_WDT(255) | KW_BOOT_REQ_TRIAL_SENT | KW_BOOT_REQ_NO_MODULES,
                                  0xFFFFFFFFu) == KW_OK);
            CHECK(start_with(&i) == KW_OK);
            CHECK(kw_boot_request_bits() == (KW_BOOT_REQ_TRIAL_SENT | KW_BOOT_REQ_NO_MODULES));
            CHECK(KW_BOOT_SHARE->req.cmd == (trial ? KW_BOOT_REQ_TRIAL_SENT : 0u));
            CHECK(KW_BOOT_SHARE->req.magic == KW_BOOT_REQ_MAGIC && KW_BOOT_SHARE->req.check == ~KW_BOOT_SHARE->req.cmd);
            CHECK(kw_boot_trial_pending() == trial);
            CHECK(start_with(&i) == KW_OK && kw_boot_trial_pending() == trial);
            kw_boot_trial_end();                                /* confirmed: the state is over, what was started is not */
            CHECK(kw_boot_trial_pending() == 0 && kw_boot_info()->fw_how == fw && kw_boot_info()->bl1_how == bl1);
            i.fw_how = i.bl1_how = KW_BOOT_HOW_CONFIRMED;       /* the trial came back: the old image finds the bit, once */
            CHECK(start_with(&i) == KW_OK && kw_boot_request_bits() == (trial ? KW_BOOT_REQ_TRIAL_SENT : 0u));
            CHECK(start_with(&i) == KW_OK && kw_boot_request_bits() == 0);
        }
    }
    /* Without a valid block nobody knows of a trial, not even when the start before was one. */
    i.fw_how = KW_BOOT_HOW_TRIAL;
    CHECK(start_with(&i) == KW_OK && kw_boot_trial_pending() == 1);
    CHECK(kw_boot_request(KW_BOOT_REQ_TRIAL_SENT, 0) == KW_OK);
    KW_BOOT_SHARE->info.version = 7;
    CHECK(alone(start()) && KW_BOOT_SHARE->req.cmd == 0);
}

/* ---- RAM ------------------------------------------------------------------------------------------- */
/* The relay word, the block of the loader, the gates and what lies behind belong to others. */
static void test_boot_rest_untouched(void)
{
    struct kw_boot_info i = usual();
    uint32_t before[BOOT_STUB_WORDS], n;
    int wrong = 0;

    i.fw_how = KW_BOOT_HOW_TRIAL;
    boot_stub_power_on(99);
    (void)boot_stub_reset(&i);
    memcpy(before, boot_stub_ram, sizeof(before));
    CHECK(kw_boot_request(KW_BOOT_REQ_NO_MODULES | KW_BOOT_REQ_TRIAL_SENT, 0) == KW_OK && start() == KW_OK);
    for (n = 0; n < BOOT_STUB_WORDS; n++)
        wrong += (n < 9 || n > 11) && boot_stub_ram[n] != before[n];
    CHECK(wrong == 0);
    memset(boot_stub_ram, 0, sizeof(boot_stub_ram));        /* what the firmware knows is in its own RAM */
    boot_stub_seal(&i);
    CHECK(kw_boot_info() != NULL && memcmp(kw_boot_info(), &i, sizeof(i)) == 0 && kw_boot_cores() == USED(CPUS));
}

static void test_boot_reset(void)
{
    int how = setjmp(away);

    if (!how) {
        armed = 1;
        kw_boot_reset();
    }
    CHECK(how == RESET + KW_CFG_STORAGE);                   /* synced once, before the reset */
}

/* ---- vectors.h ------------------------------------------------------------------------------------- */
static uint32_t word(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* A slip in the typed bytes of an image would send the tests of the packing tool and of the updater after a ghost. */
static void test_vectors_of_images(void)
{
    static const uint8_t *const headers[] = { vector_e1, vector_e2, vector_e6, vector_e7, vector_e8 };
    unsigned n;

    for (n = 0; n < sizeof(headers) / sizeof(headers[0]); n++) {
        CHECK(kw_crc32(0, headers[n], 124) == word(headers[n] + 124));
        if (headers[n] != vector_e7)                        /* its payload is not printed */
            CHECK(kw_crc32(0, headers[n] == vector_e2 ? vector_e2_payload : vector_e1_payload, 16) == word(headers[n] + 44));
    }
    CHECK((word(vector_e1_confirm) ^ word(vector_e1 + 124)) == 0x4B4F4B4Fu);
    CHECK((word(vector_e2_confirm) ^ word(vector_e2 + 124)) == 0x4B4F4B4Fu);
    CHECK((word(vector_e9_state + 16) ^ word(vector_e1 + 124)) == 0x4C495254u);
    CHECK((word(vector_e9_state + 32) ^ word(vector_e1 + 124)) == 0x44495254u);
}

KW_TESTS_BEGIN
    KW_TEST(test_boot_vectors)
    KW_TEST(test_boot_every_bit)
    KW_TEST(test_boot_no_block)
    KW_TEST(test_boot_cores)
    KW_TEST(test_boot_clock)
    KW_TEST(test_boot_request_found)
    KW_TEST(test_boot_request_written)
    KW_TEST(test_boot_trial)
    KW_TEST(test_boot_rest_untouched)
    KW_TEST(test_boot_reset)
    KW_TEST(test_vectors_of_images)
KW_TESTS_END
