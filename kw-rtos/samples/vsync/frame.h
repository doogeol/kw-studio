#ifndef KW_SAMPLE_FRAME_H
#define KW_SAMPLE_FRAME_H
#include <stdint.h>
#include "devicetree_facts.h"

/* Reading ack takes a snapshot of the oldest timestamp, sequence and front
 * address. New edges after the read belong to the next IRQ.
 * ack를 읽는 순간 가장 오래된 시각과 일련번호, 표시 중인 버퍼가 저장된다.
 * 그 뒤 발생한 이벤트는 다음 IRQ에서 확인한다. */
struct frame_device {
    uint32_t period_us, remaining, ack, oldest_us, sequence, shown, repeats;
    uint32_t next, generated, coalesced, front, held;
};
static volatile struct frame_device *const display = (void *)KW_DT_VSYNC_REG_BASE;
static volatile struct frame_device *const capture = (void *)KW_DT_CAPTURE_REG_BASE;
#endif
