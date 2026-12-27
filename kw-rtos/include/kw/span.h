/**
 * @file
 * \~english @brief kw-rtos: ranges of storage and memory that cannot wrap around, and a limit that is stored twice.
 *
 *           Every check of storage code is made of these functions. None of them forms a sum or a product before it is known to
 *           fit, so a start or a count from anywhere may be passed. No state, no kernel, any context.
 * \~korean  @brief kw-rtos에서 값이 넘쳐 돌아가지 않는 저장 장치와 메모리 범위, 두 번 저장하는 한도를 다룬다.
 *           저장 장치 코드의 모든 검사는 이 함수들로 구성된다. 범위에 들어감을 확인하기 전에는 합이나 곱을 구하지 않으므로 어디서
 *           받은 시작값이나 개수든 넘길 수 있다. 상태와 커널이 필요 없고 모든 문맥에서 쓴다.
 */
#ifndef KW_SPAN_H
#define KW_SPAN_H

#include <stddef.h>
#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief 1 if [start, start + count) lies in [0, limit).
 *           The sum is never formed. count 0 is inside for start <= limit.
 * \~korean  @brief [start, start + count)가 [0, limit) 안에 있으면 1이다.
 *           합은 계산하지 않는다. count가 0이면 start <= limit일 때 범위 안이다.
 */
static inline int kw_span_ok(uint32_t start, uint32_t count, uint32_t limit)
{
    return start <= limit && count <= limit - start;
}

/**
 * \~english @brief *out = a * b modulo 2^32.
 *           0: the product does not fit in 32 bits, and *out is not the product.
 * \~korean  @brief *out = a * b를 2^32로 나눈 나머지다.
 *           0을 반환하면 곱이 32비트에 들어가지 않아 *out은 실제 곱과 다르다.
 */
static inline int kw_span_mul(uint32_t a, uint32_t b, uint32_t *out)
{
    return !__builtin_mul_overflow(a, b, out);
}

/**
 * \~english @brief *out = a + b modulo 2^32.
 *           0: the sum does not fit in 32 bits, and *out is not the sum.
 * \~korean  @brief *out = a + b를 2^32로 나눈 나머지다.
 *           0을 반환하면 합이 32비트에 들어가지 않아 *out은 실제 합과 다르다.
 */
static inline int kw_span_add(uint32_t a, uint32_t b, uint32_t *out)
{
    return !__builtin_add_overflow(a, b, out);
}

/**
 * \~english @brief 1 if [a, a + an) and [b, b + bn) share a unit.
 *           Both ranges have passed kw_span_ok() against the same limit.
 * \~korean  @brief [a, a + an)과 [b, b + bn)이 한 단위라도 겹치면 1이다.
 *           두 범위는 같은 한도로 kw_span_ok() 검사를 통과한 상태다.
 */
static inline int kw_span_meets(uint32_t a, uint32_t an, uint32_t b, uint32_t bn)
{
    return an != 0u && bn != 0u && a < b + bn && b < a + an;
}

/**
 * \~english @brief 1 if p is not NULL and the len bytes at p do not reach around the end of the address space.
 * \~korean  @brief p가 NULL이 아니고 p부터 len바이트가 주소 공간 끝을 넘어 처음으로 돌아가지 않으면 1이다.
 */
static inline int kw_span_mem(const void *p, uint32_t len)
{
    return p != NULL && len <= UINTPTR_MAX - (uintptr_t)p;
}

/**
 * \~english @brief A limit that is written once, when the device is attached, and stored twice: one wild write to RAM cannot move
 *           it without being seen.
 *           The last check before an address leaves for the device compares with this copy, the check at the entry of a driver
 *           with the plain one. With KW_CFG_STORAGE_GUARD=1 it is a second plain copy.
 * \~korean  @brief 장치를 연결할 때 한 번 설정한 한도를 두 곳에 저장한다.
 *           RAM에 한 번 잘못 써도 한도가 몰래 바뀌지 않는다. 주소를 장치에 보내기 직전의 마지막 검사는 이 사본과 비교하고
 *           드라이버 진입 검사는 일반 값과 비교한다. KW_CFG_STORAGE_GUARD=1이면 일반 값을 하나 더 복사한다.
 */
struct kw_seal {
    uint32_t v;                     /**<
         * \~english @brief the limit; valid if kw_seal_ok()
         * \~korean  @brief 한도다.
         *           kw_seal_ok()가 참일 때 유효하다.
         */
#if KW_CFG_STORAGE_GUARD > 1
    uint32_t n;                     /**<
         * \~english @brief ~v, or the seal is broken
         * \~korean  @brief ~v가 아니면 봉인이 깨진 것이다.
         */
#endif
};

static inline void kw_seal_set(struct kw_seal *s, uint32_t v)
{
    s->v = v;
#if KW_CFG_STORAGE_GUARD > 1
    s->n = ~v;
#endif
}

/**
 * \~english @brief 1: the limit is the one that was set.
 *           An object of zeros is broken: nothing was ever set.
 * \~korean  @brief 1이면 설정한 한도 그대로다.
 *           모두 0인 객체는 한 번도 설정하지 않아 유효하지 않다.
 */
static inline int kw_seal_ok(const struct kw_seal *s)
{
#if KW_CFG_STORAGE_GUARD > 1
    return (s->v ^ s->n) == 0xFFFFFFFFu;
#else
    (void)s;
    return 1;
#endif
}

#ifdef __cplusplus
}
#endif

#endif /* KW_SPAN_H / KW_SPAN_H 끝 */
