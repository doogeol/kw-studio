/**
 * @file
 * \~english @brief kw-rtos: the contract between the kernel and the architecture layer.
 *           For kernel code, architecture code, driver core and tests; applications use kw/kw.h, drivers kw/drv_arch.h. The
 *           main() of a firmware takes one function from here: kw_arch_start_secondaries().
 *
 *           One half are the functions declared here. The other half are macros or inline functions of kw_arch_cpu.h, which comes
 *           from arch/<arch>/include/ of the architecture in the build:
 *
 *             kw_key_t kw_arch_irq_save(void)          Masks every interrupt that may call a kw_ function, on this core only.
 *                                                      Returns the former state. Nests. Any context.
 *             void kw_arch_irq_restore(kw_key_t key)   Puts the state back. If that unmasks in a thread and a switch is pended
 *                                                      on this core, the switch is taken before the caller's next instruction,
 *                                                      all registers preserved. No spinlock may be held. Any context.
 *             KW_ARCH_KEY_UNMASKED(key)                Non-zero if interrupts were enabled before the matching save.
 *             uint32_t kw_arch_core_id(void)           Number of the calling core, 0 .. KW_CFG_NUM_CORES - 1. Masked.
 *             int kw_arch_in_isr(void)                 Non-zero in every interrupt handler, also inside kw_sched_swap().
 *             void kw_arch_pend_switch(void)           Latches a request to switch threads on this core. Never lost, may be
 *                                                      repeated, legal at boot. Masked; the kernel lock may be held.
 *             void kw_arch_ipi(uint32_t core)          `core` (online, not the caller) runs kw_ipi_isr() at some later time.
 *                                                      Latched. Masked; the kernel lock may be held. Several cores only.
 *             void kw_arch_cpu_relax(void)             Body of a loop that waits for another core. Any context.
 *             void kw_arch_mb(void)                    Orders every earlier load and store of this core before every later one,
 *                                                      as other cores, bus masters and device registers see them. Any context.
 *             kw_arch_load(p), kw_arch_store(p, v)     Exactly one 32-bit access, without ordering. Any context.
 *             void kw_arch_dcache_clean(const void *a, uint32_t n)
 *                                                      Writes cached data of the range to memory, before a device reads it. Any
 *                                                      context. `a`, `n`: multiples of KW_ARCH_CACHE_LINE, here and below.
 *             void kw_arch_dcache_invalidate(void *a, uint32_t n)
 *                                                      Forgets cached data of the range, before and after a device writes it.
 *                                                      Any context.
 *             void kw_arch_code_sync(const void *a, uint32_t n)
 *                                                      After code was written: on return no core executes stale instructions of
 *                                                      the range. Thread context.
 *             void kw_arch_reset(void)                 Asks the chip for a reset of all cores; what the calling core has written
 *                                                      is in memory before, with a data cache as well. Does not
 *                                                      sync storage: kw_boot_reset(). Does not return. Any context.
 *             uint32_t kw_arch_cycles_local(void)      Free-running counter of this core, or the constant 0. Masked.
 *             uint64_t kw_arch_cycles_to_us(uint64_t)  Such cycles in microseconds. Any context.
 *             KW_ARCH_POLL()                           Simulation: a point of a path that never masks where the thread may be
 *                                                      preempted. Else nothing. Thread context.
 *             KW_ARCH_SWITCH_HOOK(next)                Optional. Called when a core switches to thread `next`, with the kernel
 *                                                      lock held.
 *             with KW_CFG_TICKLESS:
 *             uint64_t kw_arch_clock_ticks(void)       Ticks since boot, the same on all cores, never backwards. Any context.
 *             void kw_arch_alarm_set(uint64_t tick)    One alarm for the system at that tick: its handler calls kw_alarm_isr()
 *                                                      and wakes a sleeping core. All ones: none. A past tick: at once. Kernel
 *                                                      lock held, any core.
 *             void kw_arch_clock_skip(uint32_t ticks)  Test hook: moves a simulated clock on. Nothing on hardware.
 *
 *             KW_ARCH_STACK_ALIGN        Alignment of a thread stack, bytes.
 *             KW_ARCH_STACK_MIN_WORDS    Smallest thread stack, in words of 4 bytes.
 *             KW_ARCH_STACK_BASE_ALIGN   Alignment of the bottom of a stack, bytes, with which the stack guard takes the least of
 *                                        it. A stack with another alignment works, too. Default 8.
 *             KW_ARCH_STACK_GUARD_END    Bytes from the bottom of a stack to the end of its guard, at most. Default 64.
 *             KW_ARCH_CACHE_LINE         Line of the data cache in bytes, 0 when no data cache is in use.
 *             KW_ARCH_BUSY_CYCLES_MIN    Lower bound of the cycles of one turn of kw_arch_busy_wait().
 *
 *           What a chip differs in is not here either: soc/<soc>/kw_soc.h, found as <kw_soc.h>, from assembly too, defines these
 *           hooks as macros, so that a derived chip can #undef one. An architecture asks only for those it needs.
 *
 *             kw_soc_core_id()                         Number of the calling core, uint32_t. Several cores. Any context.
 *             kw_soc_ipi_send(core)                    Latches the line of the inter-processor interrupt (devicetree node "ipi")
 *                                                      of another core. Several cores. Masked; the kernel lock may be held.
 *             kw_soc_ipi_ack()                         Clears the caller's line at its source. May be empty. Interrupt.
 *             kw_soc_synclock_try(cell, core)          KW_ATOMIC_SYNCLOCK: one bounded attempt to own the lock cell; non-zero
 *             only if
 *             kw_soc_synclock_release(cell, core)      this call made `core` the owner. The second one gives it back. Masked.
 *             KW_SOC_HAS_GLOBAL_MONITOR                Defined if LDREX and STREX, on RISC-V LR/SC and AMO, work between cores
 *                                                      (KW_ATOMIC_NATIVE).
 *             KW_SOC_HAS_MPU                           Defined if the cores were built with an MPU (Arm, KW_CFG_MPU_STACK_GUARD).
 *             KW_SOC_HAS_SHARED_COUNTER                Defined if there is a counter that all cores share (Arm, KW_CFG_TICKLESS).
 *                                                      Then
 *             kw_soc_clock_ticks()                     has the contract of kw_arch_clock_ticks()
 *             kw_soc_alarm_set(tick)                   and this one that of kw_arch_alarm_set().
 *             kw_soc_clock_start()                     Optional: starts a counter that does not run by itself, or a tick that is
 *                                                      not the timer of the CPU. kw_kernel_start() calls it once, on core 0,
 *                                                      before any core schedules, with KW_CFG_TICKLESS or
 *                                                      KW_CFG_TICK_FROM_SYSTIMER. kw/systimer.h has all three on top of a timer
 *                                                      device. Boot, masked.
 *             kw_soc_core_init()                       Optional: register writes that an erratum needs on every core. Boot, every
 *                                                      core, before its first interrupt.
 *
 *           arch/arm/include/kw_arch_cpu.h names two more, for chips whose core number or whose errata need them;
 *           arch/riscv/include/kw_arch_cpu.h describes those of a RISC-V, which takes its core number and its inter-processor
 *           interrupt from standard registers.
 *
 *           soc/<soc>/kw_soc_asm.inc, found as <kw_soc_asm.inc>, defines the assembler macro
 *             kw_soc_core_id_asm rd, rtmp              rd = number of the calling core before it has a stack; changes these two
 *                                                      registers only.
 *
 *           "Masked" is a stretch of code between kw_arch_irq_save() and kw_arch_irq_restore(), or an interrupt handler. "Boot"
 *           is the time before kw_arch_start() on that core; the kernel treats it as masked.
 *
 *           Rules for every port and every caller:
 *            1. The switch handler is the least urgent handler of its core and preempts none. After kw_sched_swap() has
 *               returned it does not touch the stack or the control block of the outgoing thread.
 *            2. The tick handler and the switch handler of one core never interrupt each other.
 *            3. A handler that the kernel mask cannot block calls no kw_ function, atomic operations included.
 *            4. NMI and fault handlers take no lock before the fault has been found recoverable.
 *            5. The inter-processor interrupt is the least urgent external interrupt.
 *            6. After kw_arch_irq_disable() and kw_arch_irq_sync() no handler of that line runs on any core.
 *            7. A secondary core touches no kernel object before kw_arch_start().
 *            8. The handler of the inter-processor interrupt acknowledges the hardware, then a barrier, then looks at what was
 *               asked.
 *            9. An inter-processor interrupt has no bound on its delay. A core that needs a switch of its own pends it itself.
 *           10. No core schedules a thread before core 0 is online.
 *
 *           Assembly files include this header, too: they see the constants only.
 * \~korean  @brief kw-rtos의 커널과 아키텍처 계층이 지키는 규약이다.
 *           커널, 아키텍처, 드라이버 코어와 테스트에서 사용한다. 애플리케이션은 kw/kw.h를, 드라이버는 kw/drv_arch.h를 쓴다.
 *           펌웨어의 main()은 여기서 kw_arch_start_secondaries()만 사용한다. 규약의 한쪽은 여기 선언된 함수이고 다른 쪽은 빌드
 *           대상 아키텍처의 arch/<arch>/include/에 있는 kw_arch_cpu.h의 매크로와 인라인 함수다. kw_key_t kw_arch_irq_save(void)는
 *           현재 코어에서만 kw_ 함수를 호출할 수 있는 모든 인터럽트를 막고 이전 상태를 반환한다. 중첩할 수 있으며 모든 환경에서
 *           쓴다. void kw_arch_irq_restore(kw_key_t key)는 이전 상태를 복원한다. 스레드에서 인터럽트를 다시 허용할 때 이 코어에
 *           전환 요청이 대기 중이면 모든 레지스터를 보존하고 호출자의 다음 명령 전에 전환한다. spinlock을 잡고 있으면 안 된다.
 *           모든 환경에서 쓴다. KW_ARCH_KEY_UNMASKED(key)는 짝이 되는 저장 호출 전에 인터럽트가 켜져 있었다면 0이 아니다.
 *           uint32_t kw_arch_core_id(void)는 호출한 코어의 번호(0 .. KW_CFG_NUM_CORES - 1)를 반환한다. 인터럽트를 막고 호출한다.
 *           int kw_arch_in_isr(void)는 kw_sched_swap() 안을 포함해 모든 인터럽트 핸들러에서 0이 아닌 값을 반환한다. void
 *           kw_arch_pend_switch(void)는 이 코어의 스레드 전환 요청을 걸어 둔다. 요청은 유실되지 않고 여러 번 걸어도 되며 부팅
 *           중에도 허용된다. 인터럽트를 막고 호출한다. 커널 잠금을 잡고 있어도 된다. void kw_arch_ipi(uint32_t core)는 호출자와
 *           다른 온라인 코어 `core`가 나중에 kw_ipi_isr()을 실행하도록 요청을 걸어 둔다. 인터럽트를 막고 호출하며 커널 잠금을
 *           잡고 있어도 된다. 멀티코어 전용이다. void kw_arch_cpu_relax(void)는 다른 코어를 기다리는 루프의 본문이다. 모든
 *           환경에서 쓴다. void kw_arch_mb(void)는 다른 코어, 버스 마스터, 장치 레지스터에서 볼 때 현재 코어의 이전 읽기와 쓰기가
 *           모두 이후의 읽기와 쓰기보다 먼저 일어나도록 순서를 보장한다. 모든 환경에서 쓴다. kw_arch_load(p), kw_arch_store(p,
 *           v)는 순서 보장 없이 정확히 한 번 32비트로 접근한다. 모든 환경에서 쓴다. void kw_arch_dcache_clean(const void *a,
 *           uint32_t n)은 장치가 읽기 전에 해당 범위의 캐시 데이터를 메모리에 기록한다. 모든 환경에서 쓴다. 여기와 아래에서 `a`,
 *           `n`은 `KW_ARCH_CACHE_LINE`의 배수다. void kw_arch_dcache_invalidate(void *a, uint32_t n)은 장치가 쓰기 전과 후에 해당
 *           범위의 캐시 데이터를 무효화한다. 모든 환경에서 쓴다. void kw_arch_code_sync(const void *a, uint32_t n)은 코드를 쓴 뒤
 *           호출한다. 반환 후에는 어느 코어도 해당 범위의 오래된 명령을 실행하지 않는다. 스레드에서 호출한다. void
 *           kw_arch_reset(void)는 모든 코어의 리셋을 칩에 요청한다. 데이터 캐시를 써도 요청 전에 호출한 코어가 쓴 내용이 메모리에
 *           반영된다. 저장 장치는 동기화하지 않는다(kw_boot_reset() 참고). 반환하지 않으며 모든 환경에서 쓴다. uint32_t
 *           kw_arch_cycles_local(void)는 이 코어에서 계속 동작하는 카운터 또는 상수 0을 반환한다. 인터럽트를 막고 호출한다.
 *           uint64_t kw_arch_cycles_to_us(uint64_t)는 이 사이클을 마이크로초로 환산한다. 모든 환경에서 쓴다. KW_ARCH_POLL()은
 *           시뮬레이션에서 인터럽트를 전혀 막지 않는 경로 도중 스레드가 선점될 수 있는 지점이다. 그 밖에는 아무 일도 하지 않는다.
 *           스레드에서 쓴다. KW_ARCH_SWITCH_HOOK(next)는 선택 사항이다. 코어가 스레드 `next`로 전환할 때 커널 잠금을 잡은 상태로
 *           호출된다. KW_CFG_TICKLESS를 켜면 uint64_t kw_arch_clock_ticks(void)는 부팅 후 경과한 tick 수를 반환한다. 모든 코어가
 *           같은 값을 보며 값이 줄지 않는다. 모든 환경에서 쓴다. void kw_arch_alarm_set(uint64_t tick)은 지정한 tick에 시스템
 *           전체에서 하나인 알람을 설정한다. 핸들러가 kw_alarm_isr()을 호출하고 잠든 코어를 깨운다. 모든 비트가 1이면 알람이 없고
 *           이미 지난 tick이면 즉시 울린다. 어느 코어에서나 커널 잠금을 잡고 호출한다. void kw_arch_clock_skip(uint32_t ticks)는
 *           시뮬레이션 시계를 앞으로 옮기는 테스트 훅이다. 하드웨어에서는 아무 일도 하지 않는다. `KW_ARCH_STACK_ALIGN`은 스레드
 *           스택의 정렬 단위(바이트)다. `KW_ARCH_STACK_MIN_WORDS`는 4바이트 워드 단위의 최소 스레드 스택 크기다.
 *           `KW_ARCH_STACK_BASE_ALIGN`은 스택 가드가 가장 적은 공간을 쓰도록 스택 하단을 정렬하는 단위(바이트)다. 다르게 정렬한
 *           스택도 동작한다. 기본값은 8이다. `KW_ARCH_STACK_GUARD_END`는 스택 하단부터 가드 끝까지의 최대 바이트 수다. 기본값은
 *           64다. `KW_ARCH_CACHE_LINE`은 데이터 캐시 라인의 바이트 수로 캐시를 사용하지 않으면 0이다. `KW_ARCH_BUSY_CYCLES_MIN`은
 *           kw_arch_busy_wait() 루프 한 번에 걸리는 최소 사이클 수다. 칩별 차이도 다른 곳에 정의한다. 어셈블리에서도 <kw_soc.h>로
 *           찾는 soc/<soc>/kw_soc.h에 다음 훅을 매크로로 정의하므로 파생 칩에서 #undef로 해제할 수 있다. 아키텍처는 필요한 훅만
 *           요구한다. kw_soc_core_id()는 호출한 코어의 번호(uint32_t)를 반환한다. 멀티코어에서 모든 환경에 쓴다.
 *           kw_soc_ipi_send(core)는 다른 코어의 프로세서 간 인터럽트 라인(devicetree의 "ipi" 노드)에 요청을 걸어 둔다.
 *           멀티코어에서 인터럽트를 막고 호출하며 커널 잠금을 잡고 있어도 된다. kw_soc_ipi_ack()는 호출자 라인의 요청을
 *           발생원에서 지운다. 구현이 비어 있어도 된다. 인터럽트에서 호출한다. KW_ATOMIC_SYNCLOCK의 kw_soc_synclock_try(cell,
 *           core)는 정해진 시간 안에 잠금 셀 획득을 한 번 시도한다. 이 호출로 `core`가 소유자가 된 경우에만 0이 아닌 값을
 *           반환한다. kw_soc_synclock_release(cell, core)는 셀을 돌려준다. 두 호출 모두 인터럽트를 막고 실행한다. 코어 간 LDREX와
 *           STREX(RISC-V에서는 LR/SC와 AMO)가 동작하면 `KW_SOC_HAS_GLOBAL_MONITOR`를 정의한다(KW_ATOMIC_NATIVE). 코어에 MPU가
 *           있으면 `KW_SOC_HAS_MPU`를 정의한다(Arm, KW_CFG_MPU_STACK_GUARD). 모든 코어가 공유하는 카운터가 있으면
 *           `KW_SOC_HAS_SHARED_COUNTER`를 정의한다(Arm, KW_CFG_TICKLESS). 이때 kw_soc_clock_ticks()와 kw_soc_alarm_set(tick)은
 *           각각 kw_arch_clock_ticks()와 kw_arch_alarm_set()의 규약을 따른다. 선택 사항인 kw_soc_clock_start()는 저절로 동작하지
 *           않는 카운터나 CPU 타이머 이외의 tick을 시작한다. KW_CFG_TICKLESS 또는 KW_CFG_TICK_FROM_SYSTIMER를 켜면 어느 코어도
 *           스케줄링을 시작하기 전에 코어 0의 kw_kernel_start()가 한 번 호출한다. kw/systimer.h에는 타이머 장치를 이용한 세
 *           함수가 모두 있다. 부팅 중 인터럽트를 막고 호출한다. 선택 사항인 kw_soc_core_init()은 각 코어에서 정오표에 따라 필요한
 *           레지스터 쓰기를 수행한다. 부팅 중 모든 코어에서 첫 인터럽트 전에 호출한다. arch/arm/include/kw_arch_cpu.h에는 코어
 *           번호나 정오표 때문에 필요한 칩을 위한 훅이 두 개 더 있다. arch/riscv/include/kw_arch_cpu.h에는 표준 레지스터로 코어
 *           번호와 프로세서 간 인터럽트를 얻는 RISC-V의 훅을 설명한다. <kw_soc_asm.inc>로 찾는 soc/<soc>/kw_soc_asm.inc에는
 *           어셈블러 매크로 kw_soc_core_id_asm rd, rtmp가 있다. 스택이 생기기 전에 호출한 코어 번호를 rd에 넣으며 두 레지스터만
 *           바꾼다. “Masked”는 kw_arch_irq_save()와 kw_arch_irq_restore() 사이의 코드 또는 인터럽트 핸들러를 말한다. “Boot”는
 *           해당 코어의 kw_arch_start() 전으로 커널은 이때 인터럽트가 막혀 있다고 본다. 모든 포트와 호출자는 다음 규칙을 지킨다.
 *           1. 전환 핸들러의 우선순위는 코어에서 가장 낮으며 다른 핸들러를 선점하지 않는다. kw_sched_swap()이 반환한 뒤에는
 *           떠나는 스레드의 스택이나 제어 블록에 접근하지 않는다. 2. 같은 코어의 tick 핸들러와 전환 핸들러는 서로 중단시키지
 *           않는다. 3. 커널 마스크로 막을 수 없는 핸들러는 원자 연산을 포함한 kw_ 함수를 호출하지 않는다. 4. NMI와 결함 핸들러는
 *           복구 가능하다고 판정하기 전에 잠금을 잡지 않는다. 5. 프로세서 간 인터럽트는 외부 인터럽트 중 우선순위가 가장 낮다. 6.
 *           kw_arch_irq_disable()과 kw_arch_irq_sync()를 호출한 뒤에는 어떤 코어에서도 해당 라인의 핸들러가 실행되지 않는다. 7.
 *           보조 코어는 kw_arch_start() 전에 커널 객체에 접근하지 않는다. 8. 프로세서 간 인터럽트 핸들러는 하드웨어에 수신을
 *           알리고 장벽을 실행한 뒤 요청을 확인한다. 9. 프로세서 간 인터럽트의 지연에는 상한이 없다. 코어 자신이 전환해야 하면
 *           직접 요청을 건다. 10. 코어 0이 온라인이 되기 전에는 어떤 코어도 스레드를 스케줄링하지 않는다. 어셈블리 파일도 이
 *           헤더를 포함하며 상수만 보인다.
 */
#ifndef KW_ARCH_H
#define KW_ARCH_H

#include <kw/kw_config.h>
#include <kw/cpu_kind.h>

/**
 * \~english @brief Lines of the interrupt controller this image has vectors for.
 *           Needs the facts of a devicetree.
 * \~korean  @brief 이 이미지에 벡터가 있는 인터럽트 컨트롤러의 라인이다.
 *           devicetree에서 추출한 정보가 필요하다.
 */
#if KW_IPI_PACKETS
#define KW_ARCH_NUM_IRQS (KW_DT_IPI_IRQ + KW_DT_IPI_IRQ_COUNT)
#elif defined(KW_DT_IPI_IRQ) && KW_CFG_NUM_CORES > 1 && KW_DT_IPI_IRQ >= KW_DT_NUM_IRQS
#define KW_ARCH_NUM_IRQS (KW_DT_IPI_IRQ + 1)
#else
#define KW_ARCH_NUM_IRQS KW_DT_NUM_IRQS
#endif

#ifndef __ASSEMBLER__
#include <stdint.h>
struct kw_thread;
struct kw_fault_info;

/**
 * \~english @brief State of the interrupt mask as kw_arch_irq_save() returns it.
 *           Opaque: only kw_arch_irq_restore() and KW_ARCH_KEY_UNMASKED() know what it means.
 * \~korean  @brief kw_arch_irq_save()가 반환하는 인터럽트 마스크 상태다.
 *           내부 표현은 불투명하며 kw_arch_irq_restore()와 KW_ARCH_KEY_UNMASKED()만 해석한다.
 */
typedef uint32_t kw_key_t;

/**
 * \~english @brief The compiler moves no memory access across it.
 *           It costs no instruction and orders nothing for another core or a device: that is kw_arch_mb(). Any context.
 * \~korean  @brief 컴파일러가 이 경계를 넘어 메모리 접근을 옮기지 못한다.
 *           명령을 생성하지 않으며 다른 코어나 장치에서 보는 순서는 보장하지 않는다. 그때는 kw_arch_mb()를 쓴다. 모든 환경에서
 *           호출할 수 있다.
 */
#ifndef kw_barrier
#define kw_barrier() __asm__ volatile("" : : : "memory")
#endif
#endif

#include "kw_arch_cpu.h"                /* the inline half and the constants; needs kw_key_t
                                         * 인라인 구현과 상수에 kw_key_t가 필요하다 */

#ifndef __ASSEMBLER__
#include <kw/linker.h>                  /* KW_ARCH_SHARED_DATA, KW_NOINIT, KW_USED
                                         * KW_ARCH_SHARED_DATA, KW_NOINIT, KW_USED 정의 */

#ifndef KW_ARCH_STACK_BASE_ALIGN
#define KW_ARCH_STACK_BASE_ALIGN 8
#endif
#ifndef KW_ARCH_STACK_GUARD_END
#define KW_ARCH_STACK_GUARD_END 64
#endif
#ifndef KW_ARCH_POLL
#define KW_ARCH_POLL() ((void)0)
#endif

/* ---- implemented by every architecture ----------------------------------------------------------
 * 모든 아키텍처가 구현하는 함수 */

/**
 * \~english @brief Waits for an interrupt; may return early.
 *           Tickless: this core's periodic tick stops meanwhile, and with KW_CFG_LOG_LEVEL > 0 it calls kw_log_kick() after it
 *           has masked interrupts and before it sleeps. Idle thread only, unmasked.
 * \~korean  @brief 인터럽트를 기다린다.
 *           일찍 반환할 수도 있다. tickless에서는 그동안 이 코어의 주기적 tick을 멈춘다. KW_CFG_LOG_LEVEL > 0이면 인터럽트를 막은
 *           뒤 잠들기 전에 kw_log_kick()을 호출한다. 유휴 스레드에서만 인터럽트를 켜고 호출한다.
 */
void     kw_arch_idle(void);
/**
 * \~english @brief Spins for at least `us` microseconds.
 *           `us` times the core clock in MHz must fit 32 bits. Any context.
 * \~korean  @brief 최소 `us` 마이크로초 동안 루프를 돈다.
 *           `us`와 MHz 단위 코어 클럭의 곱이 32비트에 들어가야 한다. 모든 환경에서 호출할 수 있다.
 */
void     kw_arch_busy_wait(uint32_t us);
/**
 * \~english @brief Microseconds since boot.
 *           Takes no kernel lock. Any context.
 * \~korean  @brief 부팅 후 경과한 마이크로초다.
 *           커널 잠금을 잡지 않는다. 모든 환경에서 호출할 수 있다.
 */
uint64_t kw_arch_time_us(void);
/**
 * \~english @brief Builds the first context of a thread: it starts in kw_thread_trampoline(t) with interrupts enabled.
 *           `stack_top`: one past the last word of the stack, a multiple of KW_ARCH_STACK_ALIGN. Returns the value for t->sp.
 *           Thread or interrupt.
 * \~korean  @brief 스레드의 첫 문맥을 구성한다.
 *           스레드는 인터럽트가 켜진 채 kw_thread_trampoline(t)에서 시작한다. `stack_top`은 스택 마지막 워드 바로 다음 주소로
 *           `KW_ARCH_STACK_ALIGN`의 배수다. t->sp에 넣을 값을 반환한다. 스레드 또는 인터럽트에서 호출한다.
 */
void    *kw_arch_stack_init(struct kw_thread *t, void *stack_top);
/**
 * \~english @brief Turns the calling context into the idle thread of this core: starts the tick, sets the interrupt priorities,
 *           unmasks and calls kw_idle_loop().
 *           Boot, masked, with a switch pended and the kernel lock released. Does not return.
 * \~korean  @brief 호출 문맥을 현재 코어의 유휴 스레드로 바꾼다.
 *           tick을 시작하고 인터럽트 우선순위를 정한 뒤 마스크를 풀고 kw_idle_loop()를 호출한다. 부팅 중 인터럽트를 막고 전환
 *           요청을 걸어 두고 커널 잠금을 푼 상태에서 호출한다. 반환하지 않는다.
 */
void     kw_arch_start(struct kw_thread *idle) __attribute__((noreturn));
/**
 * \~english @brief Takes over the other cores of the image, 1 ..
 *           KW_CFG_NUM_CORES - 1, and sends them into kw_kernel_start(), where they wait for core 0. With KW_CFG_BOOT only those
 *           below kw_boot_cores() are asked: no other core waits at a gate, and without an information block none does. Returns a
 *           mask of the cores that answered; bit 0, the caller, is always set. A core that does not answer within
 *           KW_CFG_SMP_START_POLLS looks is left out; if KW_CFG_TICK_CORE or KW_CFG_IRQ_CORE is missing, the call ends in
 *           kw_fatal_hook(5). With KW_CFG_IRQ_AFFINITY on Cortex-M all configured cores must answer.
 *           Cores that the image is not built for stay parked. Boot, core 0, after kw_kernel_init() and before
 *           kw_kernel_start().
 * \~korean  @brief 이미지의 다른 코어(1 ..
 *           KW_CFG_NUM_CORES - 1)를 넘겨받아 kw_kernel_start()로 보내 코어 0을 기다리게 한다. KW_CFG_BOOT를 켜면 번호가
 *           kw_boot_cores()보다 작은 코어만 요청한다. 다른 코어는 진입점에서 기다리지 않으며 정보 블록이 없으면 어느 코어도
 *           기다리지 않는다. 응답한 코어의 마스크를 반환한다. 호출자인 비트 0은 항상 설정된다. KW_CFG_SMP_START_POLLS번 확인해도
 *           응답이 없는 코어는 제외한다. KW_CFG_TICK_CORE나 KW_CFG_IRQ_CORE가 빠지면 kw_fatal_hook(5)으로 끝난다.
 *           Cortex-M에서 KW_CFG_IRQ_AFFINITY를 쓰면 설정한 모든 코어가 응답해야 한다. 이미지의 대상이
 *           아닌 코어는 멈춘 채로 둔다. 부팅 중 코어 0에서 kw_kernel_init() 후 kw_kernel_start() 전에 호출한다.
 */
#if KW_CFG_NUM_CORES > 1
uint32_t kw_arch_start_secondaries(void);
#else
static inline uint32_t kw_arch_start_secondaries(void) { return 1u; }
#endif

/**
 * \~english @brief Sets the priority of a line of the interrupt controller, then enables it on its assigned core.
 *           `prio`: level as in the devicetree, 0 is the most urgent. KW_OK, or KW_EINVAL: no such line, the line of the
 *           inter-processor interrupt, a level that this chip does not have or that the kernel cannot mask, on Arm with several
 *           cores one less urgent than the inter-processor interrupt, or an interrupt core that is not online (at boot: every
 *           core but 0). Thread or boot.
 * \~korean  @brief 담당 코어에서 인터럽트 컨트롤러 라인의 우선순위를 설정하고 활성화한다.
 *           `prio`는 devicetree의 우선순위로 0이 가장 높다. 성공하면 KW_OK를 반환한다. 없는 라인, 프로세서 간 인터럽트 라인, 칩이
 *           지원하지 않거나 커널이 막을 수 없는 우선순위, 멀티코어 Arm에서 프로세서 간 인터럽트보다 낮은 우선순위, 오프라인
 *           인터럽트 코어(부팅 시 0 이외의 모든 코어)에는 KW_EINVAL을 반환한다. 스레드 또는 부팅 중에 호출한다.
 */
int      kw_arch_irq_enable(uint32_t line, uint32_t prio);
/**
 * \~english @brief Masks a line.
 *           In effect on return on the interrupt core; from another core at the latest when kw_arch_irq_sync() returns. Enable
 *           the line again only after that. Any context.
 * \~korean  @brief 라인을 막는다.
 *           인터럽트 담당 코어에서 호출하면 반환 시 적용되고 다른 코어에서 호출하면 늦어도 kw_arch_irq_sync()가 반환할 때
 *           적용된다. 그 뒤에만 라인을 다시 켠다. 모든 환경에서 호출할 수 있다.
 */
void     kw_arch_irq_disable(uint32_t line);
/**
 * \~english @brief After kw_arch_irq_disable(line): returns when no handler of the line runs or can start on any core.
 *           Thread or boot.
 * \~korean  @brief kw_arch_irq_disable(line) 뒤에 호출한다.
 *           어느 코어에서도 해당 라인의 핸들러가 실행 중이지 않고 새로 시작할 수도 없을 때 반환한다. 스레드 또는 부팅 중에
 *           호출한다.
 */
void     kw_arch_irq_sync(uint32_t line);
/**
 * \~english @brief Asks for one run of the handler of a line, as if the device had raised a request; while the line is off or
 *           masked it waits.
 *           Requests made before the handler has started count as one. No effect on RISC-V. Any context.
 * \~korean  @brief 장치가 요청한 것처럼 라인의 핸들러를 한 번 실행하도록 요청한다.
 *           라인이 꺼져 있거나 마스크된 동안에는 요청이 대기한다. 핸들러가 시작되기 전에 들어온 요청은 하나로 합친다.
 *           RISC-V에서는 효과가 없다. 모든 환경에서 호출할 수 있다.
 */
void     kw_arch_irq_pend(uint32_t line);

/**
 * \~english @brief The data address that a fault was about.
 *           Returns 1 and sets *addr, or 0 if the hardware has not reported one. Any context.
 * \~korean  @brief 결함이 발생한 데이터 주소를 조회한다.
 *           *addr을 설정하고 1을 반환하며 하드웨어가 보고한 주소가 없으면 0을 반환한다. 모든 환경에서 호출할 수 있다.
 */
int      kw_arch_fault_data_addr(const struct kw_fault_info *f, uint32_t *addr);

#if KW_CFG_ATOMIC_SELFTEST
/**
 * \~english @brief Core 0 and the core that it has just released add to one word at the same time; a wrong sum ends in
 *           kw_fatal_hook(5) on core 0, the only judge.
 *           `my_bit`: 1 on core 0, 2 on the other core. Boot (arch/common/kw_smp_start.c).
 * \~korean  @brief 코어 0과 방금 실행을 허용한 코어가 같은 워드에 동시에 값을 더한다.
 *           판정은 코어 0만 하며 합이 틀리면 코어 0에서 kw_fatal_hook(5)을 호출한다. `my_bit`는 코어 0에서 1, 다른 코어에서 2다.
 *           부팅 중에 호출한다(arch/common/kw_smp_start.c).
 */
void     kw_arch_atomic_selftest(uint32_t my_bit);
#endif

/* ---- implemented by soc/<soc>/soc_*.c, one per file (the inline hooks are in kw_soc.h) ----------
 * soc/<soc>/soc_*.c에서 파일마다 하나씩 구현한다. 인라인 훅은 kw_soc.h에 있다. */
/**
 * \~english @brief First code of the chip, before main(): .data and .bss are ready, the vectors are installed, kw_boot_info()
 *           answers.
 *           The place to read the silicon revision for errata that are chosen at run time. The clock hook of the board
 *           (kw/board_clock.h) runs after it. Boot, core 0. Weak and empty when the chip needs none.
 * \~korean  @brief main() 전에 실행하는 칩의 첫 코드다.
 *           .data와 .bss가 준비되고 벡터가 설치되어 kw_boot_info()를 쓸 수 있다. 런타임에 정오표를 선택하려면 여기서 실리콘
 *           리비전을 읽는다. 그 뒤 보드의 클럭 훅(kw/board_clock.h)이 실행된다. 부팅 중 코어 0에서 실행한다. 필요 없는 칩에서는
 *           비어 있는 weak 함수다.
 */
void     kw_soc_early_init(void);
/**
 * \~english @brief Takes a core out of reset.
 *           Boot, core 0. Weak and empty when the cores start by themselves.
 * \~korean  @brief 코어를 리셋 상태에서 해제한다.
 *           부팅 중 코어 0에서 호출한다. 코어가 저절로 시작하면 비어 있는 weak 함수다.
 */
void     kw_soc_core_release(uint32_t core);
/**
 * \~english @brief Makes `table` the vector table at address 0.
 *           Boot. KW_VECTOR_REMAP only.
 * \~korean  @brief 주소 0의 벡터 테이블로 `table`을 설정한다.
 *           부팅 중에 호출한다. KW_VECTOR_REMAP 전용이다.
 */
void     kw_soc_vector_remap(const void *table);

/* ---- used by the architecture -------------------------------------------------------------------
 * 아키텍처 코드에서 사용하는 함수 */
/**
 * \~english @brief Picks the next thread of this core.
 *           `sp`: saved context of the running thread. Returns the context to load. Switch handler only.
 * \~korean  @brief 현재 코어의 다음 스레드를 선택한다.
 *           `sp`는 실행 중인 스레드의 저장된 문맥이다. 불러올 문맥을 반환한다. 전환 핸들러에서만 호출한다.
 */
void *kw_sched_swap(void *sp);
#if KW_CFG_NUM_CORES > 1 && !KW_CFG_SMP_AUTO_MIGRATE
/**
 * \~english @brief Reassign boot threads whose chosen core did not start. Boot core only, before scheduling.
 * \~korean  @brief 선택한 코어가 시작하지 못한 스레드를 다시 배치한다. 스케줄링 전 부트 코어에서만 호출한다.
 */
void kw_sched_boot_mask(uint32_t started);
#endif
/**
 * \~english @brief First function of every thread: runs its entry and ends the thread when that returns.
 * \~korean  @brief 모든 스레드의 첫 함수다.
 *           진입 함수를 실행하고 반환하면 스레드를 종료한다.
 */
void  kw_thread_trampoline(struct kw_thread *t);
/**
 * \~english @brief What an idle thread runs.
 *           Does not return.
 * \~korean  @brief 유휴 스레드가 실행하는 함수다.
 *           반환하지 않는다.
 */
void  kw_idle_loop(void);
/**
 * \~english @brief Tick interrupt of this core.
 * \~korean  @brief 이 코어의 tick 인터럽트다.
 */
void  kw_tick_isr(void);
/**
 * \~english @brief Inter-processor interrupt of this core, after the hardware has been acknowledged.
 * \~korean  @brief 하드웨어에 수신을 알린 뒤 처리하는 이 코어의 프로세서 간 인터럽트다.
 */
void  kw_ipi_isr(void);
/**
 * \~english @brief The alarm of kw_arch_alarm_set() went off.
 *           Interrupt, any one core.
 * \~korean  @brief kw_arch_alarm_set()에서 설정한 알람이 울렸다.
 *           임의의 한 코어에서 인터럽트로 처리한다.
 */
void  kw_alarm_isr(void);
/**
 * \~english @brief Interrupt of a device line: calls the handler of its driver (drivers/core).
 *           Interrupt on the core assigned to this line.
 * \~korean  @brief 장치 라인 인터럽트에서 드라이버의 핸들러(drivers/core)를 호출한다.
 *           이 라인을 담당하는 코어의 인터럽트에서 실행한다.
 */
void  kw_irq_dispatch(uint32_t line);
/**
 * \~english @brief Every core enters the kernel here and does not come back.
 *           Boot.
 * \~korean  @brief 모든 코어가 여기서 커널에 진입하며 반환하지 않는다.
 *           부팅 중에 호출한다.
 */
void  kw_kernel_start(void);
/**
 * \~english @brief Something from which the kernel cannot go on; the application may replace it (kw/kw.h lists the codes).
 * \~korean  @brief 커널이 계속 실행할 수 없는 오류다.
 *           애플리케이션이 이 함수를 교체할 수 있다. 코드는 kw/kw.h에 있다.
 */
void  kw_fatal_hook(int code, struct kw_thread *thread);
#endif /* !__ASSEMBLER__ / __ASSEMBLER__가 아닌 경우 */
#endif /* KW_ARCH_H / KW_ARCH_H 끝 */
