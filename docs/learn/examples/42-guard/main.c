#include <kw/app.h>
#include <kw/blockdev.h>
#include <kw/guard.h>
#include "test_host.h"

static kw_ramdisk_t disk;
static uint8_t mem[3 * 64];  /* 앞 두 블록만 디스크로 쓰고 뒤의 바이트는 감시한다. */

static int check(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    kw_blockdev_t *d = &disk.dev;
    struct kw_guard_trip record;
    uint8_t out = 0;
    if (kw_ramdisk_init(&disk, mem, sizeof mem, 64, 2) != KW_OK || d->erase(d->ctx, 0) != KW_OK)
        test_exit(1);
    int first = d->erase(d->ctx, 2);
    int latched = kw_guard_latched();
    (void)kw_printf("입구 거절=%d, 쓰기 차단=%d\n", first, latched);

    /* 실습용 RAM 디스크에만 오류를 넣는다. 마지막 검사용 크기는 그대로 둔다. */
    d->block_count = 3;
    int last = d->erase(d->ctx, 2);
    d->block_count = 2;
    kw_guard_get(&record);
    int erase = d->erase(d->ctx, 0);
    int read = d->read(d->ctx, 0, 0, &out, 1);
    (void)kw_printf("최종 거절=%d, 위치=%u, 시작=%lu, 길이=%lu\n", last, (unsigned)record.site,
                    (unsigned long)record.start, (unsigned long)record.count);
    (void)kw_printf("쓰기 차단=%u, 정상 범위 지우기=%d, 읽기=%d, 값=%u\n",
                    (unsigned)record.latched, erase, read, (unsigned)out);

    if (first != KW_EINVAL || latched || last != KW_EGUARD || record.trips != 1 ||
        record.site != KW_GUARD_SITE_RAMDISK || record.start != 128 || record.count != 64 ||
        !record.latched || erase != KW_EGUARD || read != KW_OK || out != 255 || mem[128] != 0)
        test_exit(2);
    test_exit(0);
}

KW_APP("guard", 1, check, 1024, 4);
