/* The test device of the conformance images: an interrupt line that no device of the board uses, and nothing else. A board names
 * two of them in boards/<board>/port_fixture.dtsi:
 *
 *     / {
 *         soc {
 *             port_irq_a: port-irq-a { compatible = "kw,port-irq"; interrupts = <20 1>; };
 *             port_irq_b: port-irq-b { compatible = "kw,port-irq"; interrupts = <21 2>; };
 *         };
 *     };
 *
 * Line A is the more urgent one of the two. Without the file the items of the interrupt lines are skipped.
 * 적합성 이미지의 테스트 장치는 보드의 어느 장치도 쓰지 않는 인터럽트 라인 하나뿐이다. 보드가
 * boards/<board>/port_fixture.dtsi에서 두 개를 지정한다. 위 예에서는 soc 아래 port_irq_a와 port_irq_b의 compatible을
 * "kw,port-irq"로 두고 interrupts를 각각 <20 1>, <21 2>로 둔다. 라인 A의 우선순위가 더 높다. 파일이 없으면 인터럽트 라인
 * 항목을 건너뛴다. */
#ifndef PORT_IRQ_H
#define PORT_IRQ_H
#include <kw/device.h>

struct port_irq_data {
    volatile uint32_t runs;             /* how often the handler has run / 핸들러가 실행된 횟수 */
    void (*volatile inside)(void);      /* called by the handler, NULL: nothing
                                         * 핸들러가 호출한다. NULL이면 아무 일도 하지 않는다. */
};

#endif /* PORT_IRQ_H / PORT_IRQ_H 헤더 가드 */
