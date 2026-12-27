/* Behavioural model of a SYNTHETIC bus master, "kw,sim-busmaster": it copies words between bus
 * addresses, one per tick, paced by a request line. The smallest user of the bus-master services.
 * 모의 버스 마스터 "kw,sim-busmaster"의 동작 모델이다. 요청 라인에 맞춰 틱당 한 워드씩 버스 주소 사이에서 복사한다. 버스
 * 마스터 서비스를 쓰는 가장 작은 모델이다. */
#ifndef BUSMASTER_MODEL_H
#define BUSMASTER_MODEL_H

#include "kw_regfile.h"

#define BM_SRC      0x00u           /* RW 32: bus address / RW 32. 버스 주소 */
#define BM_DST      0x04u           /* RW 32: bus address / RW 32. 버스 주소 */
#define BM_COUNT    0x08u           /* RW 32: words left / RW 32. 남은 워드 수 */
#define BM_CTRL     0x0Cu
#define BM_CTRL_START   0x01u       /* self-clearing / 자동으로 지워진다. */
#define BM_CTRL_SRC_INC 0x02u
#define BM_CTRL_DST_INC 0x04u
#define BM_CTRL_USE_REQ 0x08u       /* a word is moved only while request line REQ is high
                                     * 요청 라인 REQ가 High일 때만 워드를 옮긴다. */
#define BM_CTRL_REQ     0x3F00u
#define BM_STATUS   0x10u           /* write 1 to clear; the interrupt line is high while a bit is set
                                     * 1을 써서 지운다. 비트가 설정된 동안 인터럽트 라인은 High다. */
#define BM_STATUS_DONE  0x01u
#define BM_STATUS_ERR   0x02u

struct busmaster_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[5];
    uint32_t line;
    uint8_t busy;
};
/* Operations and description of the model for its host, see kw_sim_model.h.
 * 호스트에 제공하는 모델 연산과 설명은 kw_sim_model.h를 참고한다. */
extern const struct kw_sim_model_ops busmaster_model_ops;
extern const struct kw_sim_model_desc busmaster_model_desc;
/* Power-on state. cfg->irq[0]: interrupt line.
 * 전원을 켠 상태다. cfg->irq[0]은 인터럽트 라인이다. */
void busmaster_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

#endif /* BUSMASTER_MODEL_H / BUSMASTER_MODEL_H 헤더 가드 */
