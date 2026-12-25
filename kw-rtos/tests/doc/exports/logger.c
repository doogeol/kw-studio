/* doc:begin module */
#include <kw/kw_module.h>
#include "sensor.h"

static struct sensor_sample last;

static int logger_init(void) { return sensor_read(0, &last); }
static void logger_exit(void) { }
KW_MODULE("logger", 1, logger_init, logger_exit);
/* doc:end module */
