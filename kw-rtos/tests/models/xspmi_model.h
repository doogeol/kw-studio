/* Behavioural model of the invented SPMI controller "kw,placeholder-spmi": the registers in front of an SPMI bus
 * (spmi_bus_model.h). A sequence takes effect when it ends; one that is ended by ABORT has none. Reported as violations: a
 * sequence or a changed register while one runs, reserved bits, a sequence while the IP is off.
 * 가상 SPMI 컨트롤러 "kw,placeholder-spmi"의 동작 모델이다. SPMI 버스(spmi_bus_model.h) 앞의 레지스터를 모델링한다. 시퀀스는
 * 끝날 때 반영되며 ABORT로 중단하면 아무 효과가 없다. 실행 중에 다른 시퀀스를 시작하거나 레지스터를 바꾸는 경우, 예약 비트
 * 사용, IP가 꺼진 동안의 시퀀스 실행은 위반으로 보고한다. */
#ifndef XSPMI_MODEL_H
#define XSPMI_MODEL_H

#include "kw_regfile.h"
#include "spmi_bus_model.h"

struct xspmi_model {
    const struct kw_sim_env *env;
    struct spmi_bus_model *bus;
    struct kw_regfile regs;
    uint32_t val[12];
    uint32_t line, frame_ns;
    uint8_t  busy, ack, rderr;
    uint8_t  stall;                 /* 1: a running sequence does not end / 1이면 실행 중인 시퀀스가 끝나지 않는다. */
    struct spmi_seq seq;
    uint64_t done_ns;
    uint32_t aborts;
};
extern const struct kw_sim_model_ops xspmi_model_ops;
extern const struct kw_sim_model_desc xspmi_model_desc;
/* Power-on state. cfg->irq[0]: interrupt line; cfg->param[0]: duration of a frame in nanoseconds, 0: 1000; cfg->link[0]: the
 * bus, a struct spmi_bus_model.
 * 전원을 켠 초기 상태다. cfg->irq[0]은 인터럽트 라인이다. cfg->param[0]은 한 프레임의 시간(나노초)으로 0이면 1000이다.
 * cfg->link[0]은 struct spmi_bus_model 형식의 버스다. */
void xspmi_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
void xspmi_model_kill(void *model);     /* power is gone: reads give all ones, writes are ignored
                                         * 전원이 끊겼다. 읽으면 모든 비트가 1이고 쓰기는 무시된다. */
void xspmi_model_freeze(void *model);   /* stuck: nothing changes any more / 멈춘 상태에서는 더 이상 아무것도 바뀌지 않는다. */

#endif /* XSPMI_MODEL_H / XSPMI_MODEL_H 헤더 가드 */
