/* doc:begin export */
#include "sensor.h"
#include <kw/kw.h>
#include <kw/kw_export.h>

KW_EXPORT_HEADER(app, "sensor.h");              /* once per group: where the declarations are */

static int32_t offset[2];

int sensor_read(uint32_t channel, struct sensor_sample *s)
{
    if (channel >= 2u)
        return KW_EINVAL;
    s->tick = (uint32_t)kw_tick_get();
    s->value = 100 + offset[channel];
    return KW_OK;
}
KW_EXPORT(app, sensor_read);                    /* directly behind the function, inside the same #if */

int sensor_calibrate(uint32_t channel, int32_t value)
{
    if (channel >= 2u)
        return KW_EINVAL;
    offset[channel] = value;
    return KW_OK;
}
KW_EXPORT(app, sensor_calibrate);
/* doc:end export */
