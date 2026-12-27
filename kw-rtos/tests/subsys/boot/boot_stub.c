/* See boot_stub.h.
 * boot_stub.h 참조. */
#include <stddef.h>
#include "boot_stub.h"
#include <kw/crc.h>

uint32_t boot_stub_ram[BOOT_STUB_WORDS];

void boot_stub_power_on(uint32_t seed)
{
    uint32_t i;

    for (i = 0; i < BOOT_STUB_WORDS; i++) {
        seed = seed * 1664525u + 1013904223u;
        boot_stub_ram[i] = seed;
    }
}

void boot_stub_seal(struct kw_boot_info *info)
{
    info->crc = kw_crc32(0, info, offsetof(struct kw_boot_info, crc));
}

uint32_t boot_stub_reset(const struct kw_boot_info *info)
{
    struct kw_boot_req *rq = &KW_BOOT_SHARE->req;
    uint32_t cmd = 0;

    KW_BOOT_SHARE->vectors = 0;
    if (rq->magic == KW_BOOT_REQ_MAGIC && rq->check == ~rq->cmd) {
        cmd = rq->cmd;
        rq->cmd &= ~0xFFu;              /* these bits act in one start; the seconds stay for a loader
                                         * 이 비트는 한 번 기동할 때만 적용한다. 초 단위 값은 로더에 남겨 둔다. */
        rq->check = ~rq->cmd;
    } else {
        rq->magic = 0;
    }
    if (info) {
        KW_BOOT_SHARE->info = *info;
        boot_stub_seal(&KW_BOOT_SHARE->info);
    }
    return cmd;
}
