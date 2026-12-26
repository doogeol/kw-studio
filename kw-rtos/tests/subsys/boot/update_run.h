/* The firmware of the update tests: the updater itself, compiled into the test, so that a reset can bring its variables back to
 * their first state, and the calls that the tests share. Under it lie the real partition layer and, for the NOR flash, the real
 * class and driver with a model of the chip. */
#ifndef UPDATE_RUN_H
#define UPDATE_RUN_H

#include <stdlib.h>
#include "update_world.h"

static uint32_t test_board = 1;                     /* what the hook kw_board_boot_id() answers */
#undef KW_BOOT_BOARD_ID
#define KW_BOOT_BOARD_ID test_board
/* What somebody else would call, not the updater. */
static __attribute__((unused)) int part_write(const struct kw_partition *p, uint32_t unit, const void *buf, uint32_t count) { return kw_part_write(p, unit, buf, count); }
static __attribute__((unused)) int part_erase(const struct kw_partition *p, uint32_t unit, uint32_t count) { return kw_part_erase(p, unit, count); }
#define kw_part_read  t_read
#define kw_part_write t_write
#define kw_part_erase t_erase
#define kw_part_sync  t_sync
#ifdef UPDATE_DEFECT                                /* a negative control: the copy with a planted defect (CMakeLists.txt) */
#include "kw_update_defect.c"
#else
#include "../../../subsys/boot/kw_update.c"
#endif

static struct kw_update u;
static jmp_buf at_reset;
static uint32_t resets;
static int locked_at_reset;                         /* nobody can write to a slot between a trial word and its reset */

void kw_arch_reset(void)
{
    resets++;
    locked_at_reset = lock.owner != NULL;
    longjmp(at_reset, 1);
}

void kw_fatal_hook(int code, kw_thread_t *thread)
{
    printf("fatal %d\n", code);
    (void)thread;
    exit(1);
}

static uint32_t fuse[3];                            /* anti-rollback floors by image type */
static uint32_t raises;
#if KW_CFG_BOOT_ROLLBACK
uint32_t kw_soc_rollback_get(uint32_t type) { return fuse[type]; }
int kw_soc_rollback_raise(uint32_t type, uint32_t level)
{
    CHECK(level > fuse[type] && (get_words(type == 1u ? handed.bl1_slot : handed.fw_slot) & CONFIRM));    /* never before */
    fuse[type] = level;
    raises++;
    return KW_OK;
}
#endif

/* ---- starts ---- */
/* The firmware begins: variables as after a reset. */
static int start(void)
{
    int r;

    kw_guard_open_bits = 0;
    memset(&upd, 0, sizeof upd);
    kw_mutex_init(&lock);
    memset(&u, 0xA5, sizeof u);
    bad_slot = bad_times = lose = deny = 0;
    CHECK(kw_boot_init() == KW_OK);
    r = kw_update_init();
    CHECK(open_slots() == 0u);
    return r;
}
static int boot(uint32_t reason, uint32_t slot)
{
    CHECK(loaders(reason) == slot);
    return start();
}
/* After the power has come back: no request. */
static int power_on(uint32_t slot)
{
    boot_stub_power_on(slot + 77u);
    return boot(KW_BOOT_RESET_POWER, slot);
}
/* An information block that no loader of this test makes. */
static int start_as(uint32_t medium, uint32_t bl1, uint32_t bl1_how, uint32_t fw, uint32_t fw_how)
{
    memset(&handed, 0, sizeof handed);
    handed.version = 1;
    handed.rom = 0x4B010001u;
    handed.medium = (uint8_t)medium;
    handed.cores = 1;
    handed.bl1_slot = (uint8_t)bl1;
    handed.bl1_how = (uint8_t)bl1_how;
    handed.bl1_version = bl1_how ? 3 : 0;
    handed.fw_slot = (uint8_t)fw;
    handed.fw_how = (uint8_t)fw_how;
    boot_stub_reset(&handed);
    return start();
}
/* kw_update_trial() up to the reset: 1, or its error. */
static int trial(uint32_t slot, uint32_t seconds)
{
    static volatile int r;

    r = 1;
    if (setjmp(at_reset) == 0)
        r = kw_update_trial(slot, seconds);
    else
        CHECK(locked_at_reset);
    CHECK(open_slots() == 0u);
    return r;
}
static struct kw_update_slot look_at(uint32_t slot)
{
    struct kw_update_slot s;

    memset(&s, 0xA5, sizeof s);
    CHECK(kw_update_slot(slot, &s) == KW_OK && s.slot == slot && open_slots() == 0u);
    return s;
}
static uint32_t state(uint32_t slot) { return look_at(slot).state; }

/* Hands the file over in pieces and finishes; the first error. */
static int send(uint32_t chunk)
{
    uint32_t at, n;
    int r;

    for (at = 0; at < file_len; at += n) {
        n = file_len - at < chunk ? file_len - at : chunk;
        r = kw_update_write(&u, file + at, n);
        CHECK(open_slots() == 0u);                          /* between two pieces, and behind an error */
        if (r != KW_OK) {
            CHECK(kw_update_finish(&u) == KW_EINVAL);       /* the error has ended the update */
            return r;
        }
    }
    CHECK(u.pos == file_len && u.total == file_len);
    r = kw_update_finish(&u);
    CHECK(open_slots() == 0u);
    return r;
}
static int install(uint32_t type, uint32_t flags, uint32_t chunk)
{
    int r = kw_update_begin(&u, type, flags);

    return r != KW_OK ? r : send(chunk);
}
/* The state word that an installation without KW_UPDATE_F_CONFIRMED leaves (contract 4.2), and the state of the slot. None if nothing
 * can try the image: the ROM loads it, and the RAM does not keep the request. */
static __attribute__((unused)) uint32_t word_left(uint32_t type)
{
    return KW_CFG_BOOT_NO_RETAINED_RAM && (type == 1u || handed.bl1_how == 0u) ? 0u : TRIAL;
}
static __attribute__((unused)) uint32_t state_left(uint32_t type) { return word_left(type) ? KW_UPD_PENDING : KW_UPD_NEW; }
/* What finish must leave in the slot: the file, with nothing but 0xFF between header and payload, and these state words. */
static int holds_file(uint32_t slot, uint32_t words)
{
    const uint8_t *p = raw(slot);
    uint32_t i;

    for (i = 128; i < 1024u; i++)
        if (p[i] != 0xFFu && !(i >= 512u && i < 608u && (i % 16u) < 4u && ((words >> ((i - 512u) / 16u)) & 1u)))
            return 0;
    return memcmp(p, file, 128) == 0 && get_words(slot) == words && memcmp(p + 4096, file + 4096, file_len - 4096u) == 0;
}

/* Bus, chip and devices, as the start code leaves them. */
static void set_up(void)
{
    kw_sim_bus_reset();
    kw_stub_reset();
#if NOR
    {
        const struct kw_sim_model_cfg cfg = { .param = { nor_chip_find(UPDATE_NOR_PART) }, .link = { nor_bytes } };

        spi_world_map(&kw_sim_host_env);
        nor_chip_init(&hw, &kw_sim_host_env, &cfg);
        xspi_model_attach(&spi_hw[0], 0, &hw.pins);
    }
#endif
    CHECK(kw_dev_init(0) == 0);
    kw_stub_start();
    CHECK(kw_dev_init(1) == 0);
    boot_stub_power_on(1);
}
#endif /* UPDATE_RUN_H */
