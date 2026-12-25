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
 * Line A is the more urgent one of the two. Without the file the items of the interrupt lines are skipped. */
#ifndef PORT_IRQ_H
#define PORT_IRQ_H
#include <kw/device.h>

struct port_irq_data {
    volatile uint32_t runs;             /* how often the handler has run */
    void (*volatile inside)(void);      /* called by the handler, NULL: nothing */
};

#endif /* PORT_IRQ_H */
