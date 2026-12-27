/* Behavioural model of a plain memory at a bus address that is no DMA mapping: what a bus master writes there is kept and
 * counted. Such a memory holds, for example, the channel contexts that a DMA-250 keeps outside the image. A controller that
 * reads its list or its program from such an address, not from a mapping of its driver, shows in the count of the reads.
 * DMA로 매핑되지 않은 버스 주소에 있는 일반 메모리의 동작 모델이다. 버스 마스터가 쓴 값을 저장하고 수를 센다. DMA-250이 이미지
 * 밖에 두는 채널 컨텍스트 등을 이 메모리에 저장한다. 컨트롤러가 드라이버의 매핑을 통하지 않고 이런 주소에서 목록이나
 * 프로그램을 읽으면 읽기 횟수로 알 수 있다. */
#ifndef RAM_MODEL_H
#define RAM_MODEL_H

#include "kw_sim_model.h"

#define RAM_MODEL_SIZE 4096u        /* bytes: the largest region it can stand behind / 담당할 수 있는 최대 영역의 바이트 수 */

struct ram_model {
    const struct kw_sim_env *env;
    uint8_t  byte[RAM_MODEL_SIZE];
    uint32_t nread, nwritten;       /* bytes since the init / 초기화 이후의 바이트 수 */
};

/* Every byte = cfg->param[0].
 * 모든 바이트를 cfg->param[0]으로 설정한다. */
void ram_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_ops ram_model_ops;
extern const struct kw_sim_model_desc ram_model_desc;

#endif /* RAM_MODEL_H / RAM_MODEL_H 헤더 가드 */
