/* The identity of the image (kw/ident.h) and the command version.
 * 이미지 식별 정보(kw/ident.h)와 version 명령이다. */
#include "diag.h"
#include <kw/cpu_kind.h>
#include <kw/ident.h>
#include <kw/kw_err.h>
#include <kw/mline.h>
#if KW_CFG_SIM_BUS                      /* a host program: no commit is looked up, and its object format may have no such section
                                         * 호스트 프로그램은 커밋을 조회하지 않고 객체 형식에 해당 섹션이 없을 수 있다 */
#define KW_SOURCE_ID    0u
#define KW_SOURCE_FLAGS KW_IMAGE_F_NO_SOURCE
#define INFO_SECTION
#else
#include "kw_build_info.h"              /* made in every build: cmake/script/source_id.cmake
                                         * 빌드할 때마다 cmake/script/source_id.cmake에서 만든다 */
#define INFO_SECTION    __attribute__((section(".kw_info"), used))
#endif
#ifndef KW_BOOT_CHIP_ID                 /* a board without boot ids: both or none
                                         * 부팅 ID가 없는 보드다. 둘 다 있거나 둘 다 없어야 한다. */
#define KW_BOOT_CHIP_ID  0u
#define KW_BOOT_BOARD_ID 0u
#endif
#ifdef KW_DT_PLACEHOLDER
#define PLACEHOLDER KW_IMAGE_F_PLACEHOLDER
#else
#define PLACEHOLDER 0u
#endif

_Static_assert(sizeof(struct kw_image_info) == 28, "tools read this layout, and the build id follows it");
_Static_assert((KW_SOURCE_FLAGS & ~(KW_IMAGE_F_DIRTY | KW_IMAGE_F_NO_SOURCE)) == 0, "KW_SOURCE_FLAGS: not a flag of the sources");

const struct kw_image_info kw_image_info INFO_SECTION = {
    .magic = KW_IMAGE_INFO_MAGIC,
    .size = (uint8_t)sizeof(struct kw_image_info),
    .cpu = KW_CPU_KIND,
    .flags = (uint16_t)(KW_SOURCE_FLAGS | PLACEHOLDER),
    .kw_version = KW_VERSION_NUMBER,
    .image_version = KW_CFG_BOOT_VERSION,
    .source_id = KW_SOURCE_ID,
    .chip_id = KW_BOOT_CHIP_ID,
    .board_id = KW_BOOT_BOARD_ID,
    .tick_hz = KW_CFG_TICK_HZ,
};

/* The $KV line.
 * $KV 행이다. */
uint32_t kw_ident_line(struct kw_mline *m)
{
    const struct kw_image_info *info = &kw_image_info;
    const uint8_t *id = kw_build_id();

    kw_mline_begin(m, 'V');
    kw_mline_hex(m, info->kw_version);
    kw_mline_hex(m, info->image_version);
    kw_mline_hex(m, kw_build_word());
    kw_mline_hex(m, (uint32_t)id[4] << 24 | (uint32_t)id[5] << 16 | (uint32_t)id[6] << 8 | id[7]);
    kw_mline_hex(m, info->source_id);
    kw_mline_hex(m, info->flags);
    kw_mline_hex(m, (uint32_t)info->chip_id << 16 | info->board_id);
    kw_mline_hex(m, info->cpu);
    kw_mline_hex(m, info->tick_hz);
    return kw_mline_end(m);
}

#if KW_CFG_DIAG_SHELL
/* The command status calls it, too: a sample begins with the line.
 * status 명령에서도 호출한다. 이 행부터 표본이 시작된다. */
int kw_diag_cmd_version(kw_shell_t *sh, int argc, char **argv)
{
    struct kw_mline m;

    (void)argc;
    (void)argv;
    kw_shell_write(sh, m.buf, kw_ident_line(&m));
    return KW_OK;
}
#endif
