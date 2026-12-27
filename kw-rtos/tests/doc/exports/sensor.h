/* What the firmware of doc/modules/symbols.md offers its modules.
 * doc/modules/symbols.md의 펌웨어가 모듈에 제공하는 기능이다. */
#ifndef SENSOR_H
#define SENSOR_H
#include <stdint.h>

/* doc:begin header */
struct sensor_sample {
    uint32_t tick;
    int32_t value;
};
/* Fills *s with the newest sample. KW_OK, or KW_EINVAL for a channel that does not exist. Any context.
 * *s에 최신 샘플을 채운다. KW_OK를 반환하며 존재하지 않는 채널이면 KW_EINVAL을 반환한다. 모든 문맥에서 호출할 수 있다. */
int sensor_read(uint32_t channel, struct sensor_sample *s);
/* Sets the offset of a channel. KW_OK or KW_EINVAL. Any context.
 * 채널 오프셋을 설정한다. KW_OK 또는 KW_EINVAL을 반환한다. 모든 문맥에서 호출할 수 있다. */
int sensor_calibrate(uint32_t channel, int32_t offset);
/* doc:end header */
#endif
