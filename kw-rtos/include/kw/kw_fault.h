/**
 * @file
 * \~english @brief kw-rtos CPU fault reporting.
 *
 *           The architecture's fault handlers (HardFault, MemManage, BusFault, UsageFault on Cortex-M) collect a kw_fault_info_t
 *           and pass it to kw_fault_handle(). The application decides what happens next by overriding kw_fault_hook(); by default
 *           the system halts.
 * \~korean  @brief kw-rtos의 CPU 결함 보고 기능이다.
 *           아키텍처의 결함 핸들러(Cortex-M에서는 HardFault, MemManage, BusFault, UsageFault)가 kw_fault_info_t를 채워
 *           kw_fault_handle()에 넘긴다. 애플리케이션이 kw_fault_hook()을 재정의해 이후 동작을 결정한다. 기본 동작은 시스템
 *           정지다.
 */
#ifndef KW_FAULT_H
#define KW_FAULT_H

#include <kw/kw.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief kw_fault_info_t.vector on Arm: the exception number.
 *           ARMv6-M knows KW_FAULT_HARD only.
 * \~korean  @brief Arm에서는 kw_fault_info_t.vector가 예외 번호다.
 *           ARMv6-M은 KW_FAULT_HARD만 지원한다.
 */
enum { KW_FAULT_HARD = 3, KW_FAULT_MEM = 4, KW_FAULT_BUS = 5, KW_FAULT_USAGE = 6 };
/**
 * \~english @brief What kw_fault_hook() asks for.
 * \~korean  @brief kw_fault_hook()이 요청하는 동작이다.
 */
enum {
    KW_FAULT_HALT = 0,          /**<
         * \~english @brief stop this core (default)
         * \~korean  @brief 현재 코어 정지(기본값)
         */
    KW_FAULT_KILL_THREAD        /**<
         * \~english @brief terminate the faulting thread, keep running
         * \~korean  @brief 결함이 발생한 스레드를 종료하고 계속 실행
         */
};

/**
 * \~english @brief The record of a fault.
 *           The registers belong to the architecture; pc, sp and the members from `thread` on are the same everywhere.
 * \~korean  @brief 결함 기록이다.
 *           레지스터는 아키텍처마다 다르며 pc, sp와 `thread`부터의 멤버는 공통이다.
 */
#if defined(__riscv)
typedef struct kw_fault_info {
    uint32_t ra, a[8], pc;      /**<
         * \~english @brief at the fault
         * \~korean  @brief 결함 발생 시점의 값
         */
    uint32_t sp;                /**<
         * \~english @brief stack pointer before the trap
         * \~korean  @brief 트랩 직전의 스택 포인터
         */
    uint32_t mcause, mtval, mstatus;
    kw_thread_t *thread;        /**<
         * \~english @brief thread that was running, NULL in early boot
         * \~korean  @brief 실행 중이던 스레드로 부팅 초기에는 NULL
         */
    uint8_t vector;             /**<
         * \~english @brief low 8 bits of mcause
         * \~korean  @brief mcause의 하위 8비트
         */
    uint8_t core;
    uint8_t frame_valid;        /**<
         * \~english @brief always 1: the trap entry does not check sp
         * \~korean  @brief 트랩 진입 시 sp를 검사하지 않아 항상 1
         */
    uint8_t from_thread;        /**<
         * \~english @brief 1: thread code, 0: an interrupt handler
         * \~korean  @brief 스레드 코드면 1, 인터럽트 핸들러면 0
         */
    uint8_t stack_overflow;     /**<
         * \~english @brief the thread ran out of stack
         * \~korean  @brief 스레드의 스택 공간이 부족함
         */
    uint8_t recoverable;        /**<
         * \~english @brief killing the thread is possible
         * \~korean  @brief 스레드를 강제 종료할 수 있음
         */
    char name[KW_THREAD_NAME_LEN];  /**<
         * \~english @brief copy of the thread's name: `thread` may be gone later
         * \~korean  @brief 스레드 이름의 복사본이다.
         *           나중에는 `thread`가 사라질 수 있다.
         */
} kw_fault_info_t;
#else   /* Arm and the simulation / Arm과 시뮬레이션 */
typedef struct kw_fault_info {
    uint32_t r0, r1, r2, r3, r12, lr, pc, xpsr;     /**<
         * \~english @brief at the fault, if frame_valid
         * \~korean  @brief frame_valid인 경우 결함 발생 시점의 값
         */
    uint32_t sp;                /**<
         * \~english @brief stack pointer before the exception; of a thread whose registers did not fit when it was switched away,
         *           the one that the switch needed
         * \~korean  @brief 예외 직전의 스택 포인터다.
         *           스레드를 전환할 때 레지스터를 저장할 공간이 부족했다면 전환에 필요했던 포인터다.
         */
    uint32_t cfsr, hfsr, mmfar, bfar;               /**<
         * \~english @brief fault status registers; 0 on ARMv6-M, which has none
         * \~korean  @brief 결함 상태 레지스터로, 해당 레지스터가 없는 ARMv6-M에서는 0
         */
    uint32_t exc_return;
    kw_thread_t *thread;        /**<
         * \~english @brief thread that was running, NULL in early boot
         * \~korean  @brief 실행 중이던 스레드로 부팅 초기에는 NULL
         */
    uint8_t vector;             /**<
         * \~english @brief KW_FAULT_HARD ...
         * \~korean  @brief KW_FAULT_HARD 등의 결함 종류
         */
    uint8_t core;
    uint8_t frame_valid;        /**<
         * \~english @brief 0: the registers could not be saved
         * \~korean  @brief 0이면 레지스터를 저장하지 못함
         */
    uint8_t from_thread;        /**<
         * \~english @brief 1: thread code, 0: an interrupt handler
         * \~korean  @brief 스레드 코드면 1, 인터럽트 핸들러면 0
         */
    uint8_t stack_overflow;     /**<
         * \~english @brief the thread ran out of stack
         * \~korean  @brief 스레드의 스택 공간이 부족함
         */
    uint8_t recoverable;        /**<
         * \~english @brief killing the thread is possible
         * \~korean  @brief 스레드를 강제 종료할 수 있음
         */
    char name[KW_THREAD_NAME_LEN];  /**<
         * \~english @brief copy of the thread's name: `thread` may be gone later
         * \~korean  @brief 스레드 이름의 복사본이다.
         *           나중에는 `thread`가 사라질 수 있다.
         */
} kw_fault_info_t;
#endif

/**
 * \~english @brief Decide what to do.
 *           Weak: override it to log, save to flash, reset... KW_FAULT_KILL_THREAD is honoured only if info->recoverable. Mutexes
 *           the thread holds stay locked, except the line lock of the print functions (kw_fault_end_thread()). Runs in the fault
 *           handler: no blocking calls.
 * \~korean  @brief 결함 처리 방법을 결정한다.
 *           weak 함수라 재정의해 로그 기록, 플래시 저장, 리셋 등을 할 수 있다. info->recoverable일 때만 KW_FAULT_KILL_THREAD
 *           요청을 따른다. 출력 함수의 줄 잠금(kw_fault_end_thread())을 제외하고 스레드가 잡은 mutex는 잠긴 채로 남는다. 결함
 *           핸들러에서 실행되므로 대기하는 함수를 호출하면 안 된다.
 */
int kw_fault_hook(const kw_fault_info_t *info);
/**
 * \~english @brief Called for a thread that is removed after a fault, behind kw_fault_hook().
 *           Weak and empty; the serial class has one that gives the line lock back (kw/fmt.h): a bad pointer behind "%s" is found
 *           while the thread holds it, and without this every other thread that prints would wait for ever. Not for applications.
 *           Fault handler.
 * \~korean  @brief 결함으로 제거할 스레드에 대해 kw_fault_hook() 뒤에 호출한다.
 *           기본 구현은 비어 있는 weak 함수다. 시리얼 클래스에는 줄 잠금을 돌려주는 구현이 있다(kw/fmt.h). "%s"에 잘못된 포인터를
 *           넘기면 스레드가 이 잠금을 잡은 상태에서 문제가 드러나므로 잠금을 풀지 않으면 출력하려는 다른 스레드가 영원히
 *           기다린다. 애플리케이션용이 아니다. 결함 핸들러에서 실행된다.
 */
void kw_fault_end_thread(kw_thread_t *t);

/**
 * \~english @brief Short description of the cause, e.g.
 *           "data access violation"; on ARMv6-M, which does not report causes, "hard fault" or "stack overflow". Any context.
 * \~korean  @brief "data access violation" 같은 짧은 원인 설명이다.
 *           원인을 보고하지 않는 ARMv6-M에서는 "hard fault" 또는 "stack overflow"다. 모든 환경에서 호출할 수 있다.
 */
const char *kw_fault_reason(const kw_fault_info_t *info);
/**
 * \~english @brief Human-readable dump through a character output function: `putc` gets `ctx` and one character.
 *           It uses no kernel call, so it may run in kw_fault_hook() if putc may. Any context.
 * \~korean  @brief 문자 출력 함수로 읽기 쉽게 덤프한다.
 *           `putc`에 `ctx`와 문자 하나를 넘긴다. 커널을 호출하지 않으므로 putc가 허용되면 kw_fault_hook()에서도 쓸 수 있다. 모든
 *           환경에서 호출할 수 있다.
 */
void kw_fault_print(const kw_fault_info_t *info, void (*putc)(void *ctx, char c),
                    void *ctx);

/**
 * \~english @brief Most recent fault and the number of faults since boot.
 *           Written before kw_fault_hook() is called.
 * \~korean  @brief 가장 최근의 결함과 부팅 이후 결함 횟수다.
 *           kw_fault_hook()을 호출하기 전에 기록한다.
 */
extern kw_fault_info_t kw_last_fault;
extern uint32_t kw_fault_count;

/**
 * \~english @brief For the architecture: finishes the record (stack overflow, recoverability, name), stores it, asks
 *           kw_fault_hook() and returns the action to take: KW_FAULT_KILL_THREAD only if the record is recoverable.
 *           `in_critical_section`: non-zero if the interrupts were masked at the fault. Fault handler.
 * \~korean  @brief 아키텍처 코드에서 호출한다.
 *           스택 오버플로 여부, 복구 가능 여부와 이름을 채워 기록을 저장하고 kw_fault_hook()에 물어 처리할 동작을 반환한다. 복구
 *           가능한 기록에만 KW_FAULT_KILL_THREAD를 반환한다. 결함 발생 시 인터럽트가 막혀 있었다면 `in_critical_section`은 0이
 *           아니다. 결함 핸들러에서 호출한다.
 */
int kw_fault_handle(kw_fault_info_t *info, int in_critical_section);

#ifdef __cplusplus
}
#endif
#endif /* KW_FAULT_H / KW_FAULT_H 끝 */
