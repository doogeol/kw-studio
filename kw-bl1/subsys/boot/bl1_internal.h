/* Internal bridge from a verified product record to the common loader. */
#ifndef KW_BL1_INTERNAL_H
#define KW_BL1_INTERNAL_H
#include <kw/boot_policy.h>

struct cand {
    struct kw_img_hdr h;                /* the header as it was checked: no field is read from the medium twice
                                         * 검사한 그대로의 헤더다. 매체에서 같은 필드를 두 번 읽지 않는다. */
    uint8_t conf, rank, mark;           /* rank: 0 unusable, 1 unconfirmed, 2 confirmed, 3 on trial; mark: tried word to set
                                         * rank는 0 사용 불가, 1 미확정, 2 확정, 3 시험 중이다. mark는 설정할 시도 표시 워드다. */
};

/* Bytes of the 512-byte blocks that hold x bytes; the callers bound x first, so it does not wrap.
 * x바이트를 담는 512바이트 블록들의 총 바이트 수다. 호출자가 먼저 x의 범위를 제한해 값이 넘치지 않는다. */
#define RND(x) (((uint32_t)(x) + 511u) & ~511u)

/* Both wire formats use the same payload checks. Only the location of
 * the signature differs. Products place it directly after the last byte. */
static inline __attribute__((always_inline)) uint32_t verify_payload(const struct kw_img_hdr *h, uint8_t *p, uint32_t sig_at)
{
    (void)sig_at;
    if (kw_crc32(p, h->payload_size) != h->payload_crc)
        return KW_RJ_PAYLOAD_CRC;
    if (KW_CFG_BL1_SIG_REQUIRED && !h->sig_size)
        return KW_RJ_SIGNATURE;
    if (bl1_sig_check(h, p, p + sig_at))
        return KW_RJ_SIGNATURE;
    return 0;
}

#if defined(board_boot_policy) || defined(KW_BOARD_HAS_MAIN)
uint32_t bl1_fetch(uint32_t slot, const struct kw_img_hdr *h, uint32_t offset, uint8_t *p, uint32_t total);
uint32_t bl1_start_decoded(uint32_t slot, struct cand *c, uint32_t offset);
#endif
#endif
