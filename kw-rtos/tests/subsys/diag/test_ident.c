/* The identity of the image and the $KV line of the command version, field by field.
 * 이미지 식별 정보와 version 명령의 $KV 줄을 필드별로 확인한다. */
#include <stdio.h>
#include <kw/cpu_kind.h>
#include <kw/crc.h>
#include <kw/diag.h>
#include <kw/ident.h>
#include <kw/kw_shell.h>
#include "kw_test.h"

static char out[256];
static uint32_t out_len, writes;

static void put(void *ctx, char c)
{
    (void)ctx;
    if (out_len < sizeof(out) - 1u)
        out[out_len++] = c;
    out[out_len] = '\0';
}

static void put_all(void *ctx, const char *text, uint32_t len)
{
    writes++;
    while (len--)
        put(ctx, *text++);
}

static void test_block(void)
{
    const uint8_t *raw = (const uint8_t *)&kw_image_info;

    CHECK(sizeof(kw_image_info) == 28 && raw[0] == 0x4B && raw[1] == 0x57 && raw[2] == 0x49 && raw[3] == 0x49);
    CHECK(kw_image_info.size == 28 && kw_image_info.cpu == KW_CPU_KIND_HOST);
    CHECK(kw_image_info.kw_version == KW_VERSION_NUMBER && kw_image_info.image_version == 0xFEDCBA98u);
    CHECK(kw_image_info.tick_hz == KW_CFG_TICK_HZ);
    CHECK(kw_image_info.source_id == 0 && (kw_image_info.flags & KW_IMAGE_F_NO_SOURCE) != 0);
}

static void test_version(void)
{
    static kw_shell_t shell;
    const kw_shell_io_t io = { .putc = put, .write = put_all };
    const struct kw_image_info *info = &kw_image_info;
    char line[16] = "version", want[160];
    int n;

    (void)kw_diag_init();
    kw_shell_init(&shell, &io);
    out_len = writes = 0;
    CHECK(kw_shell_exec(&shell, line) == KW_OK);
    n = snprintf(want, sizeof(want), "$KV,%x,fedcba98,1d010203,4050607,0,%x,%x,7f,%x", (unsigned)KW_VERSION_NUMBER,
                 (unsigned)info->flags, (unsigned)info->chip_id << 16 | info->board_id, (unsigned)KW_CFG_TICK_HZ);
    n += snprintf(want + n, sizeof(want) - (size_t)n, "*%04x\n", (unsigned)(kw_crc32(0, want + 1, (uint32_t)n - 1u) & 0xFFFFu));
    CHECK(strcmp(out, want) == 0);
    CHECK(writes == 1 && out_len == (uint32_t)n);           /* one piece, without a carriage return
                                                             * 캐리지 리턴 없이 한 덩어리로 보낸다 */
}

KW_TESTS_BEGIN
    KW_TEST(test_block)
    KW_TEST(test_version)
KW_TESTS_END
