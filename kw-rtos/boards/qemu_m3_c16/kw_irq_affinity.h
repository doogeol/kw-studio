/* The console starts on CPU 0 before the scheduler. The IPI has a private vector on every CPU.
 * 콘솔은 스케줄러가 시작되기 전 코어 0에서 켠다. IPI는 코어별 전용 벡터를 쓴다. */
#ifndef KW_QEMU_M3_C16_IRQ_AFFINITY_H
#define KW_QEMU_M3_C16_IRQ_AFFINITY_H

static inline uint32_t kw_board_irq_core(uint32_t line)
{
    return line % KW_CFG_NUM_CORES;
}

#endif /* KW_QEMU_M3_C16_IRQ_AFFINITY_H */
