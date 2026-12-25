/* The eMMC subsystem and a host driver as machine code, on the real kernel: tests/emu/kernel/run_emmc.py attaches the C models of
 * the controller and of the device, plants faults between the stages and reads the results below.
 *
 * A Cortex-M0 has no unaligned word access: the buffers of stage 1 and 3 start at an odd address. */
#include "../kernel/test_image.h"
#include "devicetree_generated.h"
#include <kw/emmc.h>
#include <kw/guard.h>

FATAL_ENDS_THE_RUN

#define BLOCKS 3u
#define MUST(c) do { if (!(c)) finish(0x100u + __LINE__); } while (0)

/* For the runner. stage: 1 attached; 2 written and read back; it sets 3, and the program reads again. */
KW_USED volatile uint32_t stage;
KW_USED volatile uint32_t used_attach, used_transfer, used_recovery;    /* bytes of stack below the call */
KW_USED uint8_t out[BLOCKS * 512u + 4u], in[BLOCKS * 512u + 4u];
KW_USED uint8_t aligned[8u * 512u] __attribute__((aligned(32)));

/* Attach has a buffer of 512 bytes and polls, so the handler runs on this stack, too. */
#define PROBE_STACK 1280u
#define USER_STACK  896u
static kw_thread_t probe_thread, user_thread;
static uint32_t probe_stack[PROBE_STACK / 4u] TEST_STACK, user_stack[USER_STACK / 4u] TEST_STACK;

/* Bytes of the stack that were used so far below the frame of the caller. */
static __attribute__((noinline)) uint32_t used(kw_thread_t *t, const uint32_t *stack, uint32_t size)
{
    uintptr_t here = (uintptr_t)__builtin_frame_address(0);

    return size - kw_thread_stack_unused(t) - (uint32_t)((uintptr_t)stack + size - here);
}

static void fill(uint8_t *p, uint32_t n, uint32_t seed)
{
    uint32_t i;

    for (i = 0; i < n; i++)
        p[i] = (uint8_t)(i * 7u + (i >> 8) * 13u + seed);
}

static int same(const uint8_t *p, uint32_t n, uint32_t seed)
{
    uint32_t i;

    for (i = 0; i < n; i++)
        if (p[i] != (uint8_t)(i * 7u + (i >> 8) * 13u + seed))
            return 0;
    return 1;
}

static void user(void *arg)
{
    const struct kw_device *dev = KW_DT_ALIAS_MMC0;
    struct kw_emmc_info info;
    uint32_t i;

    (void)arg;
    fill(out + 1, BLOCKS * 512u, 1);
    MUST(kw_emmc_write(dev, KW_EMMC_AREA_USER, 100, out + 1, BLOCKS) == KW_OK);
    MUST(kw_emmc_read(dev, KW_EMMC_AREA_USER, 100, in + 3, BLOCKS) == KW_OK && same(in + 3, BLOCKS * 512u, 1));
    MUST(in[2] == 0u && in[BLOCKS * 512u + 3u] == 0u);
    fill(aligned, sizeof aligned, 2);                   /* by DMA, where the image has it */
    MUST(kw_emmc_write(dev, KW_EMMC_AREA_BOOT1, 8, aligned, 8) == KW_EPERM);    /* closed for writing until somebody opens it */
    for (i = 0; i < KW_DT_NUM_GUARDS; i++)
        MUST(kw_guard_open(i, KW_GUARD_KEY(i)) == KW_OK);
    MUST(kw_emmc_write(dev, KW_EMMC_AREA_BOOT1, 8, aligned, 8) == KW_OK);
    for (i = 0; i < sizeof aligned; i++)
        aligned[i] = 0;
    MUST(kw_emmc_read(dev, KW_EMMC_AREA_BOOT1, 8, aligned, 8) == KW_OK && same(aligned, sizeof aligned, 2));
    MUST(kw_emmc_get_info(dev, &info) == KW_OK && info.clock_hz == 52000000u && info.bus_width == 8u);
    MUST(((info.flags & KW_EMMC_F_SECTOR) != 0u) && info.sec_count == 30535680u);
    used_transfer = used(&user_thread, user_stack, USER_STACK);
    stage = 2;
    while (stage != 3u)
        (void)kw_thread_sleep(1);
    fill(in, sizeof in, 9);                             /* the first three attempts are disturbed: the device starts anew */
    MUST(kw_emmc_read(dev, KW_EMMC_AREA_USER, 100, in + 1, BLOCKS) == KW_OK && same(in + 1, BLOCKS * 512u, 1));
    used_recovery = used(&user_thread, user_stack, USER_STACK);
    MUST(kw_pm_suspend() == KW_OK && kw_emmc_read(dev, KW_EMMC_AREA_USER, 100, in, 1) == KW_ENODEV);
    finish(0);
}

static void probe(void *arg)
{
    (void)arg;
    MUST(kw_dev_init(1) == 0 && kw_dev_is_ready(KW_DT_ALIAS_MMC0));
    used_attach = used(&probe_thread, probe_stack, PROBE_STACK);
    stage = 1;
    MUST(kw_thread_create(&user_thread, "user", user, NULL, user_stack, sizeof user_stack, 6, KW_AFFINITY_ANY) == KW_OK);
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_dev_init(0) == 0);
    MUST(kw_thread_create(&probe_thread, "probe", probe, NULL, probe_stack, sizeof probe_stack, 5, KW_AFFINITY_ANY) == KW_OK);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
