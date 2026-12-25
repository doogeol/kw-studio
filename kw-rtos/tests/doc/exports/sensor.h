/* What the firmware of doc/modules/symbols.md offers its modules. */
#ifndef SENSOR_H
#define SENSOR_H
#include <stdint.h>

/* doc:begin header */
struct sensor_sample {
    uint32_t tick;
    int32_t value;
};
/* Fills *s with the newest sample. KW_OK, or KW_EINVAL for a channel that does not exist. Any context. */
int sensor_read(uint32_t channel, struct sensor_sample *s);
/* Sets the offset of a channel. KW_OK or KW_EINVAL. Any context. */
int sensor_calibrate(uint32_t channel, int32_t offset);
/* doc:end header */
#endif
