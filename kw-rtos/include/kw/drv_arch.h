/**
 * @file
 * \~english @brief kw-rtos: what the driver core and kw/drv_os.h need from the architecture layer, besides kw/kw_arch.h, whose
 *           prototypes of these functions are the same.
 *           Implementations: arch/arm, arch/riscv; on the host the simulated bus of arch/sim. Drivers do not call them: the
 *           driver core switches the lines, and a delay is kw_drv_udelay().
 * \~korean  @brief kw-rtos 드라이버 코어와 kw/drv_os.h가 아키텍처 계층에 요구하는 기능이다.
 *           kw/kw_arch.h에도 같은 원형이 있다. arch/arm과 arch/riscv에서 구현하며 호스트에서는 arch/sim의 모의 버스를 쓴다.
 *           드라이버가 직접 호출하지 않는다. 라인 제어는 드라이버 코어가 맡고 지연에는 kw_drv_udelay()를 쓴다.
 */
#ifndef KW_DRV_ARCH_H
#define KW_DRV_ARCH_H

#include <stdint.h>

/**
 * \~english @brief Enables external interrupt `line` with priority `prio`: a level as in the devicetree, 0 = most urgent ..
 *           KW_DT_IRQ_PRIO_LEVELS - 1. On return it is enabled on its assigned core (default KW_CFG_IRQ_CORE). KW_OK, or
 *           KW_EINVAL: no such line, the line of the inter-processor interrupt, a priority that cannot be represented, or on Arm
 *           with several cores one that is less urgent than the inter-processor interrupt. Thread or boot.
 * \~korean  @brief 외부 인터럽트 `line`을 우선순위 `prio`로 켠다.
 *           devicetree와 같이 0(가장 긴급)부터 KW_DT_IRQ_PRIO_LEVELS - 1까지다. 어느 코어에서 호출해도 반환할 때는
 *           담당 코어(기본 KW_CFG_IRQ_CORE)에서 켜져 있다. 성공하면 KW_OK다. 라인이 없거나 프로세서 간 인터럽트 라인이거나 우선순위를 표현할 수
 *           없거나 멀티코어 Arm에서 프로세서 간 인터럽트보다 덜 긴급하면 KW_EINVAL이다. 스레드나 부팅 중에 쓴다.
 */
int  kw_arch_irq_enable(uint32_t line, uint32_t prio);
/**
 * \~english @brief Masks the line and does not wait.
 *           In effect on return when called on the interrupt core, from another core at the latest when kw_arch_irq_sync()
 *           returns. Any context.
 * \~korean  @brief 라인을 마스킹하고 기다리지 않는다.
 *           인터럽트 코어에서 호출하면 반환 시, 다른 코어에서 호출하면 늦어도 kw_arch_irq_sync()가 반환할 때 적용된다. 모든
 *           문맥에서 쓴다.
 */
void kw_arch_irq_disable(uint32_t line);
/**
 * \~english @brief After kw_arch_irq_disable(line): returns when the line is masked and no handler of it runs on any core.
 *           Thread or boot.
 * \~korean  @brief kw_arch_irq_disable(line) 후에 호출한다.
 *           라인이 마스킹되고 어느 코어에서도 해당 핸들러가 실행 중이지 않으면 반환한다. 스레드나 부팅 중에 쓴다.
 */
void kw_arch_irq_sync(uint32_t line);
/**
 * \~english @brief Asks for one run of the handler of `line`, as if the device had raised a request: at once, or when the line is
 *           on and nothing masks it.
 *           It does not wait, and calls made before the handler has started count as one. Nothing for a line that does not exist
 *           or that is the inter-processor interrupt. Without effect on RISC-V, whose PLIC has no such request. Any context, also
 *           with interrupts masked and a lock held.
 * \~korean  @brief 장치가 요청한 것처럼 `line`의 핸들러 실행을 한 번 요청한다.
 *           즉시 실행하거나 라인이 켜지고 마스크가 풀리면 실행한다. 기다리지 않으며 핸들러가 시작하기 전의 여러 호출은 한 번으로
 *           친다. 없는 라인과 프로세서 간 인터럽트에는 아무 일도 하지 않는다. RISC-V의 PLIC는 이런 요청이 없어 효과가 없다.
 *           인터럽트를 막고 락을 잡은 상태를 포함한 모든 문맥에서 쓴다.
 */
void kw_arch_irq_pend(uint32_t line);
/**
 * \~english @brief Spins for AT LEAST `us` microseconds.
 *           `us` times the core clock in MHz must fit 32 bits. Any context, also masked and before kw_kernel_init().
 * \~korean  @brief 최소 `us`마이크로초 동안 루프를 돈다.
 *           `us`와 MHz 단위 코어 클록의 곱이 32비트에 들어가야 한다. 인터럽트를 막은 상태나 kw_kernel_init() 전을 포함해 모든
 *           문맥에서 쓴다.
 */
void kw_arch_busy_wait(uint32_t us);

/**
 * \~english @brief Hook of the SoC code, needed only when the devicetree gives a line to hardware without a driver
 *           (KW_DT_NUM_HW_IRQS > 0).
 *           kw_irq_dispatch() calls it for a line that no device handler served: interrupt, on the interrupt core. Returns 1: it
 *           was a line of the hook and is served. 0: not its line, which is then masked and counted. The SoC code enables its
 *           lines itself with kw_arch_irq_enable(KW_DT_<LABEL>_IRQ, KW_DT_<LABEL>_IRQ_PRIO).
 * \~korean  @brief devicetree가 드라이버 없는 하드웨어에 라인을 지정했을 때만 필요한 SoC 코드 훅이다(KW_DT_NUM_HW_IRQS > 0).
 *           장치 핸들러가 처리하지 않은 라인에 대해 인터럽트 코어의 인터럽트 문맥에서 kw_irq_dispatch()가 호출한다. 자기 라인을
 *           처리했으면 1, 자기 라인이 아니면 0을 반환한다. 후자는 마스킹하고 횟수를 센다. SoC 코드는
 *           kw_arch_irq_enable(KW_DT_<LABEL>_IRQ, KW_DT_<LABEL>_IRQ_PRIO)로 자기 라인을 직접 켠다.
 */
int kw_soc_irq(uint32_t line);

#endif /* KW_DRV_ARCH_H / KW_DRV_ARCH_H 끝 */
