/**
 * @file
 * \~english @brief Built-in kernel API for packet mailboxes.
 * \~korean  @brief 패킷 메일박스를 사용하는 내장 커널 API다.
 */
#ifndef KW_IPI_H
#define KW_IPI_H

#include <kw/kw.h>

#if KW_IPI_PACKETS && !defined(KW_MODULE_BUILD)
#ifdef __cplusplus
extern "C" {
#endif

/** \~english @brief Identifies one wait, valid for this boot only.
 *  \~korean  @brief 이번 부팅에서 수면 한 번을 구분한다. */
typedef struct {
    uint32_t slot, generation;
} kw_ipi_token_t;

/** \~english @brief Per-destination counters. Values wrap at 32 bits and may change during a read.
 *  \~korean  @brief 목적지별 통계다. 32비트에서 순환하며 읽는 도중에도 바뀔 수 있다. */
typedef struct {
    uint32_t accepted, merged, high_water, full, depth, wakes, calls, assertions;
    uint32_t delivered, stale, max_batch;
} kw_ipi_stats_t;

/** \~english @brief Register and sleep. KW_OK on wake, KW_ETIMEOUT on expiry, KW_ENOSPC if all slots
 *                    are busy, KW_EINVAL for zero ticks, KW_EISR if blocking is unsafe. Thread only.
 *  \~korean  @brief 수면을 등록하고 기다린다. 깨면 KW_OK, 만료 시 KW_ETIMEOUT, 슬롯이 없으면 KW_ENOSPC,
 *                    0틱이면 KW_EINVAL, 대기가 불가능하면 KW_EISR을 반환한다. 스레드 전용이다. */
int kw_ipi_sleep(uint32_t ticks);

/** \~english @brief Read the current sleep token under the kernel lock. KW_EAGAIN if there is no such wait.
 *  \~korean  @brief 커널 잠금 아래 현재 수면 식별자를 읽는다. 해당 수면이 없으면 KW_EAGAIN을 반환한다. */
int kw_ipi_token_get(const kw_thread_t *thread, kw_ipi_token_t *token);

/** \~english @brief Enqueue without waiting. KW_OK means accepted, KW_EAGAIN means full, KW_ENODEV means
 *                    offline, KW_EINVAL means invalid input. The scheduler chooses where the thread runs.
 *  \~korean  @brief 대기 없이 전송한다. 수락 시 KW_OK, 포화 시 KW_EAGAIN, 오프라인이면 KW_ENODEV, 잘못된
 *                    입력이면 KW_EINVAL을 반환한다. 실행 코어는 스케줄러가 결정한다. */
int kw_ipi_wake(uint32_t dst, kw_ipi_token_t token);

/** \~english @brief Get a destination's mailbox statistics. KW_OK or KW_EINVAL.
 *  \~korean  @brief 목적지 메일박스 통계를 읽는다. KW_OK 또는 KW_EINVAL을 반환한다. */
int kw_ipi_get_stats(uint32_t dst, kw_ipi_stats_t *stats);

#ifdef __cplusplus
}
#endif
#endif
#endif
