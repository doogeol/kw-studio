/**
 * @file
 * \~english @brief kw-rtos host simulation: control of the simulated chip, for tests and models only.
 *           The chip has KW_CFG_NUM_CORES cores; its registers, interrupt lines and time are in kw_sim_bus.h.
 * \~korean  @brief kw-rtos 호스트 시뮬레이션에서 테스트와 모델만 사용하는 칩 제어 기능이다.
 *           칩에는 KW_CFG_NUM_CORES개의 코어가 있고 레지스터, 인터럽트 라인, 시간은 kw_sim_bus.h에 있다.
 */
#ifndef KW_SIM_H
#define KW_SIM_H

#include <stdint.h>

/**
 * \~english @brief Starts the cores 0 ..
 *           `ncores` - 1: a host thread for each calls kw_kernel_start(). Returns when all are online. Once, after
 *           kw_kernel_init(), from a host thread that is no kw thread. Until then that thread is core 0 at boot; it may have sent
 *           the other cores ahead with kw_arch_start_secondaries(), as the main() of a firmware does.
 * \~korean  @brief 코어 0부터 `ncores` - 1까지 시작한다.
 *           코어별 호스트 스레드가 kw_kernel_start()를 호출하며 모두 온라인이 되면 반환한다. kw_kernel_init() 뒤에 kw 스레드가
 *           아닌 호스트 스레드에서 한 번 호출한다. 그때까지 이 스레드는 부팅 중인 코어 0이며 펌웨어의 main()처럼
 *           kw_arch_start_secondaries()로 다른 코어를 먼저 시작했을 수도 있다.
 */
void kw_sim_boot(uint32_t ncores);
/**
 * \~english @brief One tick interrupt on every core that takes ticks: advances the virtual time of the bus by one tick, then runs
 *           the handlers one core after the other and takes the interrupt lines that are pending.
 *           Returns when all have returned. One caller at a time.
 * \~korean  @brief tick을 받는 모든 코어에 tick 인터럽트를 한 번씩 보낸다.
 *           버스 가상 시간을 한 tick 진행한 뒤 코어별로 차례로 핸들러를 실행하고 대기 중인 인터럽트 라인을 처리한다. 모두
 *           반환하면 돌아온다. 한 번에 한 호출자만 쓴다.
 */
void kw_sim_tick(void);
/**
 * \~english @brief Starts a host thread that calls kw_sim_tick() every `usec` microseconds of host time, for ever.
 * \~korean  @brief 호스트 시간으로 `usec`마이크로초마다 kw_sim_tick()을 계속 호출할 호스트 스레드를 시작한다.
 */
void kw_sim_start_ticker(uint32_t usec);
/**
 * \~english @brief Runs fn(arg) as an interrupt handler of `core`, on the calling host thread.
 *           Waits while that core has interrupts masked or runs another handler, and keeps its thread out of masked sections
 *           while fn runs. fn has returned when this returns. Any host thread, kw threads and handlers included; with interrupts
 *           masked only for the own core (else the program ends).
 * \~korean  @brief 호출한 호스트 스레드에서 fn(arg)를 `core`의 인터럽트 핸들러로 실행한다.
 *           해당 코어가 인터럽트를 막았거나 다른 핸들러를 실행 중이면 기다린다. fn 실행 중에는 해당 코어의 스레드가 마스크 구간에
 *           들어가지 못한다. fn이 끝난 뒤 반환한다. kw 스레드와 핸들러를 포함한 모든 호스트 스레드가 호출할 수 있다. 인터럽트를
 *           막은 상태에서는 자기 코어에만 호출할 수 있으며 어기면 프로그램이 종료된다.
 */
void kw_sim_isr(uint32_t core, void (*fn)(void *), void *arg);

/**
 * \~english @brief The lock cell behind the hooks of kw_soc.h: cell 0 is the only one.
 *           KW_CFG_SIM_SYNCLOCK_STYLE says how the hardware answers. Interrupts masked, `core` = the calling core. The program
 *           ends when a core takes the cell twice (its interrupts were not masked) or releases a cell that it does not own.
 * \~korean  @brief kw_soc.h 훅이 쓰는 락 셀은 0번 하나뿐이다.
 *           KW_CFG_SIM_SYNCLOCK_STYLE이 하드웨어 응답 방식을 정한다. 인터럽트를 막고 `core`에 호출 코어를 지정한다. 한 코어가
 *           셀을 두 번 획득하거나(인터럽트를 막지 않은 경우) 소유하지 않은 셀을 놓으면 프로그램이 종료된다.
 */
/**
 * \~english @brief One attempt.
 *           Returns 1 if this call made `core` the owner, else 0.
 * \~korean  @brief 한 번 시도한다.
 *           이 호출로 `core`가 소유자가 되면 1, 아니면 0을 반환한다.
 */
int  kw_sim_synclock_try(uint32_t cell, uint32_t core);
/**
 * \~english @brief Gives the cell back.
 * \~korean  @brief 셀을 반납한다.
 */
void kw_sim_synclock_release(uint32_t cell, uint32_t core);

/**
 * \~english @brief Prints `why` to stderr and aborts: the simulated software did what the hardware does not survive.
 * \~korean  @brief 시뮬레이션한 소프트웨어가 하드웨어에서 복구할 수 없는 동작을 해 `why`를 stderr에 출력하고 중단한다.
 */
void kw_sim_die(const char *why) __attribute__((noreturn));

#endif /* KW_SIM_H / KW_SIM_H 끝 */
