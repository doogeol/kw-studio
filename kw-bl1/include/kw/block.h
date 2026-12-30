/**
 * @file
 * \~english @brief Shared block buffer and overflow-safe range test.
 * \~korean  @brief 공용 블록 버퍼와 오버플로 없는 범위 검사를 제공한다.
 */
#ifndef KW_BLOCK_H
#define KW_BLOCK_H
#include <stdint.h>

/**
 * \~english @brief 1 = the n units from start on lie inside [0, limit).
 *           Nothing is added, so nothing can wrap.
 * \~korean  @brief start부터 n개 단위가 [0, limit) 안에 있으면 1이다.
 *           덧셈을 하지 않아 값이 넘쳐 돌아갈 일이 없다.
 */
static inline int span_ok(uint32_t start, uint32_t n, uint32_t limit)
{
    return start <= limit && n <= limit - start;
}

extern uint8_t bl1_blk[512] __attribute__((aligned(4)));     /**<
     * \~english @brief the one block buffer: a header block, then a state block
     * \~korean  @brief 하나뿐인 블록 버퍼다.
     *           헤더 블록을 담은 뒤 상태 블록을 담는다.
     */
#endif
