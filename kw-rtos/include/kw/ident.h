/* kw-rtos: who this image is. KW_CFG_IMAGE_INFO=1 puts 28 bytes of facts and the build id of the linker into the image, one
 * behind the other, where a tool finds them in the ELF file, in the .bin and in the RAM of a chip. */
#ifndef KW_IDENT_H
#define KW_IDENT_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_version.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KW_IMAGE_INFO_MAGIC     0x4949574Bu /* bytes 4B 57 49 49, "KWII" */
/* Bits of kw_image_info.flags. */
#define KW_IMAGE_F_DIRTY        0x0001u     /* built from a work tree with changes */
#define KW_IMAGE_F_PLACEHOLDER  0x0002u     /* the devicetree says kw,placeholder: numbers of a chip that nobody has checked */
#define KW_IMAGE_F_NO_SOURCE    0x0004u     /* no commit id was available at build time */

/* The facts of a build: 28 bytes, little endian, in section .kw_info. The note with the build id, 36 bytes, follows. */
struct kw_image_info {
    uint32_t magic;                 /*  0  KW_IMAGE_INFO_MAGIC */
    uint8_t  size;                  /*  4  28 */
    uint8_t  cpu;                   /*  5  KW_CPU_KIND_* of the build (kw/cpu_kind.h) */
    uint16_t flags;                 /*  6  KW_IMAGE_F_* */
    uint32_t kw_version;            /*  8  KW_VERSION_NUMBER */
    uint32_t image_version;         /* 12  KW_CFG_BOOT_VERSION: the version field of the image header */
    uint32_t source_id;             /* 16  first 8 hex digits of the commit id as a number; 0 unknown */
    uint16_t chip_id;               /* 20  chip id of the build; 0: the board has no boot ids */
    uint16_t board_id;              /* 22  board id of the build */
    uint32_t tick_hz;               /* 24  KW_CFG_TICK_HZ: what a tick in a line of the log or of the command status means */
};

#if KW_CFG_IMAGE_INFO
/* The block of this image, defined by component diag. Constant: any context, fault handlers included. */
extern const struct kw_image_info kw_image_info;
/* The 20 bytes of the build id, a symbol of the linker script. */
extern const uint8_t __kw_build_id[20];
/* The 20 bytes of the GNU build id of this image. Any context, fault handlers included. */
static inline const uint8_t *kw_build_id(void) { return __kw_build_id; }
struct kw_mline;
/* Writes the machine line that names this image, "$KV,..." with its line feed, into *m (kw/mline.h; the image needs component
 * mline and crc). The fields: kw_version, image_version, the first and the second four bytes of the build id, source_id, flags,
 * chip_id << 16 | board_id, cpu, tick_hz. Returns the number of characters in m->buf. Any context. */
uint32_t kw_ident_line(struct kw_mline *m);
/* The first four bytes of the build id as a number whose hex text is that of the first 8 digits of the id; 0 without
 * KW_CFG_IMAGE_INFO. Any context, fault handlers included. */
static inline uint32_t kw_build_word(void)
{
    return ((uint32_t)__kw_build_id[0] << 24) | ((uint32_t)__kw_build_id[1] << 16) |
           ((uint32_t)__kw_build_id[2] << 8) | __kw_build_id[3];
}
#else
static inline uint32_t kw_build_word(void) { return 0u; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_IDENT_H */
