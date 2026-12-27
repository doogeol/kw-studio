/**
 * @file
 * \~english @brief kw-rtos: the one call that starts log, crash record, recovery and their shell commands.
 * \~korean  @brief kw-rtos의 로그, 크래시 기록, 복구 기능과 관련 셸 명령을 한 번에 시작하는 호출이다.
 */
#ifndef KW_DIAG_H
#define KW_DIAG_H

#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

#if KW_CFG_LOG_LEVEL > 0 || KW_CFG_CRASH_RECORD || KW_CFG_DIAG_SHELL || KW_CFG_XFER
/**
 * \~english @brief Once, in main(), after kw_kernel_init() and before kw_dev_init(0): brings the count of abnormal starts up to
 *           date and fixes the recovery level, prepares the ring of the log with a start marker, sets the run-time level
 *           of the log to KW_CFG_LOG_LEVEL and registers the shell commands.
 *           Returns kw_recovery_level(), 0 without KW_CFG_RECOVERY. Messages from here on are stored; they are output once the
 *           kernel runs, the console is ready and kw_sys_workq_start() has been called, before or after this. Without any of the
 *           options it is empty. Boot, core 0.
 * \~korean  @brief main()에서 kw_kernel_init() 뒤, kw_dev_init(0) 전에 한 번 호출한다.
 *           비정상 시작 횟수를 갱신하고 복구 수준을 정한다. 시작 표시를 넣어 로그 링을 준비하고 런타임 로그 수준을
 *           KW_CFG_LOG_LEVEL로 맞춘 뒤 셸 명령을 등록한다. kw_recovery_level()을 반환하며 KW_CFG_RECOVERY가 없으면 0이다.
 *           이때부터 메시지를 저장한다. 커널이 실행되고 콘솔이 준비되고 kw_sys_workq_start()를 호출하면 출력한다.
 *           kw_sys_workq_start()는 이 호출 전후 어느 때든 가능하다. 옵션이 하나도 없으면 아무 일도 하지 않는다. 부팅 중 코어
 *           0에서 호출한다.
 */
uint32_t kw_diag_init(void);
#else
static inline uint32_t kw_diag_init(void) { return 0u; }
#endif

/* ---- memory in the command status (KW_CFG_MEM_STATS) ----
 * status 명령의 메모리 정보(KW_CFG_MEM_STATS) */
/**
 * \~english @brief Kinds of a line $KS,mem: a heap, a message queue, the memory of loadable modules.
 * \~korean  @brief $KS,mem 행의 종류는 힙, 메시지 큐, 로드 가능한 모듈의 메모리다.
 */
#define KW_DIAG_MEM_HEAP    1u
#define KW_DIAG_MEM_QUEUE   2u
#define KW_DIAG_MEM_MODULES 3u
struct kw_heap;
struct kw_msgq;
/**
 * \~english @brief Says that a heap or a queue is of interest.
 *           Static storage of the caller, one for each object; the fields are private.
 * \~korean  @brief 관찰할 힙이나 큐를 표시한다.
 *           호출자가 객체마다 하나씩 정적 저장 공간을 제공한다. 필드는 내부용이다.
 */
struct kw_diag_mark {
    struct kw_diag_mark *next;
    uint32_t kind;
    void *object;
};
#if KW_CFG_MEM_STATS && KW_CFG_DIAG_SHELL
/**
 * \~english @brief The command status shows the object from now on: its size, what is free (heap) or used (queue) now, and the
 *           least or the most so far.
 *           The system heap and the memory given to kw_mod_init() are shown without a call. For objects of the firmware that stay
 *           for ever: there is no way back, so a module must not call it. mark: not in use for another object; a second call with
 *           the same mark does nothing. The object may be initialised later if its storage is zero until then. Thread or boot.
 * \~korean  @brief 이후 status 명령이 객체 크기, 현재 힙 여유량 또는 큐 사용량, 지금까지의 최솟값이나 최댓값을 표시한다.
 *           시스템 힙과 kw_mod_init()에 넘긴 메모리는 호출 없이도 표시된다. 취소할 수 없으므로 계속 유지되는 펌웨어 객체에만 쓰며
 *           모듈은 호출하면 안 된다. mark는 다른 객체에 쓰지 않는 것이어야 한다. 같은 mark로 다시 호출하면 아무 일도 하지 않는다.
 *           저장 공간을 0으로 유지하면 객체를 나중에 초기화해도 된다. 스레드나 부팅 중에 쓴다.
 */
void kw_diag_watch_heap(struct kw_diag_mark *mark, struct kw_heap *heap);
void kw_diag_watch_queue(struct kw_diag_mark *mark, struct kw_msgq *queue);
#else
static inline void kw_diag_watch_heap(struct kw_diag_mark *mark, struct kw_heap *heap) { (void)mark; (void)heap; }
static inline void kw_diag_watch_queue(struct kw_diag_mark *mark, struct kw_msgq *queue) { (void)mark; (void)queue; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_DIAG_H / KW_DIAG_H 끝 */
