/* The two range checks of the eMMC subsystem as 32-bit code, against the same questions in 64 bits: the host runs them with more
 * judges (tests/drivers/mmc/test_emmc_guard.c). No controller and no device: whoever sends a command here has lost. Without a
 * kernel, from main(). */
#include <string.h>
#include "../../harness/kw_sweep.h"
#include "../kernel/test_image.h"
#include "../../../subsys/emmc/kw_emmc.c"       /* compiled here: this board has no eMMC host, and nobody else may use its functions */

/* The runner reads these. */
KW_USED volatile uint32_t failed_at, asked, refused, done;

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

/* In place of drivers/mmc/mmc_core.c: whoever comes here has lost. */
int kw_mmc_owner_request(const struct kw_device *h, struct kw_mmc_req *req) { (void)h; (void)req; bad(__LINE__); return KW_EIO; }
int kw_mmc_owner_set_ios(const struct kw_device *h, const struct kw_mmc_ios *ios) { (void)h; (void)ios; bad(__LINE__); return KW_EIO; }
int kw_mmc_owner_hw_reset(const struct kw_device *h) { (void)h; bad(__LINE__); return KW_EIO; }
int kw_mmc_host_lock(const struct kw_device *h) { (void)h; bad(__LINE__); return KW_EIO; }
void kw_mmc_host_unlock(const struct kw_device *h) { (void)h; bad(__LINE__); }
static int busy(const struct kw_device *h) { (void)h; bad(__LINE__); return 0; }
static const struct kw_mmc_ops ops = { .card_busy = busy };
static struct kw_mmc_host host;
static struct kw_devstate state;
static const struct kw_driver driver;
static const struct kw_device dev = { &ops, NULL, &host, &state, &driver };

static void check(uint32_t sector, uint32_t size, uint32_t boot)
{
    static struct kw_sweep_set blocks, counts;
    struct kw_emmc_card *c = &host.card;
    uint32_t area, i, j;

    c->state = KW_EMMC_ST_READY;
    c->flags = (uint8_t)sector;
    c->shift = sector ? 0u : 9u;
    c->sec_count = size;
    c->boot_blocks = boot;
    kw_seal_set(&c->top_user, size);
    kw_seal_set(&c->top_boot, boot);
    for (area = 0; area < 4u; area++) {
        const uint32_t limit = area == 0u ? size : area < 3u ? boot : 0u;

        c->area = (uint8_t)area;
        kw_sweep_edges(&blocks, limit, 8);
        kw_sweep_wraps(&blocks, 512);
        kw_sweep_edges(&counts, limit, 8);
        kw_sweep_wraps(&counts, 512);
        for (i = 0; i < blocks.n; i++)
            for (j = 0; j < counts.n; j++, asked++) {
                const uint32_t b = blocks.v[i], n = counts.v[j];
                const int in = limit != 0u && kw_sweep_in(b, n, limit);
                uint32_t arg = 1;

                if (area < 3u)
                    MUST(kw_emmc_enter(&dev, area, b, n) == (in ? KW_OK : KW_EINVAL));
                if (in && n != 0u) {
                    MUST(kw_emmc_issue(&dev, area, b, n, 0xFFFFFFFFu, &arg) == KW_OK);
                    MUST(arg == (sector ? b : (uint32_t)((uint64_t)b * 512u)) && (sector || (uint64_t)b * 512u >> 32 == 0u));
                    MUST(kw_emmc_issue(&dev, area, b, n, n - 1u, &arg) == KW_EGUARD);
                    MUST(kw_emmc_issue(&dev, area ^ 1u, b, n, n, &arg) == KW_EGUARD);
                } else {
                    MUST(kw_emmc_issue(&dev, area, b, n, 0xFFFFFFFFu, &arg) == KW_EGUARD && arg == 1u);
                    refused++;
                }
            }
    }
}

int main(void)
{
    uint32_t arg = 1;

    state.state = KW_DEV_READY;
    check(KW_EMMC_F_SECTOR, 30535680u, 1024);
    check(KW_EMMC_F_SECTOR, 0xFFFFFFFFu, 255u * 256u);
    check(KW_EMMC_F_SECTOR, 1, 0);
    check(0, 0x400000u, 256);
    check(0, 0x800000u, 0);
    kw_seal_set(&host.card.top_user, 0xFFFFFFFFu);      /* wrong and whole: 32 bits of byte address are 32 */
    host.card.area = 0;
    MUST(kw_emmc_issue(&dev, 0, 0x800000u, 1, 1, &arg) == KW_EGUARD && kw_emmc_issue(&dev, 0, 0x7FFFFFu, 2, 2, &arg) == KW_EGUARD);
    host.card.top_user.v = 0x800000u;
    MUST(kw_emmc_issue(&dev, 0, 0, 1, 1, &arg) == KW_EGUARD && arg == 1u);
    done = 1;
    if (done)                                   /* always; the compiler does not know it */
        finish(0);
    kw_kernel_start();                          /* not reached: refers to the kernel */
    return 0;
}
