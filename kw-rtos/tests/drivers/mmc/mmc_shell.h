/* A shell around the register model of a host controller: the bus reaches the model only through it. It does nothing until a test
 * says so: then the controller dies or gets stuck, or its interrupt arrives late. For test_mmc_sweep.c; <host>_suites.c puts it
 * around its model.
 * 호스트 컨트롤러의 레지스터 모델을 감싸는 계층이다. 버스는 여기를 통해서만 모델에 접근한다. 테스트가 지시하기 전에는 아무것도
 * 하지 않는다. 지시하면 컨트롤러가 동작하지 않거나 멈추거나 인터럽트가 늦게 온다. test_mmc_sweep.c용으로 <host>_suites.c가
 * 자기 모델을 이 계층으로 감싼다. */
#ifndef MMC_SHELL_H
#define MMC_SHELL_H

#include "kw_sim_bus.h"

/* The region to map in place of r. Once.
 * r 대신 한 번만 매핑할 영역 */
struct kw_sim_region mmc_shell(const struct kw_sim_region *r);
/* The environment for the model, in place of &kw_sim_host_env.
 * &kw_sim_host_env 대신 사용할 모델 환경 */
const struct kw_sim_env *mmc_shell_env(void);

enum { SHELL_OPEN,                      /* the controller works / 컨트롤러가 동작한다. */
       SHELL_DEAD,                      /* every register reads 0 / 모든 레지스터가 0으로 읽힌다. */
       SHELL_STUCK,                     /* every register reads what it read last, 0 if it was never read
                                         * 모든 레지스터가 직전에 읽은 값으로 읽힌다. 한 번도 읽지 않았으면 0이다. */
       SHELL_DEAD_LIVE,                 /* as SHELL_DEAD, but what masters the bus goes on, a step (one block) every 1.2 s
                                         * SHELL_DEAD와 같지만 버스 마스터는 1.2 s마다 한 단계(한 블록)씩 진행한다. */
       SHELL_RESET_LIVE };              /* as SHELL_STUCK, and it goes on likewise; a reset is never over: its bits read 1
                                         * SHELL_STUCK과 같고 위와 같이 진행한다. 리셋은 끝나지 않아 해당 비트가 1로 읽힌다. */
/* In all faults writes go nowhere and the interrupt line is low; in the first two no time passes in the controller. Then
 * SHELL_OPEN again: it goes on where it was. Also from kw_sim_at_access().
 * 모든 오류에서 쓰기가 전달되지 않고 인터럽트 선은 저레벨이다. 처음 두 오류에서는 컨트롤러 내부 시간이 흐르지 않는다. 다시
 * SHELL_OPEN이면 멈춘 곳에서 계속 진행한다. kw_sim_at_access()에서도 호출할 수 있다. */
void mmc_shell_set(int state);
/* The bits of the software resets: `mask` in the register of `width` bytes at off. At most two registers. Before the first fault,
 * and once.
 * 소프트웨어 리셋 비트는 off에 있는 `width`바이트 레지스터의 `mask`다. 레지스터는 최대 두 개다. 첫 오류 전에 한 번만 설정한다. */
void mmc_shell_reset_bits(uint32_t off, uint32_t width, uint32_t mask);
/* In a controller that works: a reset bit that was written reads 1 for the next n reads of its register. 0: as the model says.
 * 정상 컨트롤러에서 쓴 리셋 비트는 해당 레지스터를 다음 n번 읽을 때까지 1로 읽힌다. 0이면 모델의 값을 따른다. */
void mmc_shell_slow_reset(uint32_t n);
/* on() == 0: the bus clock of the controller is off. It does not master the bus then, no time passes in it, and an access to a
 * register is a violation. NULL: it always runs. on() is called with the lock of the bus held.
 * on() == 0이면 컨트롤러의 버스 클록이 꺼져 있다. 이때 버스 마스터가 되지 않고 내부 시간이 흐르지 않으며 레지스터에 접근하면
 * 위반이다. NULL이면 항상 동작한다. 버스 잠금을 잡고 on()을 호출한다. */
void mmc_shell_clocked(int (*on)(void));
/* Accesses of the processor to the controller so far, in every state.
 * 모든 상태에서 지금까지 프로세서가 컨트롤러에 접근한 횟수 */
uint32_t mmc_shell_accesses(void);
/* 1: from now on every write of the processor to the controller is a violation: nothing may reach the device. 0: as before.
 * 1이면 이제부터 프로세서가 컨트롤러에 쓰는 모든 동작이 위반이다. 장치에 아무것도 전달되면 안 된다. 0이면 이전과 같다. */
void mmc_shell_quiet(int on);
/* A write to the model that the driver has not made.
 * 드라이버 외부에서 모델에 쓴 값 */
void mmc_shell_poke(uint32_t off, uint32_t width, uint32_t value);
/* The interrupt line rises n accesses to the controller later than the model says, or with the next step of time. 0: at once.
 * 모델이 알린 시점에서 컨트롤러에 n번 더 접근한 뒤 또는 다음 시간 단계에 인터럽트 선이 올라간다. 0이면 즉시 올라간다. */
void mmc_shell_irq_delay(uint32_t n);

#endif /* MMC_SHELL_H / MMC_SHELL_H 헤더 가드 끝 */
