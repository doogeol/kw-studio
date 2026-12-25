/* A module that needs a function which doc_product has not kept: sensor_calibrate(). */
#include <kw/kw_module.h>
#include "sensor.h"

static int stranger_init(void) { return sensor_calibrate(0, 5); }
KW_MODULE("stranger", 1, stranger_init, 0);
